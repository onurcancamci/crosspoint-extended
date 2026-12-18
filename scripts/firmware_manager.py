#!/usr/bin/env python3
"""Local-only browser UI for managing firmware artifacts under firmwares/ in S3.

Required environment variables (never printed or logged):
  AWS_BUCKET_NAME, AWS_USER_ID, AWS_USER_KEY

Optional environment variables:
  AWS_REGION / AWS_DEFAULT_REGION   S3 region (auto-discovered when omitted)
  AWS_ENDPOINT_URL / S3_ENDPOINT_URL  custom S3-compatible endpoint

Every S3 list/read/delete is restricted to the fixed ``firmwares/`` prefix.
The server binds to 127.0.0.1 by default.

Usage:
    python3 scripts/firmware_manager.py [--port 8787] [--host 127.0.0.1]
                                        [--region REGION] [--endpoint-url URL]
"""

from __future__ import annotations

import argparse
import json
import os
import pathlib
import posixpath
import shutil
import sys
import tempfile
from datetime import datetime, timezone
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, unquote, urlsplit

ROOT_PREFIX = "firmwares/"
FIRMWARE_PREFIX = "firmwares/firmware/"
WEB_PREVIEW_PREFIX = "firmwares/web-preview/"
MANIFEST_KEY = "firmwares/web-preview/manifest.json"

IMMUTABLE_CACHE = "public, max-age=31536000, immutable"
REVALIDATE_CACHE = "no-cache, max-age=0, must-revalidate"
MAX_REQUEST_BYTES = 64 * 1024

