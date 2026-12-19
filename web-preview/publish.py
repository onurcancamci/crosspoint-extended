#!/usr/bin/env python3
"""Package the built browser preview and publish it to S3.

Reads credentials and the bucket from the runner environment:
  AWS_BUCKET_NAME, AWS_USER_ID, AWS_USER_KEY

Optional configuration:
  AWS_REGION / AWS_DEFAULT_REGION  override bucket-region auto-discovery
  AWS_ENDPOINT_URL / S3_ENDPOINT_URL  custom S3-compatible endpoint

Everything is written beneath the fixed prefix:
  firmwares/web-preview/
    index.html          switcher page
    manifest.json       machine-readable list of builds
    <build-id>/         immutable self-contained build
    latest/             copy of the newest build

Usage:
    python3 web-preview/publish.py [--dry-run] [--stage-dir DIR]
"""

from __future__ import annotations

import argparse
import json
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
from datetime import datetime, timezone

ROOT = pathlib.Path(__file__).resolve().parents[1]
WEB_PREVIEW = ROOT / "web-preview"
EMULATOR = WEB_PREVIEW / "emulator"
BASE_PREFIX = "firmwares/web-preview"
MANIFEST_KEY = f"{BASE_PREFIX}/manifest.json"

CONTENT_TYPES = {
    ".html": "text/html; charset=utf-8",
    ".js": "text/javascript",
    ".wasm": "application/wasm",
    ".data": "application/octet-stream",
    ".json": "application/json",
    ".css": "text/css; charset=utf-8",
    ".svg": "image/svg+xml",
    ".png": "image/png",
    ".txt": "text/plain; charset=utf-8",
}

IMMUTABLE_CACHE = "public, max-age=31536000, immutable"
REVALIDATE_CACHE = "no-cache, max-age=0, must-revalidate"
GENERIC_TITLES = {"", "head", "latest", "main", "master"}


def content_type(rel: str) -> str:
    return CONTENT_TYPES.get(pathlib.PurePosixPath(rel).suffix.lower(), "application/octet-stream")


def cache_control(rel: str, build_id: str) -> str:
    if rel == "index.html" or rel == "manifest.json" or rel.startswith("latest/"):
        return REVALIDATE_CACHE
    if rel.startswith(build_id + "/"):
        return IMMUTABLE_CACHE
    return REVALIDATE_CACHE


def make_s3_client(bucket: str, region: str | None, endpoint: str | None):
    try:
        import boto3
        from botocore.exceptions import ClientError
    except ImportError:
        raise SystemExit(
            "boto3 is required for publishing. Install web-preview/requirements.txt first."
        )

    access_key = os.environ.get("AWS_USER_ID", "").strip()
    secret_key = os.environ.get("AWS_USER_KEY", "").strip()
    if not access_key or not secret_key or not bucket:
        raise SystemExit(
            "Missing S3 configuration: set AWS_BUCKET_NAME, AWS_USER_ID and AWS_USER_KEY in the environment."
        )

    session = boto3.session.Session(
        aws_access_key_id=access_key,
        aws_secret_access_key=secret_key,
    )

    if region:
        return session.client("s3", region_name=region, endpoint_url=endpoint)

    discovered = os.environ.get("AWS_REGION") or os.environ.get("AWS_DEFAULT_REGION")
    if discovered:
        return session.client("s3", region_name=discovered, endpoint_url=endpoint)

    probe = session.client("s3", region_name="us-east-1", endpoint_url=endpoint)
    if endpoint:
        return probe
    try:
        location = probe.get_bucket_location(Bucket=bucket)
        discovered = location.get("LocationConstraint") or "us-east-1"
        if discovered == "EU":
            discovered = "eu-west-1"
    except ClientError as exc:
        discovered = exc.response.get("ResponseMetadata", {}).get("HTTPHeaders", {}).get(
            "x-amz-bucket-region"
        )
        if not discovered:
            raise
    return session.client("s3", region_name=discovered, endpoint_url=endpoint)


def meaningful_title(value, *, build_id: str = "", version: str = "") -> str:
    title = str(value or "").strip()
    if not title:
        return ""
    lowered = title.casefold()
    if lowered in GENERIC_TITLES:
        return ""
    if any(code and lowered == str(code).casefold() for code in (build_id, version)):
        return ""
    return title


