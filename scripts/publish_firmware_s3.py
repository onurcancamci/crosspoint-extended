#!/usr/bin/env python3
"""Upload built X4 Pro firmware binaries and provenance metadata to S3.

Reads credentials and the bucket from the environment (never printed/logged):
  AWS_BUCKET_NAME, AWS_USER_ID, AWS_USER_KEY

Optional configuration:
  AWS_REGION / AWS_DEFAULT_REGION    override bucket-region auto-discovery
  AWS_ENDPOINT_URL / S3_ENDPOINT_URL custom S3-compatible endpoint

Published layout (immutable, versioned):
  firmwares/firmware/<version>/
    crosspoint-<version>-x4pro.bin
    crosspoint-<version>-x4pro-full.bin
    provenance.json

Usage:
    python3 scripts/publish_firmware_s3.py --version 1.0.42 \
        --app crosspoint-1.0.42-x4pro.bin \
        --full crosspoint-1.0.42-x4pro-full.bin
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import pathlib
import re
import subprocess
import sys
from datetime import datetime, timezone

ROOT_PREFIX = "firmwares/"
FIRMWARE_PREFIX = "firmwares/firmware/"
IMMUTABLE_CACHE = "public, max-age=31536000, immutable"
VERSION_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._-]*$")


class PublishError(RuntimeError):
    """A safe-to-print publish failure (no credentials, bucket or endpoint)."""


def error_code(exc: Exception) -> str:
    response = getattr(exc, "response", None)
    if isinstance(response, dict):
        error = response.get("Error") or {}
        code = error.get("Code")
        if code:
            return str(code)
    return type(exc).__name__


def utc_now() -> str:
    return datetime.now(timezone.utc).replace(microsecond=0).isoformat().replace("+00:00", "Z")


def validate_version(version: str) -> str:
    if not isinstance(version, str) or not VERSION_RE.fullmatch(version):
        raise PublishError(
            "version must be a single path-safe component using letters, digits, '.', '_' or '-'"
        )
    return version


def validate_managed_key(key: str) -> str:
    if (
        not key.startswith(FIRMWARE_PREFIX)
        or not key.startswith(ROOT_PREFIX)
        or key.endswith("/")
        or "//" in key
        or "\\" in key
        or any(part in ("", ".", "..") for part in key.split("/"))
        or any(ord(ch) < 32 or ord(ch) == 127 for ch in key)
    ):
        raise PublishError("refusing to upload a key outside firmwares/firmware/")
    return key


def resolve_config() -> tuple[str, str, str]:
    bucket = os.environ.get("AWS_BUCKET_NAME", "").strip()
    access_key = os.environ.get("AWS_USER_ID", "").strip()
    secret_key = os.environ.get("AWS_USER_KEY", "").strip()
    if not bucket or not access_key or not secret_key:
        raise PublishError(
            "Missing S3 configuration: set AWS_BUCKET_NAME, AWS_USER_ID and AWS_USER_KEY "
            "in the environment."
        )
    return bucket, access_key, secret_key


def make_s3_client(
    bucket: str,
    access_key: str,
    secret_key: str,
    region: str | None = None,
    endpoint_url: str | None = None,
):
    try:
        import boto3
    except ImportError as exc:
        raise PublishError(
            "boto3 is required for publishing firmware. Install it with: python3 -m pip install boto3"
        ) from exc

    session = boto3.session.Session(
        aws_access_key_id=access_key,
        aws_secret_access_key=secret_key,
    )
    resolved_region = region or os.environ.get("AWS_REGION") or os.environ.get("AWS_DEFAULT_REGION")
    if resolved_region:
        return session.client("s3", region_name=resolved_region, endpoint_url=endpoint_url)

    probe = session.client("s3", region_name="us-east-1", endpoint_url=endpoint_url)
    if endpoint_url:
        return probe

    try:
        location = probe.get_bucket_location(Bucket=bucket)
        discovered = location.get("LocationConstraint") or "us-east-1"
        if discovered == "EU":
            discovered = "eu-west-1"
    except Exception as exc:
        response = getattr(exc, "response", None)
        discovered = None
        if isinstance(response, dict):
            headers = response.get("ResponseMetadata", {}).get("HTTPHeaders", {})
            discovered = headers.get("x-amz-bucket-region")
        if not discovered:
            raise PublishError(
                f"Could not discover the S3 region ({error_code(exc)}); pass --region or set AWS_REGION."
            ) from exc
    return session.client("s3", region_name=discovered, endpoint_url=endpoint_url)


def sha256_file(path: pathlib.Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as body:
        for chunk in iter(lambda: body.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def default_commit() -> str:
    try:
        return subprocess.check_output(
            ["git", "rev-parse", "HEAD"],
            cwd=pathlib.Path(__file__).resolve().parents[1],
            stderr=subprocess.DEVNULL,
            text=True,
        ).strip()
    except (OSError, subprocess.CalledProcessError):
        return "unknown"


def build_provenance(
    version: str,
    commit: str,
    date: str,
    app_path: pathlib.Path,
    full_path: pathlib.Path,
) -> dict:
    app_name = f"crosspoint-{version}-x4pro.bin"
    full_name = f"crosspoint-{version}-x4pro-full.bin"
    files = []
    checksums = {}
    for name, path in ((app_name, app_path), (full_name, full_path)):
        if not path.is_file() or path.stat().st_size <= 0:
            raise PublishError(f"firmware input is missing or empty: {path}")
        digest = sha256_file(path)
        files.append({"name": name, "size": path.stat().st_size, "sha256": digest})
        checksums[name] = f"sha256:{digest}"
    return {
        "schema": 1,
        "target": "x4pro",
        "version": version,
        "commit": commit,
        "date": date,
        "checksums": checksums,
        "files": files,
    }


def upload_firmware(
    s3,
    bucket: str,
    version: str,
    app_path: pathlib.Path,
    full_path: pathlib.Path,
    provenance: dict,
) -> list[str]:
    validate_version(version)
    base = f"{FIRMWARE_PREFIX}{version}/"
    app_name = f"crosspoint-{version}-x4pro.bin"
    full_name = f"crosspoint-{version}-x4pro-full.bin"
    metadata_name = "provenance.json"

    uploads = [
        (
            f"{base}{app_name}",
            app_path.read_bytes(),
            "application/octet-stream",
        ),
        (
            f"{base}{full_name}",
            full_path.read_bytes(),
            "application/octet-stream",
        ),
        (
            f"{base}{metadata_name}",
            (json.dumps(provenance, indent=2) + "\n").encode("utf-8"),
            "application/json",
        ),
    ]

    uploaded = []
    for key, body, content_type in uploads:
        validate_managed_key(key)
        try:
            s3.put_object(
                Bucket=bucket,
                Key=key,
                Body=body,
                ContentType=content_type,
                CacheControl=IMMUTABLE_CACHE,
            )
        except Exception as exc:
            raise PublishError(f"S3 upload failed for {key} ({error_code(exc)})") from exc
        uploaded.append(key)
        print(f"uploaded {key}")
    return uploaded


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--version", required=True, help="firmware version, e.g. 1.0.42")
    parser.add_argument("--app", required=True, help="path to the app-only firmware binary")
    parser.add_argument("--full", required=True, help="path to the full USB-install firmware binary")
    parser.add_argument("--commit", default=None, help="git commit recorded in provenance (default: HEAD)")
    parser.add_argument("--date", default=None, help="build timestamp (default: current UTC time)")
    parser.add_argument("--region", default=None, help="override S3 region (default: env/auto-discover)")
    parser.add_argument(
        "--endpoint-url",
        default=os.environ.get("AWS_ENDPOINT_URL") or os.environ.get("S3_ENDPOINT_URL"),
        help="custom S3-compatible endpoint URL",
    )
    args = parser.parse_args(argv)

    try:
        version = validate_version(args.version)
        bucket, access_key, secret_key = resolve_config()
        s3 = make_s3_client(bucket, access_key, secret_key, args.region, args.endpoint_url)
        app_path = pathlib.Path(args.app)
        full_path = pathlib.Path(args.full)
        provenance = build_provenance(
            version,
            args.commit or default_commit(),
            args.date or utc_now(),
            app_path,
            full_path,
        )
        uploaded = upload_firmware(s3, bucket, version, app_path, full_path, provenance)
    except PublishError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2

    print(
        f"Published firmware {version} beneath {FIRMWARE_PREFIX}{version}/ "
        f"({len(uploaded)} objects)"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