PREVIEW_CONTENT_TYPES = {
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


class BadRequest(ValueError):
    """The caller supplied an invalid or out-of-scope target."""


class ConfigError(RuntimeError):
    """Credentials, bucket or client configuration is missing/invalid."""


class ManifestError(RuntimeError):
    """The remote web-preview manifest cannot be safely updated."""


class NotFound(LookupError):
    """The requested managed object or preview build does not exist."""


class UpstreamError(RuntimeError):
    """An S3 operation failed; the message is safe to show/log."""


def _error_code(exc: Exception) -> str:
    response = getattr(exc, "response", None)
    if isinstance(response, dict):
        error = response.get("Error") or {}
        code = error.get("Code")
        if code:
            return str(code)
    return type(exc).__name__


def _utc_now() -> str:
    return datetime.now(timezone.utc).replace(microsecond=0).isoformat().replace("+00:00", "Z")


def _iso_time(value) -> str:
    if isinstance(value, datetime):
        if value.tzinfo is None:
            value = value.replace(tzinfo=timezone.utc)
        return value.astimezone(timezone.utc).replace(microsecond=0).isoformat().replace("+00:00", "Z")
    return str(value or "")


def _contains_bad_chars(value: str) -> bool:
    return "\\" in value or any(ord(ch) < 32 or ord(ch) == 127 for ch in value)


def validate_object_key(key) -> str:
    """Return a normalized object key only when it is strictly under firmwares/."""
    if not isinstance(key, str) or not key:
        raise BadRequest("an object key is required")
    if _contains_bad_chars(key) or "//" in key or key.startswith("/") or key.endswith("/"):
        raise BadRequest("invalid object key")
    parts = key.split("/")
    if len(parts) < 2 or parts[0] != "firmwares":
        raise BadRequest("only keys under firmwares/ are allowed")
    if any(part in ("", ".", "..") for part in parts):
        raise BadRequest("only keys under firmwares/ are allowed")
    if not key.startswith(ROOT_PREFIX) or posixpath.normpath(key) != key:
        raise BadRequest("only keys under firmwares/ are allowed")
    return key


def validate_prefix(prefix, *, for_delete: bool = False) -> str:
    """Validate a directory-style prefix strictly under firmwares/."""
    if not isinstance(prefix, str) or not prefix:
        raise BadRequest("a prefix is required")
    if _contains_bad_chars(prefix) or "//" in prefix or not prefix.endswith("/"):
        raise BadRequest("invalid prefix")
    if not prefix.startswith(ROOT_PREFIX):
        raise BadRequest("only prefixes under firmwares/ are allowed")
    if prefix != ROOT_PREFIX:
        trimmed = prefix[:-1]
        parts = trimmed.split("/")
        if len(parts) < 2 or any(part in ("", ".", "..") for part in parts):
            raise BadRequest("only prefixes under firmwares/ are allowed")
        if posixpath.normpath(trimmed) != trimmed:
            raise BadRequest("only prefixes under firmwares/ are allowed")
    if for_delete and prefix in (ROOT_PREFIX, FIRMWARE_PREFIX, WEB_PREVIEW_PREFIX):
        raise BadRequest("refusing to delete an entire top-level firmwares/ namespace")
    return prefix


def web_preview_build_id(prefix: str) -> str | None:
    """Return <build-id> for firmwares/web-preview/<build-id>/, else None."""
    if not prefix.startswith(WEB_PREVIEW_PREFIX):
        return None
    rest = prefix[len(WEB_PREVIEW_PREFIX) :]
    if not rest.endswith("/"):
        return None
    rest = rest[:-1]
    if not rest or "/" in rest:
        return None
    return rest


def resolve_s3_config() -> tuple[str, str, str]:
    bucket = os.environ.get("AWS_BUCKET_NAME", "").strip()
    access_key = os.environ.get("AWS_USER_ID", "").strip()
    secret_key = os.environ.get("AWS_USER_KEY", "").strip()
    if not bucket or not access_key or not secret_key:
        raise ConfigError(
            "Missing S3 configuration: set AWS_BUCKET_NAME, AWS_USER_ID and AWS_USER_KEY "
            "in the environment."
        )
    return bucket, access_key, secret_key


def create_s3_client(
    bucket: str,
    access_key: str,
    secret_key: str,
    region: str | None = None,
    endpoint_url: str | None = None,
):
    try:
        import boto3
    except ImportError as exc:
        raise ConfigError(
            "boto3 is required for the firmware manager. Install it with: python3 -m pip install boto3"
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
            raise ConfigError(
                f"Could not discover the S3 region ({_error_code(exc)}); pass --region or set AWS_REGION."
            ) from exc
    return session.client("s3", region_name=discovered, endpoint_url=endpoint_url)


def read_manifest(s3, bucket: str) -> dict | None:
    try:
        response = s3.get_object(Bucket=bucket, Key=MANIFEST_KEY)
    except Exception as exc:
        if _error_code(exc) in ("NoSuchKey", "NotFound", "404"):
            return None
        raise UpstreamError(f"S3 manifest read failed ({_error_code(exc)})") from exc

    raw = response["Body"].read()
    if not raw.strip():
        return {"schema": 1, "builds": []}
    try:
        data = json.loads(raw)
    except (json.JSONDecodeError, UnicodeDecodeError) as exc:
        raise ManifestError("web-preview manifest is not valid JSON; refusing to update it") from exc
    if not isinstance(data, dict) or not isinstance(data.get("builds", []), list):
        raise ManifestError("web-preview manifest has an unexpected shape; refusing to update it")
    return data


def write_manifest(s3, bucket: str, manifest: dict) -> None:
    payload = (json.dumps(manifest, indent=2) + "\n").encode("utf-8")
    try:
        s3.put_object(
            Bucket=bucket,
            Key=MANIFEST_KEY,
            Body=payload,
            ContentType="application/json",
            CacheControl=REVALIDATE_CACHE,
        )
    except Exception as exc:
        raise UpstreamError(f"S3 manifest update failed ({_error_code(exc)})") from exc


def _entry_matches_build(entry, build_id: str) -> bool:
    if not isinstance(entry, dict):
        return False
    if str(entry.get("build_id", "")) == build_id:
        return True
    path = str(entry.get("path", "")).lstrip("/")
    return path == f"{build_id}/" or path.startswith(f"{build_id}/")


def plan_manifest_removal(s3, bucket: str, build_id: str) -> tuple[dict | None, int]:
    manifest = read_manifest(s3, bucket)
    if manifest is None:
        return None, 0
    builds = manifest.get("builds", [])
    kept = [entry for entry in builds if not _entry_matches_build(entry, build_id)]
    removed = len(builds) - len(kept)
    if not removed:
        return None, 0
    updated = dict(manifest)
    updated["builds"] = kept
    updated["updated_at"] = _utc_now()
    return updated, removed


def list_objects_under(s3, bucket: str, prefix: str) -> list[dict]:
    validate_prefix(prefix)
    objects: list[dict] = []
    token = None
    while True:
        kwargs = {"Bucket": bucket, "Prefix": prefix}
        if token:
            kwargs["ContinuationToken"] = token
        try:
            response = s3.list_objects_v2(**kwargs)
        except Exception as exc:
            raise UpstreamError(f"S3 list failed ({_error_code(exc)})") from exc
        for item in response.get("Contents", []) or []:
            key = item.get("Key", "")
            try:
                validate_object_key(key)
            except BadRequest:
                continue
            if not key.startswith(prefix):
                continue
            objects.append(
                {
                    "key": key,
                    "size": int(item.get("Size") or 0),
                    "last_modified": _iso_time(item.get("LastModified")),
                    "etag": str(item.get("ETag") or "").strip('"'),
                }
            )
        if not response.get("IsTruncated"):
            break
        token = response.get("NextContinuationToken")
        if not token:
            break
    objects.sort(key=lambda item: item["key"])
    return objects


def _group_descriptor(key: str) -> dict:
    rel = key[len(ROOT_PREFIX) :]
    parts = rel.split("/")

    if parts[0] == "firmware" and len(parts) >= 3 and parts[1]:
        version = parts[1]
        prefix = f"{FIRMWARE_PREFIX}{version}/"
        return {
            "id": prefix,
            "kind": "firmware",
            "title": version,
            "version": version,
            "path": prefix,
            "delete_prefix": prefix,
        }

    if parts[0] == "web-preview":
        if len(parts) >= 3 and parts[1] == "latest":
            prefix = f"{WEB_PREVIEW_PREFIX}latest/"
            return {
                "id": prefix,
                "kind": "web-preview-latest",
                "title": "latest",
                "version": "latest",
                "path": prefix,
                "delete_prefix": prefix,
            }
        if len(parts) >= 3 and parts[1]:
            build_id = parts[1]
            prefix = f"{WEB_PREVIEW_PREFIX}{build_id}/"
            return {
                "id": prefix,
                "kind": "web-preview",
                "title": build_id,
                "build_id": build_id,
                "version": build_id,
                "path": prefix,
                "delete_prefix": prefix,
            }
        return {
            "id": "web-preview-root-files",
            "kind": "web-preview-files",
            "title": "web-preview root files",
            "version": None,
            "path": WEB_PREVIEW_PREFIX,
            "delete_prefix": None,
        }

    parent = key.rsplit("/", 1)[0] + "/"
    rel_parent = parent[len(ROOT_PREFIX) :].rstrip("/")
    deletable = parent if parent not in (ROOT_PREFIX, FIRMWARE_PREFIX, WEB_PREVIEW_PREFIX) else None
    return {
        "id": f"other:{parent}",
        "kind": "other",
        "title": rel_parent or "(root)",
        "version": None,
        "path": parent,
        "delete_prefix": deletable,
    }


GENERIC_TITLES = {"", "head", "latest", "main", "master"}


def _meaningful_title(value, *, build_id: str = "", version: str = "") -> str:
    title = str(value or "").strip()
    if not title:
        return ""
    lowered = title.casefold()
    if lowered in GENERIC_TITLES:
        return ""
    if any(code and lowered == str(code).casefold() for code in (build_id, version)):
        return ""
    return title


def _pick_display_title(entry: dict, provenance: dict, build_id: str, version: str) -> str:
    candidates = (
        entry.get("title") if isinstance(entry, dict) else None,
        provenance.get("title") if isinstance(provenance, dict) else None,
        entry.get("commit_subject") if isinstance(entry, dict) else None,
        provenance.get("commit_subject") if isinstance(provenance, dict) else None,
    )
    for candidate in candidates:
        title = _meaningful_title(candidate, build_id=build_id, version=version)
        if title:
            return title
    return ""


def _build_metadata(entry: dict, provenance: dict, title: str) -> dict:
    def pick(*keys):
        for source in (entry, provenance):
            if not isinstance(source, dict):
                continue
            for key in keys:
                value = source.get(key)
                if value not in (None, ""):
                    return value
        return ""

    return {
        "title": title,
        "built_at": pick("built_at"),
        "git_sha": pick("git_sha"),
        "short_sha": pick("short_sha"),
        "dirty": bool(pick("dirty")),
        "commit_subject": pick("commit_subject"),
        "branch": pick("branch"),
    }


def _latest_manifest_entry(entries: dict[str, dict]) -> dict | None:
    if not entries:
        return None
    return max(
        entries.values(),
        key=lambda entry: (str(entry.get("built_at") or ""), str(entry.get("build_id") or "")),
    )


def build_groups(
    objects: list[dict],
    manifest: dict | None,
    *,
    latest_provenance: dict | None = None,
    provenances: dict[str, dict] | None = None,
) -> list[dict]:
    entries: dict[str, dict] = {}
    if isinstance(manifest, dict):
        for entry in manifest.get("builds", []):
            if isinstance(entry, dict) and entry.get("build_id"):
                entries[str(entry["build_id"])] = entry
    builds_provenance = provenances or {}

    groups: dict[str, dict] = {}
    for obj in objects:
        descriptor = _group_descriptor(obj["key"])
        group = groups.get(descriptor["id"])
        if group is None:
            group = dict(descriptor)
            group["objects"] = []
            group["metadata"] = None
            groups[descriptor["id"]] = group
        group["objects"].append(obj)

    for group in groups.values():
        group["objects"].sort(key=lambda item: item["key"])
        group["object_count"] = len(group["objects"])
        group["total_size"] = sum(item["size"] for item in group["objects"])
        group["last_modified"] = max(
            (item["last_modified"] for item in group["objects"]), default=""
        )
        if group["kind"] == "web-preview":
            build_id = group.get("build_id") or group["title"]
            entry = entries.get(build_id) or {}
            nested = entry.get("provenance") if isinstance(entry.get("provenance"), dict) else {}
            fetched = builds_provenance.get(build_id) if isinstance(builds_provenance.get(build_id), dict) else {}
            provenance = {**nested, **fetched}
            version = str(entry.get("version") or provenance.get("version") or build_id)
            title = _pick_display_title(entry, provenance, build_id, version)
            if not title:
                title = str(entry.get("title") or provenance.get("title") or version or build_id).strip()
            group["version"] = version
            group["title"] = title or "Web preview"
            group["metadata"] = _build_metadata(entry, provenance, group["title"])
        elif group["kind"] in ("firmware", "web-preview-latest") and group["version"] is None:
            group["version"] = group["title"]
        if group["kind"] == "web-preview":
            run_id = group.get("build_id") or group["title"]
            group["run_path"] = f"/run/{run_id}/"
        elif group["kind"] == "web-preview-latest":
            group["run_path"] = "/run/latest/"

    latest_group = next(
        (group for group in groups.values() if group["kind"] == "web-preview-latest"),
        None,
    )
    if latest_group is not None:
        source_group = None
        source_entry = None
        source_provenance = latest_provenance if isinstance(latest_provenance, dict) else {}
        source_build_id = str(source_provenance.get("build_id") or "")
        source_version = str(source_provenance.get("version") or "")
        source_title = _pick_display_title({}, source_provenance, source_build_id, source_version)
        if not source_title:
            source_entry = _latest_manifest_entry(entries)
            if source_entry is not None:
                source_build_id = source_build_id or str(source_entry.get("build_id") or "")
                nested = (
                    source_entry.get("provenance")
                    if isinstance(source_entry.get("provenance"), dict)
                    else {}
                )
                source_group = groups.get(f"{WEB_PREVIEW_PREFIX}{source_build_id}/")
                if source_group is not None:
                    source_title = source_group["title"]
                else:
                    source_version = str(source_entry.get("version") or source_build_id)
                    source_title = _pick_display_title(
                        source_entry, nested, source_build_id, source_version
                    ) or str(source_entry.get("title") or source_version or source_build_id)
        if not source_title:
            preview_groups = [group for group in groups.values() if group["kind"] == "web-preview"]
            if preview_groups:
                source_group = max(
                    preview_groups, key=lambda group: group.get("last_modified", "")
                )
                source_build_id = source_build_id or str(source_group.get("build_id") or "")
                source_title = source_group["title"]

        latest_group["title"] = source_title or "Latest web preview"
        if source_build_id:
            latest_group["source_build_id"] = source_build_id
        if source_group is not None and source_group.get("metadata"):
            latest_group["metadata"] = dict(source_group["metadata"])
            latest_group["metadata"]["title"] = latest_group["title"]
        elif source_entry is not None or source_provenance:
            latest_group["metadata"] = _build_metadata(
                source_entry or {}, source_provenance, latest_group["title"]
            )

    return sorted(
        groups.values(),
        key=lambda group: (
            group.get("last_modified", ""),
            str(group.get("title", "")).lower(),
        ),
        reverse=True,
    )


def web_preview_build_prefix(build_id: str) -> str:
    """Return the validated S3 prefix for a web-preview build id (or ``latest``)."""
    if not isinstance(build_id, str) or not build_id:
        raise BadRequest("a web-preview build is required")
    if build_id == "latest":
        return f"{WEB_PREVIEW_PREFIX}latest/"
    if (
        "/" in build_id
        or "\\" in build_id
        or _contains_bad_chars(build_id)
        or build_id in (".", "..")
    ):
        raise BadRequest("invalid web-preview build id")
    prefix = f"{WEB_PREVIEW_PREFIX}{build_id}/"
    validate_prefix(prefix)
    return prefix


def prepare_web_preview(s3, bucket: str, build_id: str, cache_root: pathlib.Path) -> pathlib.Path:
    """Download (or reuse cached) files for one web-preview build under temp storage."""
    prefix = web_preview_build_prefix(build_id)
    objects = list_objects_under(s3, bucket, prefix)
    if not objects:
        raise NotFound("web-preview build not found")
    dest = pathlib.Path(cache_root) / ("latest" if build_id == "latest" else build_id)
    signature = json.dumps(
        [[item["key"], item["size"], item["etag"]] for item in objects], sort_keys=True
    )
    signature_path = dest / ".build-signature"
    if signature_path.is_file():
        try:
            if signature_path.read_text() == signature:
                return dest
        except OSError:
            pass
    if dest.exists():
        shutil.rmtree(dest)
    dest.mkdir(parents=True, exist_ok=True)
    for item in objects:
        key = item["key"]
        rel = key[len(prefix) :]
        parts = pathlib.PurePosixPath(rel).parts
        if not rel or not parts or any(part in ("", ".", "..") for part in parts):
            continue
        local = dest.joinpath(*parts)
        local.parent.mkdir(parents=True, exist_ok=True)
        try:
            body = s3.get_object(Bucket=bucket, Key=key)["Body"].read()
        except Exception as exc:
            raise UpstreamError(f"S3 preview download failed ({_error_code(exc)})") from exc
        local.write_bytes(body)
    signature_path.write_text(signature)
    return dest


def preview_content_type(path: pathlib.Path) -> str:
    return PREVIEW_CONTENT_TYPES.get(path.suffix.lower(), "application/octet-stream")


def manifest_summary(manifest: dict | None) -> dict | None:
    if manifest is None:
        return None
    builds = []
    for entry in manifest.get("builds", []):
        if not isinstance(entry, dict):
            continue
        build_id = str(entry.get("build_id", ""))
        version = str(entry.get("version", ""))
        provenance = entry.get("provenance") if isinstance(entry.get("provenance"), dict) else {}
        title = _pick_display_title(entry, provenance, build_id, version) or str(
            entry.get("title") or provenance.get("title") or version or build_id
        )
        builds.append(
            {
                "build_id": build_id,
                "title": title,
                "commit_subject": entry.get("commit_subject", ""),
                "branch": entry.get("branch", ""),
                "version": version,
                "built_at": entry.get("built_at", ""),
                "git_sha": entry.get("git_sha", ""),
                "short_sha": entry.get("short_sha", ""),
                "dirty": bool(entry.get("dirty", False)),
                "path": entry.get("path", ""),
            }
        )
    return {
        "schema": manifest.get("schema", 1),
        "updated_at": manifest.get("updated_at", ""),
        "latest": manifest.get("latest", "latest/"),
        "builds": builds,
    }


def read_json_object(s3, bucket: str, key: str) -> dict | None:
    try:
        raw = s3.get_object(Bucket=bucket, Key=key)["Body"].read()
        data = json.loads(raw)
    except Exception:
        return None
    return data if isinstance(data, dict) else None


def preview_build_id_from_key(key: str) -> str | None:
    if not key.startswith(WEB_PREVIEW_PREFIX) or not key.endswith("/provenance.json"):
        return None
    rest = key[len(WEB_PREVIEW_PREFIX) : -len("/provenance.json")]
    if not rest or "/" in rest or rest in (".", "..", "latest"):
        return None
    return rest


def list_artifacts(s3, bucket: str) -> dict:
    objects = list_objects_under(s3, bucket, ROOT_PREFIX)
    manifest = None
    manifest_error = None
    try:
        manifest = read_manifest(s3, bucket)
    except ManifestError as exc:
        manifest_error = str(exc)

    entries: dict[str, dict] = {}
    if isinstance(manifest, dict):
        for entry in manifest.get("builds", []):
            if isinstance(entry, dict) and entry.get("build_id"):
                entries[str(entry["build_id"])] = entry

    provenances: dict[str, dict] = {}
    latest_provenance = None
    for obj in objects:
        key = obj["key"]
        if key == f"{WEB_PREVIEW_PREFIX}latest/provenance.json":
            latest_provenance = read_json_object(s3, bucket, key)
            continue
        build_id = preview_build_id_from_key(key)
        if not build_id:
            continue
        entry = entries.get(build_id) or {}
        nested = entry.get("provenance") if isinstance(entry.get("provenance"), dict) else {}
        version = str(entry.get("version") or "")
        if not _pick_display_title(entry, nested, build_id, version):
            provenance = read_json_object(s3, bucket, key)
            if provenance is not None:
                provenances[build_id] = provenance

    groups = build_groups(
        objects,
        manifest,
        latest_provenance=latest_provenance,
        provenances=provenances,
    )
    return {
        "prefix": ROOT_PREFIX,
        "objects": objects,
        "groups": groups,
        "manifest": manifest_summary(manifest),
        "manifest_error": manifest_error,
    }


def _delete_keys(s3, bucket: str, keys: list[str]) -> int:
    for key in keys:
        validate_object_key(key)
    for start in range(0, len(keys), 1000):
        batch = keys[start : start + 1000]
        try:
            response = s3.delete_objects(
                Bucket=bucket,
                Delete={"Objects": [{"Key": key} for key in batch], "Quiet": True},
            )
        except Exception as exc:
            raise UpstreamError(f"S3 delete failed ({_error_code(exc)})") from exc
        errors = response.get("Errors") or []
        if errors:
            codes = sorted({str(error.get("Code") or "Error") for error in errors})
            raise UpstreamError(f"S3 delete failed ({', '.join(codes)})")
    return len(keys)


def delete_object(s3, bucket: str, key: str, confirm: bool) -> dict:
    if confirm is not True:
        raise BadRequest("explicit confirmation is required before deleting an object")
    key = validate_object_key(key)
    try:
        s3.delete_object(Bucket=bucket, Key=key)
    except Exception as exc:
        raise UpstreamError(f"S3 delete failed ({_error_code(exc)})") from exc
    return {"mode": "object", "deleted": [key], "deleted_count": 1}


def delete_prefix(s3, bucket: str, prefix: str, confirm: bool) -> dict:
    if confirm is not True:
        raise BadRequest("explicit confirmation is required before deleting a prefix")
    prefix = validate_prefix(prefix, for_delete=True)

    build_id = web_preview_build_id(prefix)
    manifest_plan = None
    manifest_removed = 0
    if build_id and build_id != "latest":
        manifest_plan, manifest_removed = plan_manifest_removal(s3, bucket, build_id)

    keys = [item["key"] for item in list_objects_under(s3, bucket, prefix)]
    deleted_count = _delete_keys(s3, bucket, keys)

    manifest_updated = False
    if manifest_plan is not None and manifest_removed:
        write_manifest(s3, bucket, manifest_plan)
        manifest_updated = True

    return {
        "mode": "prefix",
        "prefix": prefix,
        "deleted": keys,
        "deleted_count": deleted_count,
        "manifest_updated": manifest_updated,
        "removed_manifest_builds": manifest_removed,
    }


class ManagerHandler(BaseHTTPRequestHandler):
    server_version = "FirmwareManager/1.0"

    def log_message(self, fmt, *args):
        route = urlsplit(getattr(self, "path", "")).path or "-"
        sys.stderr.write(f"{self.command} {route}\n")

    def _send_json(self, status: int, payload: dict) -> None:
        body = json.dumps(payload).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def _send_html(self, html: str) -> None:
        body = html.encode("utf-8")
        self.send_response(200)
        self.send_header("Content-Type", "text/html; charset=utf-8")
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("Referrer-Policy", "no-referrer")
        self.send_header(
            "Content-Security-Policy",
            "default-src 'self'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; "
            "img-src 'self' data:; connect-src 'self'; base-uri 'none'; form-action 'none'",
        )
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def _read_json_body(self) -> dict:
        try:
            length = int(self.headers.get("Content-Length", "0"))
        except ValueError as exc:
            raise BadRequest("invalid Content-Length") from exc
        if length <= 0 or length > MAX_REQUEST_BYTES:
            raise BadRequest("JSON request body is required and must be small")
        raw = self.rfile.read(length)
        try:
            data = json.loads(raw)
        except (json.JSONDecodeError, UnicodeDecodeError) as exc:
            raise BadRequest("invalid JSON request body") from exc
        if not isinstance(data, dict):
            raise BadRequest("JSON request body must be an object")
        return data

    def _presign_download(self, key: str) -> str:
        filename = key.rsplit("/", 1)[-1]
        safe_filename = "".join(ch for ch in filename if ch not in '"\r\n\\')
        try:
            return self.server.s3.generate_presigned_url(
                "get_object",
                Params={
                    "Bucket": self.server.bucket,
                    "Key": key,
                    "ResponseContentDisposition": f'attachment; filename="{safe_filename}"',
                },
                ExpiresIn=300,
            )
        except Exception as exc:
            raise UpstreamError(f"could not create download URL ({_error_code(exc)})") from exc

    def _handle_exception(self, exc: Exception) -> None:
        if isinstance(exc, BadRequest):
            self._send_json(400, {"error": str(exc)})
        elif isinstance(exc, NotFound):
            self._send_json(404, {"error": str(exc)})
        elif isinstance(exc, ManifestError):
            self._send_json(409, {"error": str(exc)})
        elif isinstance(exc, UpstreamError):
            self._send_json(502, {"error": str(exc)})
        else:
            sys.stderr.write(f"unexpected error: {type(exc).__name__}\n")
            self._send_json(500, {"error": "internal server error"})

    def _serve_preview_file(self, build_id: str, rel: str) -> None:
        cache_root = getattr(self.server, "preview_cache_root", None) or default_preview_cache_root()
        build_dir = prepare_web_preview(self.server.s3, self.server.bucket, build_id, cache_root)
        rel = rel.lstrip("/") or "index.html"
        if rel.endswith("/"):
            rel += "index.html"
        if "\\" in rel or any(part in ("", ".", "..") for part in rel.split("/")):
            raise BadRequest("invalid preview path")
        root = build_dir.resolve()
        target = (root / rel).resolve()
        if target != root and root not in target.parents:
            raise BadRequest("invalid preview path")
        if not target.is_file():
            raise NotFound("preview file not found")
        body = target.read_bytes()
        self.send_response(200)
        self.send_header("Content-Type", preview_content_type(target))
        self.send_header("Cache-Control", "no-store")
        self.send_header("Cross-Origin-Opener-Policy", "same-origin")
        self.send_header("Cross-Origin-Embedder-Policy", "require-corp")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        parsed = urlsplit(self.path)
        route = unquote(parsed.path)
        try:
            if route in ("/", "/index.html"):
                self._send_html(INDEX_HTML)
                return
            if route.startswith("/run/"):
                rest = route[len("/run/") :]
                if "/" not in rest:
                    if not rest:
                        raise NotFound("preview build not found")
                    self.send_response(302)
                    self.send_header("Location", f"/run/{rest}/")
                    self.send_header("Cache-Control", "no-store")
                    self.send_header("Content-Length", "0")
                    self.end_headers()
                    return
                build_id, rel = rest.split("/", 1)
                self._serve_preview_file(build_id, rel)
                return
            if route == "/api/artifacts":
                self._send_json(200, list_artifacts(self.server.s3, self.server.bucket))
                return
            if route == "/api/download":
                params = parse_qs(parsed.query, keep_blank_values=True)
                keys = params.get("key") or []
                if len(keys) != 1:
                    raise BadRequest("exactly one key query parameter is required")
                key = validate_object_key(keys[0])
                url = self._presign_download(key)
                self.send_response(302)
                self.send_header("Location", url)
                self.send_header("Cache-Control", "no-store")
                self.send_header("Content-Length", "0")
                self.end_headers()
                return
            self._send_json(404, {"error": "not found"})
        except Exception as exc:
            self._handle_exception(exc)

    def do_POST(self):
        route = unquote(urlsplit(self.path).path)
        try:
            if route != "/api/delete":
                self._send_json(404, {"error": "not found"})
                return
            body = self._read_json_body()
            confirm = body.get("confirm") is True
            mode = body.get("mode")
            if mode is None:
                if "prefix" in body and "key" not in body:
                    mode = "prefix"
                elif "key" in body:
                    mode = "object"
                else:
                    raise BadRequest("specify an object key or prefix")
            if mode == "object":
                key = body.get("key")
                if not isinstance(key, str):
                    raise BadRequest("an object key is required")
                result = delete_object(self.server.s3, self.server.bucket, key, confirm)
            elif mode == "prefix":
                prefix = body.get("prefix")
                if not isinstance(prefix, str):
                    raise BadRequest("a prefix is required")
                result = delete_prefix(self.server.s3, self.server.bucket, prefix, confirm)
                build_id = web_preview_build_id(validate_prefix(prefix))
                if build_id:
                    cache_root = getattr(self.server, "preview_cache_root", None) or default_preview_cache_root()
                    shutil.rmtree(pathlib.Path(cache_root) / build_id, ignore_errors=True)
            else:
                raise BadRequest("mode must be 'object' or 'prefix'")
            self._send_json(200, result)
        except Exception as exc:
            self._handle_exception(exc)


INDEX_HTML = r"""<!doctype html>
<html lang="en">
  <head>
    <meta charset="utf-8" />
    <meta name="viewport" content="width=device-width, initial-scale=1" />
    <title>CrossPoint firmware manager</title>
    <link rel="icon" href="data:," />
    <style>
      :root {
        color-scheme: light;
        --ink: #161616;
        --paper: #f7f5ef;
        --card: #fffdf8;
        --muted: #66625a;
        --line: #d9d4c8;
        --accent: #245a42;
        --accent-ink: #fff;
        --danger: #9a2b2b;
        --danger-bg: #fff2f0;
      }
      * { box-sizing: border-box; }
      body {
        margin: 0;
        min-height: 100vh;
        padding: 32px 18px 56px;
        background: var(--paper);
        color: var(--ink);
        font: 14px/1.45 -apple-system, BlinkMacSystemFont, "Segoe UI", sans-serif;
      }
      main { max-width: 780px; margin: 0 auto; }
      header {
        display: flex;
        flex-wrap: wrap;
        align-items: flex-start;
        justify-content: space-between;
        gap: 12px;
        margin-bottom: 18px;
      }
      h1 { margin: 0; font-size: 24px; font-weight: 700; letter-spacing: -0.02em; }
      header p { margin: 5px 0 0; color: var(--muted); font-size: 13px; }
      code { font: 12px/1.4 ui-monospace, SFMono-Regular, Menlo, monospace; }
      button, .button {
        display: inline-flex;
        align-items: center;
        justify-content: center;
        padding: 8px 13px;
        border: 1px solid var(--line);
        border-radius: 8px;
        background: var(--card);
        color: var(--ink);
        text-decoration: none;
        font: inherit;
        font-size: 13px;
        font-weight: 620;
        white-space: nowrap;
        cursor: pointer;
      }
      button:hover, .button:hover { background: #efece3; }
      .button.primary { background: var(--accent); border-color: var(--accent); color: var(--accent-ink); }
      .button.primary:hover { filter: brightness(1.07); background: var(--accent); }
      button.danger { color: var(--danger); border-color: #e4b9b5; background: var(--danger-bg); }
      button.danger:hover { background: #ffe5e2; }
      button:disabled { opacity: 0.55; cursor: default; }
      .status { margin: 0 0 14px; min-height: 20px; color: var(--muted); font-size: 13px; }
      .status.error { color: var(--danger); }
      .status.ok { color: var(--accent); }
      .list { display: grid; gap: 10px; }
      .version {
        display: flex;
        flex-wrap: wrap;
        align-items: center;
        justify-content: space-between;
        gap: 12px 18px;
        padding: 14px 16px;
        border: 1px solid var(--line);
        border-radius: 10px;
        background: var(--card);
      }
      .version-main { min-width: 0; }
      .version-title {
        display: flex;
        flex-wrap: wrap;
        align-items: center;
        gap: 8px;
        font-size: 15px;
        font-weight: 680;
      }
      .badge {
        padding: 1px 7px;
        border-radius: 999px;
        background: #ece8de;
        color: #514b40;
        font-size: 11px;
        font-weight: 650;
      }
      .badge.web-preview { background: #e8eefc; color: #274a8a; }
      .badge.web-preview-latest { background: #f4ecda; color: #725418; }
      .badge.firmware { background: #e7f3ec; color: #1f5a40; }
      .version-meta { margin-top: 4px; color: var(--muted); font-size: 12px; overflow-wrap: anywhere; }
      .actions { display: flex; flex-wrap: wrap; align-items: center; gap: 6px; }
      .empty, .error-box {
        padding: 18px;
        border: 1px dashed var(--line);
        border-radius: 10px;
        color: var(--muted);
        background: var(--card);
      }
      .error-box { color: var(--danger); border-color: #e4b9b5; background: var(--danger-bg); }
      footer { margin-top: 20px; color: var(--muted); font-size: 12px; }
    </style>
  </head>
  <body>
    <main>
      <header>
        <div>
          <h1>Firmware versions</h1>
          <p>Run a web preview or delete a whole version beneath <code>firmwares/</code>.</p>
        </div>
        <button type="button" id="refresh">Refresh</button>
      </header>
      <div id="status" class="status">Loading versions…</div>
      <div id="manifest-error"></div>
      <section id="list" class="list"></section>
      <footer>
        Deleting removes the whole version prefix in S3 after confirmation. For web previews,
        the matching <code>manifest.json</code> entry is removed too; the separate
        <code>latest/</code> copy is managed as its own row.
      </footer>
    </main>
    <script>
      (function () {
        var statusEl = document.getElementById("status");
        var listEl = document.getElementById("list");
        var manifestErrorEl = document.getElementById("manifest-error");
        var refreshEl = document.getElementById("refresh");

        function el(tag, className, text) {
          var node = document.createElement(tag);
          if (className) node.className = className;
          if (text !== undefined) node.textContent = text;
          return node;
        }

        function formatBytes(value) {
          var bytes = Number(value) || 0;
          if (bytes < 1024) return bytes + " B";
          var units = ["KB", "MB", "GB", "TB"];
          var size = bytes / 1024;
          var index = 0;
          while (size >= 1024 && index < units.length - 1) {
            size /= 1024;
            index += 1;
          }
          return size.toFixed(size >= 10 ? 1 : 2) + " " + units[index];
        }

        function formatDate(value) {
          if (!value) return "";
          var date = new Date(value);
          if (isNaN(date.getTime())) return value;
          return date.toLocaleString(undefined, {
            year: "numeric",
            month: "short",
            day: "2-digit",
            hour: "2-digit",
            minute: "2-digit",
          });
        }

        function kindLabel(kind) {
          if (kind === "firmware") return "firmware";
          if (kind === "web-preview") return "web preview";
          if (kind === "web-preview-latest") return "latest copy";
          return kind;
        }

        function setStatus(message, tone) {
          statusEl.textContent = message;
          statusEl.className = "status" + (tone ? " " + tone : "");
        }

        function renderVersion(group) {
          var row = el("article", "version");
          var main = el("div", "version-main");
          var title = el("div", "version-title");
          title.appendChild(el("span", "", group.title));
          title.appendChild(el("span", "badge " + group.kind, kindLabel(group.kind)));
          main.appendChild(title);

          var parts = [];
          if (group.last_modified) parts.push(formatDate(group.last_modified));
          parts.push(formatBytes(group.total_size));
          if (group.metadata && group.metadata.short_sha) parts.push("commit " + group.metadata.short_sha);
          if (group.metadata && group.metadata.dirty) parts.push("dirty tree");
          if (group.kind === "web-preview" && group.build_id && group.build_id !== group.title) {
            parts.push(group.build_id);
          }
          if (group.kind === "web-preview-latest" && group.source_build_id) {
            parts.push("copy of " + group.source_build_id);
          }
          main.appendChild(el("div", "version-meta", parts.join(" · ")));
          row.appendChild(main);

          var actions = el("div", "actions");
          if (group.run_path) {
            var run = el("a", "button primary", "Run");
            run.href = group.run_path;
            run.target = "_blank";
            run.rel = "noopener";
            actions.appendChild(run);
          }
          if (group.kind === "firmware") {
            var bins = group.objects.filter(function (item) { return /\.bin$/.test(item.key); });
            bins.sort(function (a, b) { return a.key.localeCompare(b.key); });
            bins.forEach(function (item) {
              var isFull = /-full\.bin$/.test(item.key);
              var link = el("a", "button", isFull ? "Full" : "App");
              link.href = "/api/download?key=" + encodeURIComponent(item.key);
              link.title = "Download " + item.key;
              actions.appendChild(link);
            });
          }
          if (group.delete_prefix) {
            var remove = el("button", "danger", group.kind === "web-preview-latest" ? "Delete latest" : "Delete version");
            remove.type = "button";
            remove.addEventListener("click", function () {
              var question =
                "Delete " + group.title + " permanently?\n\n" +
                group.delete_prefix + "\n" +
                group.object_count + " file(s) will be removed." +
                (group.kind === "web-preview"
                  ? "\n\nIts manifest.json entry will also be removed. The separate latest/ copy is not changed."
                  : "") +
                "\n\nThis cannot be undone.";
              if (!window.confirm(question)) return;
              deleteVersion(group);
            });
            actions.appendChild(remove);
          }
          row.appendChild(actions);
          return row;
        }

        function render(data) {
          manifestErrorEl.innerHTML = "";
          if (data.manifest_error) {
            manifestErrorEl.appendChild(el("div", "error-box", data.manifest_error));
          }
          var versions = data.groups.filter(function (group) {
            return (
              group.kind === "firmware" ||
              group.kind === "web-preview" ||
              group.kind === "web-preview-latest"
            );
          });
          listEl.innerHTML = "";
          if (!versions.length) {
            listEl.appendChild(el("div", "empty", "No firmware or preview versions found beneath firmwares/."));
            setStatus("0 versions", "ok");
            return;
          }
          versions.forEach(function (group) {
            listEl.appendChild(renderVersion(group));
          });
          setStatus(versions.length + " version" + (versions.length === 1 ? "" : "s"), "ok");
        }

        function load() {
          setStatus("Loading versions…");
          return fetch("/api/artifacts", { cache: "no-store" })
            .then(function (response) {
              return response.json().then(function (data) {
                if (!response.ok) throw new Error(data.error || "request failed (" + response.status + ")");
                return data;
              });
            })
            .then(render)
            .catch(function (error) {
              listEl.innerHTML = "";
              setStatus(error && error.message ? error.message : String(error), "error");
            });
        }

        function deleteVersion(group) {
          fetch("/api/delete", {
            method: "POST",
            headers: { "Content-Type": "application/json" },
            body: JSON.stringify({ mode: "prefix", prefix: group.delete_prefix, confirm: true }),
          })
            .then(function (response) {
              return response.json().then(function (data) {
                if (!response.ok) throw new Error(data.error || "delete failed (" + response.status + ")");
                return data;
              });
            })
            .then(function (data) {
              var message = "Deleted " + group.title + " (" + data.deleted_count + " file(s))";
              if (data.manifest_updated) message += " and updated manifest.json";
              return load().then(function () { setStatus(message, "ok"); });
            })
            .catch(function (error) {
              setStatus(error && error.message ? error.message : String(error), "error");
            });
        }

        refreshEl.addEventListener("click", load);
        load();
      })();
    </script>
  </body>
</html>
"""


def default_preview_cache_root() -> pathlib.Path:
    return pathlib.Path(tempfile.gettempdir()) / "crosspoint-firmware-manager-cache"


def serve(
    s3,
    bucket: str,
    host: str = "127.0.0.1",
    port: int = 8787,
    preview_cache_root: pathlib.Path | None = None,
) -> None:
    server = ThreadingHTTPServer((host, port), ManagerHandler)
    server.s3 = s3
    server.bucket = bucket
    server.preview_cache_root = pathlib.Path(preview_cache_root or default_preview_cache_root())
    print(f"Firmware manager listening on http://{host}:{port}/ (scope: {ROOT_PREFIX})", flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--port",
        type=int,
        default=int(os.environ.get("FIRMWARE_MANAGER_PORT", "8787")),
        help="local port to bind (default: 8787 or FIRMWARE_MANAGER_PORT)",
    )
    parser.add_argument(
        "--host",
        default="127.0.0.1",
        help="host interface to bind (default: 127.0.0.1, loopback only)",
    )
    parser.add_argument("--region", default=None, help="override S3 region (default: env/auto-discover)")
    parser.add_argument(
        "--endpoint-url",
        default=os.environ.get("AWS_ENDPOINT_URL") or os.environ.get("S3_ENDPOINT_URL"),
        help="custom S3-compatible endpoint URL",
    )
    args = parser.parse_args(argv)
    if not 0 <= args.port <= 65535:
        print("error: --port must be between 0 and 65535", file=sys.stderr)
        return 2

    try:
        bucket, access_key, secret_key = resolve_s3_config()
        s3 = create_s3_client(bucket, access_key, secret_key, args.region, args.endpoint_url)
    except ConfigError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2

    serve(s3, bucket, args.host, args.port)
    return 0


if __name__ == "__main__":
    sys.exit(main())