def commit_subject_for(sha: str) -> str:
    if not sha or sha == "unknown":
        return ""
    try:
        result = subprocess.run(
            ["git", "show", "-s", "--format=%s", sha],
            cwd=str(ROOT),
            text=True,
            capture_output=True,
            check=False,
        )
    except OSError:
        return ""
    return result.stdout.strip() if result.returncode == 0 else ""


def copy_build(source_root: pathlib.Path, dest_root: pathlib.Path) -> None:
    dest_root.mkdir(parents=True, exist_ok=True)
    for name in ("index.html", "emulator.js", "sdcard.js", "apps.js"):
        shutil.copy2(source_root / name, dest_root / name)
    emulator_dir = dest_root / "emulator"
    emulator_dir.mkdir(parents=True, exist_ok=True)
    for name in ("firmware.js", "firmware.wasm", "firmware.data"):
        source = EMULATOR / name
        if not source.is_file():
            raise SystemExit(
                f"Missing {source.relative_to(ROOT)}. Build it first with "
                "python3 web-preview/build/build.py"
            )
        shutil.copy2(source, emulator_dir / name)
    apps_source = EMULATOR / "apps"
    if not (apps_source / "apps.json").is_file():
        raise SystemExit(
            f"Missing {(apps_source / 'apps.json').relative_to(ROOT)}. Build it first with "
            "python3 web-preview/build/build.py"
        )
    shutil.copytree(apps_source, emulator_dir / "apps")
    shutil.copy2(EMULATOR / "provenance.json", dest_root / "provenance.json")


def load_existing_manifest(s3, bucket: str) -> dict:
    try:
        from botocore.exceptions import ClientError
    except ImportError as exc:
        raise SystemExit("boto3 is required for publishing.") from exc

    try:
        response = s3.get_object(Bucket=bucket, Key=MANIFEST_KEY)
    except ClientError as exc:
        code = exc.response.get("Error", {}).get("Code", "")
        if code in ("NoSuchKey", "NotFound", "404"):
            return {"schema": 1, "builds": []}
        raise
    raw = response["Body"].read()
    if not raw.strip():
        return {"schema": 1, "builds": []}
    try:
        data = json.loads(raw)
    except json.JSONDecodeError as exc:
        raise SystemExit(f"Existing remote manifest is not valid JSON: {exc}") from exc
    if not isinstance(data, dict) or not isinstance(data.get("builds", []), list):
        raise SystemExit("Existing remote manifest has an unexpected shape; refusing to overwrite it.")
    return data


