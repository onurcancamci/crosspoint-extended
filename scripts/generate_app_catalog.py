#!/usr/bin/env python3
"""Generate the App Store catalog (apps.json) from validated staged app assets.

The input directory contains the validated release assets produced by
scripts/validate_release_apps.py (named <id>-abi<abi>-<version>.bin). Metadata
is read from each binary's .crosspoint_app section, and the exact file size and
SHA-256 are recorded for firmware-side verification.
"""

import argparse
import hashlib
import json
import re
import sys
from pathlib import Path
from urllib.parse import quote, urlsplit

REPO_ROOT = Path(__file__).resolve().parent.parent
SCRIPT_DIR = Path(__file__).resolve().parent
if str(SCRIPT_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPT_DIR))
import validate_release_apps  # noqa: E402

DEFAULT_REPO = "onurcancamci/crosspoint-extended"
APP_ID_RE = re.compile(r"^[A-Za-z0-9._-]+$")
SHA256_RE = re.compile(r"^[0-9a-f]{64}$")


def validate_entry(entry, max_bytes):
    app_id = entry["id"]
    if not isinstance(app_id, str) or not 1 <= len(app_id.encode("utf-8")) <= 31:
        raise ValueError(f"invalid catalog id {app_id!r}")
    if app_id in (".", "..") or not APP_ID_RE.fullmatch(app_id):
        raise ValueError(f"invalid catalog id {app_id!r}")
    name = entry["name"]
    if not isinstance(name, str) or not 1 <= len(name.encode("utf-8")) <= 47:
        raise ValueError(f"invalid catalog name for {app_id!r}")
    version = entry["version"]
    if not isinstance(version, int) or not 1 <= version <= 65535:
        raise ValueError(f"invalid catalog version for {app_id!r}: {version!r}")
    required_abi = entry["required_abi"]
    if not isinstance(required_abi, int) or required_abi <= 0:
        raise ValueError(f"invalid catalog required_abi for {app_id!r}: {required_abi!r}")
    size = entry["size"]
    if not isinstance(size, int) or not 0 < size <= max_bytes:
        raise ValueError(f"invalid catalog size for {app_id!r}: {size!r}")
    sha256 = entry["sha256"]
    if not isinstance(sha256, str) or not SHA256_RE.fullmatch(sha256):
        raise ValueError(f"invalid catalog sha256 for {app_id!r}")
    url = entry["download_url"]
    if not isinstance(url, str):
        raise ValueError(f"invalid download_url for {app_id!r}")
    parsed = urlsplit(url)
    if parsed.scheme != "https" or not parsed.netloc:
        raise ValueError(f"download_url must be an absolute https URL for {app_id!r}: {url!r}")


def generate_catalog(input_dir, release_tag, repo=DEFAULT_REPO):
    input_dir = Path(input_dir).resolve()
    if not input_dir.is_dir():
        raise ValueError(f"input directory not found: {input_dir}")
    if not release_tag:
        raise ValueError("release tag is required")

    max_bytes = validate_release_apps.parse_cpp_uint(validate_release_apps.APPELF_HEADER, "kMaxAppFileBytes")
    host_abi = validate_release_apps.parse_cpp_uint(validate_release_apps.APPELF_HEADER, "kHostAbiVersion")

    app_paths = sorted(input_dir.glob("*.bin"))
    if not app_paths:
        raise ValueError(f"no app binaries found in {input_dir}")

    apps = []
    seen_ids = set()
    for path in app_paths:
        try:
            raw = path.read_bytes()
        except OSError as exc:
            raise ValueError(f"{path}: cannot read: {exc}") from exc
        metadata = validate_release_apps.read_metadata(raw, path)
        if metadata["required_abi"] > host_abi:
            raise ValueError(
                f"{path}: requires ABI {metadata['required_abi']}, newer than host ABI {host_abi}"
            )
        if metadata["id"] in seen_ids:
            raise ValueError(f"duplicate app id {metadata['id']!r} in {input_dir}")
        seen_ids.add(metadata["id"])
        download_url = (
            f"https://github.com/{repo}/releases/download/"
            f"{quote(str(release_tag))}/{quote(path.name)}"
        )
        entry = {
            "id": metadata["id"],
            "name": metadata["name"],
            "version": metadata["version"],
            "required_abi": metadata["required_abi"],
            "size": len(raw),
            "sha256": hashlib.sha256(raw).hexdigest(),
            "download_url": download_url,
        }
        validate_entry(entry, max_bytes)
        apps.append(entry)

    apps.sort(key=lambda entry: entry["id"])
    return {"schema": 1, "apps": apps}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input-dir", required=True, help="directory containing validated staged *.bin assets")
    parser.add_argument("--release-tag", required=True, help="GitHub release tag used in asset download URLs")
    parser.add_argument("--output", required=True, help="path to write apps.json")
    parser.add_argument("--repo", default=DEFAULT_REPO, help="GitHub repository owner/name")
    args = parser.parse_args()

    try:
        catalog = generate_catalog(args.input_dir, args.release_tag, args.repo)
    except (ValueError, SystemExit) as exc:
        print(f"error: {exc}", file=sys.stderr)
        raise SystemExit(1)

    output = Path(args.output)
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(catalog, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"Wrote {len(catalog['apps'])} app(s) to {output}")


if __name__ == "__main__":
    main()
