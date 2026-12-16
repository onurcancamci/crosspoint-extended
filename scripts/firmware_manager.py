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
import sys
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


class BadRequest(ValueError):
    """The caller supplied an invalid or out-of-scope target."""


class ConfigError(RuntimeError):
    """Credentials, bucket or client configuration is missing/invalid."""


class ManifestError(RuntimeError):
    """The remote web-preview manifest cannot be safely updated."""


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


def build_groups(objects: list[dict], manifest: dict | None) -> list[dict]:
    entries: dict[str, dict] = {}
    if isinstance(manifest, dict):
        for entry in manifest.get("builds", []):
            if isinstance(entry, dict) and entry.get("build_id"):
                entries[str(entry["build_id"])] = entry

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
            entry = entries.get(build_id)
            if entry is not None:
                group["version"] = str(entry.get("version") or build_id)
                group["title"] = group["version"]
                group["metadata"] = {
                    "built_at": entry.get("built_at") or "",
                    "git_sha": entry.get("git_sha") or "",
                    "short_sha": entry.get("short_sha") or "",
                    "dirty": bool(entry.get("dirty", False)),
                }
        elif group["kind"] in ("firmware", "web-preview-latest") and group["version"] is None:
            group["version"] = group["title"]

    kind_order = {
        "firmware": 0,
        "web-preview": 1,
        "web-preview-latest": 2,
        "other": 3,
        "web-preview-files": 4,
    }
    return sorted(
        groups.values(),
        key=lambda group: (
            kind_order.get(group["kind"], 9),
            str(group.get("title", "")).lower(),
        ),
    )