def build_staging(stage_root: pathlib.Path, existing_manifest: dict) -> dict:
    provenance_path = EMULATOR / "provenance.json"
    if not provenance_path.is_file():
        raise SystemExit(
            "Missing web-preview/emulator/provenance.json. Build the preview first with "
            "python3 web-preview/build/build.py"
        )
    provenance = json.loads(provenance_path.read_text())
    build_id = str(provenance.get("build_id", "")).strip()
    if not build_id:
        raise SystemExit("provenance.json does not contain a build_id")
    if any(ch in build_id for ch in "/\\") or build_id in (".", ".."):
        raise SystemExit(f"invalid build_id in provenance.json: {build_id!r}")

    published_root = stage_root / "web-preview"
    if published_root.exists():
        shutil.rmtree(published_root)
    published_root.mkdir(parents=True)

    build_copy = published_root / build_id
    copy_build(WEB_PREVIEW, build_copy)
    copy_build(WEB_PREVIEW, published_root / "latest")
    shutil.copy2(WEB_PREVIEW / "switcher" / "index.html", published_root / "index.html")

    version = str(provenance.get("version") or "")
    subject = str(provenance.get("commit_subject") or "").strip()
    if not subject:
        subject = commit_subject_for(str(provenance.get("git_sha") or ""))
    title = meaningful_title(
        provenance.get("title"), build_id=build_id, version=version
    ) or meaningful_title(
        subject, build_id=build_id, version=version
    ) or str(provenance.get("title") or subject or version or build_id)
    entry = {
        "build_id": build_id,
        "title": title,
        "commit_subject": subject,
        "branch": str(provenance.get("branch") or ""),
        "git_sha": provenance.get("git_sha", ""),
        "short_sha": provenance.get("short_sha", ""),
        "dirty": bool(provenance.get("dirty", False)),
        "built_at": provenance.get("built_at", ""),
        "version": version,
        "path": f"{build_id}/",
        "provenance_path": f"{build_id}/provenance.json",
        "provenance": provenance,
    }

    builds = [
        old
        for old in existing_manifest.get("builds", [])
        if isinstance(old, dict) and old.get("build_id") != build_id
    ]
    builds.append(entry)
    builds.sort(key=lambda item: str(item.get("built_at", "")), reverse=True)

    manifest = {
        "schema": 1,
        "updated_at": datetime.now(timezone.utc).replace(microsecond=0).isoformat().replace("+00:00", "Z"),
        "latest": "latest/",
        "builds": builds,
    }
    (published_root / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    return {"root": published_root, "manifest": manifest, "entry": entry, "provenance": provenance}


def upload_tree(s3, bucket: str, published_root: pathlib.Path, build_id: str) -> list[str]:
    files: list[pathlib.Path] = []
    for path in sorted(published_root.rglob("*")):
        if path.is_file():
            files.append(path)

    def upload_rank(path: pathlib.Path) -> tuple[int, str]:
        rel = path.relative_to(published_root).as_posix()
        if rel.startswith(build_id + "/"):
            return (0, rel)
        if rel.startswith("latest/"):
            return (1, rel)
        if rel == "index.html":
            return (2, rel)
        if rel == "manifest.json":
            return (3, rel)
        return (1, rel)

    uploaded: list[str] = []
    for path in sorted(files, key=upload_rank):
        rel = path.relative_to(published_root).as_posix()
        if ".." in pathlib.PurePosixPath(rel).parts:
            raise SystemExit(f"refusing to upload unsafe path: {rel}")
        key = f"{BASE_PREFIX}/{rel}"
        if not key.startswith("firmwares/"):
            raise SystemExit(f"refusing to upload outside firmwares/: {key}")
        with path.open("rb") as body:
            s3.put_object(
                Bucket=bucket,
                Key=key,
                Body=body,
                ContentType=content_type(rel),
                CacheControl=cache_control(rel, build_id),
            )
        uploaded.append(key)
        print(f"uploaded {key}")
    return uploaded


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dry-run", action="store_true", help="stage locally without uploading")
    parser.add_argument("--stage-dir", help="directory to stage the published tree in")
    parser.add_argument("--region", default=None, help="override S3 region (default: env/auto)")
    parser.add_argument(
        "--endpoint-url",
        default=os.environ.get("AWS_ENDPOINT_URL") or os.environ.get("S3_ENDPOINT_URL"),
        help="custom S3-compatible endpoint URL",
    )
    args = parser.parse_args()

    bucket = os.environ.get("AWS_BUCKET_NAME", "").strip()
    if not args.dry_run and not bucket:
        raise SystemExit("AWS_BUCKET_NAME is not set in the environment")

    s3 = None
    existing_manifest = {"schema": 1, "builds": []}
    if not args.dry_run:
        s3 = make_s3_client(bucket, args.region, args.endpoint_url)
        existing_manifest = load_existing_manifest(s3, bucket)

    if args.stage_dir:
        stage_root = pathlib.Path(args.stage_dir).resolve()
        if stage_root.exists():
            shutil.rmtree(stage_root)
        stage_root.mkdir(parents=True)
        cleanup = False
    else:
        stage_root = pathlib.Path(tempfile.mkdtemp(prefix="web-preview-publish-"))
        cleanup = not args.dry_run

    try:
        staged = build_staging(stage_root, existing_manifest)
        entry = staged["entry"]
        if args.dry_run:
            print(
                f"Staged build {entry['build_id']} ({entry['title']!r}) at {staged['root']}\n"
                f"Manifest lists {len(staged['manifest']['builds'])} build(s)"
            )
            return 0

        uploaded = upload_tree(s3, bucket, staged["root"], entry["build_id"])
        print(
            f"Published build {entry['build_id']} ({entry['title']!r}) to {BASE_PREFIX}/ "
            f"({len(uploaded)} objects, {len(staged['manifest']['builds'])} build(s) in manifest)"
        )
        return 0
    finally:
        if cleanup:
            shutil.rmtree(stage_root, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