def manifest_summary(manifest: dict | None) -> dict | None:
    if manifest is None:
        return None
    builds = []
    for entry in manifest.get("builds", []):
        if not isinstance(entry, dict):
            continue
        builds.append(
            {
                "build_id": entry.get("build_id", ""),
                "version": entry.get("version", ""),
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


def list_artifacts(s3, bucket: str) -> dict:
    objects = list_objects_under(s3, bucket, ROOT_PREFIX)
    manifest = None
    manifest_error = None
    try:
        manifest = read_manifest(s3, bucket)
    except ManifestError as exc:
        manifest_error = str(exc)
    groups = build_groups(objects, manifest)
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
        elif isinstance(exc, ManifestError):
            self._send_json(409, {"error": str(exc)})
        elif isinstance(exc, UpstreamError):
            self._send_json(502, {"error": str(exc)})
        else:
            sys.stderr.write(f"unexpected error: {type(exc).__name__}\n")
            self._send_json(500, {"error": "internal server error"})

    def do_GET(self):
        parsed = urlsplit(self.path)
        route = unquote(parsed.path)
        try:
            if route in ("/", "/index.html"):
                self._send_html(INDEX_HTML)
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
        --firmware-bg: #e7f3ec;
        --firmware-ink: #1f5a40;
        --preview-bg: #e8eefc;
        --preview-ink: #274a8a;
        --latest-bg: #f4ecda;
        --latest-ink: #725418;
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
      main { max-width: 1080px; margin: 0 auto; }
      header { display: flex; flex-wrap: wrap; justify-content: space-between; gap: 16px; margin-bottom: 18px; }
      h1 { margin: 0; font-size: 24px; font-weight: 700; letter-spacing: -0.02em; }
      header p { margin: 6px 0 0; color: var(--muted); max-width: 68ch; }
      .scope {
        display: inline-block;
        padding: 2px 8px;
        border: 1px solid var(--line);
        border-radius: 999px;
        background: var(--card);
        font: 12px/1.5 ui-monospace, SFMono-Regular, Menlo, monospace;
      }
      .toolbar { display: flex; flex-wrap: wrap; align-items: center; gap: 10px; margin: 16px 0; }
      .status { flex: 1 1 260px; color: var(--muted); font-size: 13px; }
      .status.error { color: var(--danger); }
      .status.ok { color: var(--accent); }
      button, .button {
        display: inline-flex;
        align-items: center;
        justify-content: center;
        gap: 6px;
        padding: 7px 11px;
        border: 1px solid var(--line);
        border-radius: 7px;
        background: var(--card);
        color: var(--ink);
        text-decoration: none;
        font: inherit;
        font-size: 12px;
        font-weight: 620;
        white-space: nowrap;
        cursor: pointer;
      }
      button:hover, .button:hover { background: #efece3; }
      button.primary { background: var(--accent); border-color: var(--accent); color: var(--accent-ink); }
      button.primary:hover { filter: brightness(1.07); background: var(--accent); }
      button.danger { color: var(--danger); border-color: #e4b9b5; background: var(--danger-bg); }
      button.danger:hover { background: #ffe5e2; }
      button:disabled { opacity: 0.55; cursor: default; }
      .panel {
        display: flex;
        flex-wrap: wrap;
        align-items: center;
        justify-content: space-between;
        gap: 12px 20px;
        padding: 12px 16px;
        margin-bottom: 16px;
        border: 1px solid var(--line);
        border-radius: 10px;
        background: var(--card);
      }
      .panel .label { font-size: 12px; text-transform: uppercase; letter-spacing: 0.07em; color: var(--muted); }
      .panel .value { font-weight: 650; }
      .panel .note { color: var(--muted); font-size: 12px; }
      .groups { display: grid; gap: 14px; }
      .group {
        border: 1px solid var(--line);
        border-radius: 10px;
        background: var(--card);
        overflow: hidden;
        box-shadow: 0 8px 22px rgba(0, 0, 0, 0.035);
      }
      .group-head {
        display: flex;
        flex-wrap: wrap;
        align-items: center;
        justify-content: space-between;
        gap: 10px 16px;
        padding: 12px 14px;
        border-bottom: 1px solid var(--line);
        background: #fbf9f3;
      }
      .group-title { display: flex; flex-wrap: wrap; align-items: center; gap: 8px; font-weight: 680; font-size: 14px; }
      .badge {
        display: inline-block;
        padding: 1px 7px;
        border-radius: 999px;
        font-size: 11px;
        font-weight: 650;
        background: #ece8de;
        color: #514b40;
      }
      .badge.firmware { background: var(--firmware-bg); color: var(--firmware-ink); }
      .badge.web-preview { background: var(--preview-bg); color: var(--preview-ink); }
      .badge.web-preview-latest { background: var(--latest-bg); color: var(--latest-ink); }
      .group-meta { margin-top: 3px; color: var(--muted); font-size: 12px; overflow-wrap: anywhere; }
      .actions { display: flex; flex-wrap: wrap; align-items: center; gap: 6px; }
      table { width: 100%; border-collapse: collapse; }
      th, td { padding: 9px 14px; text-align: left; vertical-align: middle; border-bottom: 1px solid #ece8de; }
      tr:last-child td { border-bottom: 0; }
      th {
        font-size: 11px;
        font-weight: 650;
        text-transform: uppercase;
        letter-spacing: 0.06em;
        color: var(--muted);
        background: #fffdf8;
      }
      td.path {
        font: 12px/1.45 ui-monospace, SFMono-Regular, Menlo, monospace;
        overflow-wrap: anywhere;
      }
      td.size, td.date { color: var(--muted); font-size: 12px; white-space: nowrap; }
      td.row-actions { text-align: right; white-space: nowrap; }
      .empty, .error-box {
        padding: 20px;
        border: 1px dashed var(--line);
        border-radius: 10px;
        color: var(--muted);
        background: var(--card);
      }
      .error-box { color: var(--danger); border-color: #e4b9b5; background: var(--danger-bg); }
      footer { margin-top: 22px; color: var(--muted); font-size: 12px; }
      code { font: 12px/1.4 ui-monospace, SFMono-Regular, Menlo, monospace; }
      @media (max-width: 720px) {
        th.date, td.date { display: none; }
        th, td { padding: 8px 10px; }
      }
    </style>
  </head>
  <body>
    <main>
      <header>
        <div>
          <h1>CrossPoint firmware manager</h1>
          <p>Browse, download and clean up published CrossPoint X4 Pro firmware and web previews. Local-only tool scoped to <span class="scope">firmwares/</span>.</p>
        </div>
        <div class="actions">
          <button type="button" id="refresh" class="primary">Refresh</button>
        </div>
      </header>

      <div class="toolbar">
        <div id="status" class="status">Loading artifacts…</div>
      </div>

      <section class="panel" id="summary"></section>
      <div id="manifest-error"></div>
      <section class="groups" id="groups"></section>

      <footer>
        Deletes require confirmation and are permanently applied in S3. Only keys beneath
        <code>firmwares/</code> can be listed, downloaded or deleted. Deleting a web-preview
        build prefix also removes its entry from <code>firmwares/web-preview/manifest.json</code>;
        the <code>latest/</code> alias is an uploaded copy and is not repointed automatically.
      </footer>
    </main>

    <script>
      (function () {
        var statusEl = document.getElementById("status");
        var summaryEl = document.getElementById("summary");
        var manifestErrorEl = document.getElementById("manifest-error");
        var groupsEl = document.getElementById("groups");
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
          if (!value) return "unknown";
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
          if (kind === "web-preview-latest") return "latest alias";
          if (kind === "web-preview-files") return "manifest / root files";
          return "other";
        }

        function setStatus(message, tone) {
          statusEl.textContent = message;
          statusEl.className = "status" + (tone ? " " + tone : "");
        }

        function renderSummary(data) {
          summaryEl.innerHTML = "";
          var totalSize = 0;
          data.objects.forEach(function (item) { totalSize += Number(item.size) || 0; });
          var stats = [
            ["Objects", String(data.objects.length)],
            ["Total size", formatBytes(totalSize)],
            ["Groups", String(data.groups.length)],
            ["S3 scope", data.prefix],
          ];
          stats.forEach(function (pair) {
            var block = el("div");
            block.appendChild(el("div", "label", pair[0]));
            block.appendChild(el("div", "value", pair[1]));
            summaryEl.appendChild(block);
          });
          if (data.manifest) {
            var manifest = el("div");
            manifest.appendChild(el("div", "label", "Web preview manifest"));
            manifest.appendChild(
              el(
                "div",
                "value",
                data.manifest.builds.length + " build(s) · updated " + formatDate(data.manifest.updated_at),
              ),
            );
            manifest.appendChild(el("div", "note", "latest/ is a published copy; the switcher picks the newest manifest entry."));
            summaryEl.appendChild(manifest);
          }
        }

        function renderObjectRow(item) {
          var row = el("tr");
          row.appendChild(el("td", "path", item.key));
          row.appendChild(el("td", "size", formatBytes(item.size)));
          var changed = el("td", "date", formatDate(item.last_modified));
          changed.title = item.last_modified || "";
          row.appendChild(changed);

          var actions = el("td", "row-actions");
          var download = el("a", "button", "Download");
          download.href = "/api/download?key=" + encodeURIComponent(item.key);
          actions.appendChild(download);

          var remove = el("button", "danger", "Delete");
          remove.type = "button";
          remove.addEventListener("click", function () {
            var question = "Delete this object permanently?\n\n" + item.key + "\n\nThis cannot be undone.";
            if (!window.confirm(question)) return;
            postDelete({ mode: "object", key: item.key, confirm: true }, "Deleted " + item.key);
          });
          actions.appendChild(remove);
          row.appendChild(actions);
          return row;
        }

        function renderGroup(group) {
          var section = el("section", "group");
          var head = el("div", "group-head");
          var info = el("div");

          var title = el("div", "group-title");
          title.appendChild(el("span", "badge " + group.kind, kindLabel(group.kind)));
          var label = group.title;
          if (group.kind === "web-preview" && group.build_id && group.build_id !== group.version) {
            label = group.version + " · " + group.build_id;
          }
          title.appendChild(el("span", "", label));
          info.appendChild(title);

          var metaParts = [];
          if (group.path) metaParts.push(group.path);
          metaParts.push(group.object_count + " object" + (group.object_count === 1 ? "" : "s"));
          metaParts.push(formatBytes(group.total_size));
          if (group.last_modified) metaParts.push("updated " + formatDate(group.last_modified));
          if (group.metadata) {
            if (group.metadata.short_sha) metaParts.push("commit " + group.metadata.short_sha);
            if (group.metadata.built_at) metaParts.push("built " + formatDate(group.metadata.built_at));
            if (group.metadata.dirty) metaParts.push("dirty tree");
          }
          info.appendChild(el("div", "group-meta", metaParts.join(" · ")));
          head.appendChild(info);

          if (group.delete_prefix) {
            var actions = el("div", "actions");
            var removePrefix = el("button", "danger", "Delete prefix");
            removePrefix.type = "button";
            removePrefix.addEventListener("click", function () {
              var question =
                "Delete this entire prefix permanently?\n\n" +
                group.delete_prefix +
                "\n" +
                group.object_count +
                " object(s) will be removed." +
                (group.kind === "web-preview"
                  ? "\n\nIts manifest.json entry will also be removed. latest/ is not changed."
                  : "") +
                "\n\nThis cannot be undone.";
              if (!window.confirm(question)) return;
              postDelete(
                { mode: "prefix", prefix: group.delete_prefix, confirm: true },
                "Deleted prefix " + group.delete_prefix,
              );
            });
            actions.appendChild(removePrefix);
            head.appendChild(actions);
          }
          section.appendChild(head);

          var table = el("table");
          var thead = el("thead");
          var headRow = el("tr");
          ["Object key", "Size", "Last modified", ""].forEach(function (text, index) {
            var th = el("th", index === 3 ? "row-actions" : "", text);
            headRow.appendChild(th);
          });
          thead.appendChild(headRow);
          table.appendChild(thead);

          var tbody = el("tbody");
          group.objects.forEach(function (item) {
            tbody.appendChild(renderObjectRow(item));
          });
          table.appendChild(tbody);
          section.appendChild(table);
          return section;
        }

        function render(data) {
          renderSummary(data);
          manifestErrorEl.innerHTML = "";
          if (data.manifest_error) {
            manifestErrorEl.appendChild(el("div", "error-box", data.manifest_error));
          }
          groupsEl.innerHTML = "";
          if (!data.groups.length) {
            groupsEl.appendChild(el("div", "empty", "No artifacts found beneath firmwares/."));
            return;
          }
          data.groups.forEach(function (group) {
            groupsEl.appendChild(renderGroup(group));
          });
        }

        function load() {
          setStatus("Loading artifacts…");
          return fetch("/api/artifacts", { cache: "no-store" })
            .then(function (response) {
              return response.json().then(function (data) {
                if (!response.ok) throw new Error(data.error || "request failed (" + response.status + ")");
                return data;
              });
            })
            .then(function (data) {
              render(data);
              setStatus(
                data.objects.length + " object(s) across " + data.groups.length + " group(s) beneath " + data.prefix,
                "ok",
              );
            })
            .catch(function (error) {
              groupsEl.innerHTML = "";
              setStatus(error && error.message ? error.message : String(error), "error");
            });
        }

        function postDelete(body, successMessage) {
          fetch("/api/delete", {
            method: "POST",
            headers: { "Content-Type": "application/json" },
            body: JSON.stringify(body),
          })
            .then(function (response) {
              return response.json().then(function (data) {
                if (!response.ok) throw new Error(data.error || "delete failed (" + response.status + ")");
                return data;
              });
            })
            .then(function (data) {
              var message = successMessage;
              if (data.mode === "prefix") {
                message = "Deleted " + data.deleted_count + " object(s) from " + data.prefix;
                if (data.manifest_updated) message += " and updated manifest.json";
              }
              setStatus(message, "ok");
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


def serve(
    s3,
    bucket: str,
    host: str = "127.0.0.1",
    port: int = 8787,
) -> None:
    server = ThreadingHTTPServer((host, port), ManagerHandler)
    server.s3 = s3
    server.bucket = bucket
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
