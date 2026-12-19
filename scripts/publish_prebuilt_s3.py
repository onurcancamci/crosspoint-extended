#!/usr/bin/env python3
"""Publish the immutable X4 Pro prebuilt artifact cache to S3.

Layout (only latest.json is mutable and is written last):

  firmwares/prebuilt/<firmware-key>/<build-id>/
    firmware/crosspoint-<version>-x4pro.bin
    firmware/crosspoint-<version>-x4pro-full.bin
    firmware/provenance.json
    simulator/simulator_x4_pro-build.tar.zst
    web-preview/web-preview-objects.tar.zst
    manifest.json
  firmwares/prebuilt/latest.json

Only the trusted main-branch workflow may pass ``--latest``. Without
``--latest`` the immutable package objects are uploaded/staged without touching
the latest pointer.

Credentials and bucket configuration are reused from publish_firmware_s3.py
(``AWS_BUCKET_NAME``, ``AWS_USER_ID``, ``AWS_USER_KEY``, optional
``AWS_REGION``/``AWS_DEFAULT_REGION`` and ``AWS_ENDPOINT_URL`` /
``S3_ENDPOINT_URL``). Secrets, the bucket name and the endpoint are never
printed.

Usage:
  python3 scripts/publish_prebuilt_s3.py --dry-run --latest --git-ref refs/heads/main
  python3 scripts/publish_prebuilt_s3.py --latest
"""

from __future__ import annotations

import argparse
import configparser
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
from dataclasses import dataclass
from datetime import datetime, timezone

SCRIPT_DIR = pathlib.Path(__file__).resolve().parent
if str(SCRIPT_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPT_DIR))

import prebuilt_cache as cache  # noqa: E402
import publish_firmware_s3 as fw_publish  # noqa: E402

IMMUTABLE_CACHE = "public, max-age=31536000, immutable"
REVALIDATE_CACHE = "no-cache, max-age=0, must-revalidate"
APP_ONLY_SOURCE_PREFIXES = (
    "apps/",
    "sdk/runtime/",
    "sdk/framework/toybox/",
)


class PublishError(fw_publish.PublishError):
    """A safe-to-print publish failure (no credentials, bucket or endpoint)."""


@dataclass
class Package:
    root: pathlib.Path
    stage_root: pathlib.Path
    package_dir: pathlib.Path
    firmware_key: str
    preview_key: str
    apps_key: str
    build_id: str
    manifest_key: str
    manifest: dict
    latest: dict
    upload_keys: list[tuple[str, pathlib.Path, str]]


def git_value(root: pathlib.Path, *args: str) -> str:
    try:
        result = subprocess.run(
            ["git", "-C", str(root), *args],
            text=True,
            capture_output=True,
            check=False,
        )
    except OSError:
        return ""
    return result.stdout.strip() if result.returncode == 0 else ""


def git_dirty(root: pathlib.Path) -> bool:
    try:
        result = subprocess.run(
            ["git", "-C", str(root), "status", "--porcelain", "--untracked-files=no"],
            text=True,
            capture_output=True,
            check=False,
        )
    except OSError:
        return False
    return result.returncode == 0 and bool(result.stdout.strip())


def platformio_version(root: pathlib.Path) -> str:
    parser = configparser.ConfigParser()
    ini = root / "platformio.ini"
    if not ini.is_file():
        return "0.0.0"
    parser.read(ini, encoding="utf-8")
    if parser.has_option("crosspoint", "version"):
        return parser.get("crosspoint", "version").strip()
    return "0.0.0"


def require_main_ref(root: pathlib.Path, ref_override: str | None = None) -> str:
    ref = (ref_override or "").strip()
    if not ref:
        ref = (os.environ.get("GITHUB_REF") or "").strip()
    if not ref:
        branch = git_value(root, "rev-parse", "--abbrev-ref", "HEAD")
        ref = f"refs/heads/{branch}" if branch and branch != "HEAD" else ""
    if ref not in ("main", "refs/heads/main"):
        raise PublishError(
            "refusing to update firmwares/prebuilt/latest.json from a non-main ref "
            f"({ref or 'detached/unknown'})"
        )
    return "main"


def default_build_id(root: pathlib.Path, timestamp: str, commit: str) -> str:
    try:
        stamp = datetime.strptime(timestamp, "%Y-%m-%dT%H:%M:%SZ").strftime(
            "%Y%m%dT%H%M%SZ"
        )
    except ValueError:
        stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    short = commit[:7] if commit else "unknown"
    suffix = "-dirty" if git_dirty(root) else ""
    return cache.validate_build_id(f"{stamp}-{short}{suffix}")


def read_source_title(root: pathlib.Path, override: str | None = None) -> str:
    if override and override.strip():
        return override.strip()
    subject = git_value(root, "log", "-1", "--format=%s")
    return subject or "prebuilt"


def _is_app_source(rel: str) -> bool:
    return rel == "src/activities/apps/SimulatorTallyApp.c" or rel.startswith(
        APP_ONLY_SOURCE_PREFIXES
    )


def _web_preview_object_entries(
    objects_dir: pathlib.Path, keys: cache.CacheKeys
) -> list[tuple[pathlib.Path, str]]:
    if not objects_dir.is_dir():
        raise PublishError(
            f"web-preview object cache is missing: {objects_dir}; run web-preview/build/build.py first"
        )
    entries: list[tuple[pathlib.Path, str]] = []
    for path in sorted(objects_dir.iterdir()):
        if not path.is_file():
            continue
        if path.suffix == ".meta":
            continue
        if path.suffix not in (".o", ".a"):
            continue
        meta_path = path.with_suffix(".meta")
        if not meta_path.is_file():
            raise PublishError(
                f"missing metadata for {path.name}; rebuild with web-preview/build/build.py --clean"
            )
        try:
            meta = json.loads(meta_path.read_text())
        except (OSError, json.JSONDecodeError) as exc:
            raise PublishError(
                f"invalid metadata for {path.name}; rebuild with web-preview/build/build.py --clean"
            ) from exc
        if (
            not isinstance(meta, dict)
            or meta.get("schema") != cache.SCHEMA_VERSION
            or meta.get("kind") not in ("firmware", "app")
        ):
            raise PublishError(
                f"outdated metadata for {path.name}; rebuild with web-preview/build/build.py --clean"
            )
        if meta.get("preview_key") != keys.preview_key:
            raise PublishError(
                f"stale preview_key in {meta_path.name}; rebuild web-preview with "
                "web-preview/build/build.py --clean"
            )
        source = str(meta.get("source") or "")
        if meta.get("kind") == "app" or _is_app_source(source):
            continue
        rel = path.relative_to(objects_dir).as_posix()
        entries.append((path, f"web-preview/build/.build/obj/{rel}"))
        entries.append((meta_path, f"web-preview/build/.build/obj/{meta_path.name}"))
    if not any(arc.endswith(".o") for _, arc in entries):
        raise PublishError("web-preview object cache contains no firmware objects")
    return entries


def stage_package(
    *,
    root: pathlib.Path,
    version: str,
    commit: str,
    timestamp: str,
    build_id: str | None = None,
    app_bin: pathlib.Path | None = None,
    full_bin: pathlib.Path | None = None,
    sim_build_dir: pathlib.Path | None = None,
    sim_libdeps_dir: pathlib.Path | None = None,
    sconsign: pathlib.Path | None = None,
    web_preview_dir: pathlib.Path | None = None,
    stage_root: pathlib.Path | None = None,
    title: str | None = None,
    branch: str = "main",
    log=print,
) -> Package:
    root = root.resolve()
    cache.validate_component(version, "version")
    timestamp = timestamp.strip()
    keys = cache.compute_keys(root)
    if build_id is None:
        build_id = default_build_id(root, timestamp, commit)
    cache.validate_build_id(build_id)
    version_app_name, version_full_name = cache._firmware_filenames(version)

    app_bin = pathlib.Path(
        app_bin or root / ".pio" / "build" / "x4pro-gh_release" / "firmware.bin"
    )
    full_bin = pathlib.Path(
        full_bin or root / ".pio" / "build" / "x4pro-gh_release" / "firmware.factory.bin"
    )
    sim_build_dir = pathlib.Path(
        sim_build_dir or root / ".pio" / "build" / "simulator_x4_pro"
    )
    sim_libdeps_dir = pathlib.Path(
        sim_libdeps_dir or root / ".pio" / "libdeps" / "simulator_x4_pro"
    )
    web_preview_dir = pathlib.Path(web_preview_dir or root / "web-preview")
    if sconsign is None:
        candidates = sorted((root / ".cache").glob(".sconsign*.dblite"))
        sconsign = candidates[0] if candidates else root / ".cache" / ".sconsign313.dblite"
    sconsign = pathlib.Path(sconsign)
    project_checksum = root / ".pio" / "build" / "project.checksum"

    for label, path in (
        ("app firmware", app_bin),
        ("full firmware", full_bin),
        ("simulator build tree", sim_build_dir / "program"),
        ("simulator libdeps", sim_libdeps_dir),
        ("PlatformIO project checksum", project_checksum),
        ("SCons signature data", sconsign),
        ("web-preview baseline", web_preview_dir / "emulator" / "firmware.js"),
    ):
        if not path.is_file() and not path.is_dir():
            raise PublishError(f"{label} input is missing: {path}")
    if app_bin.stat().st_size <= 0 or full_bin.stat().st_size <= 0:
        raise PublishError("firmware binaries must be non-empty")

    emulator_dir = web_preview_dir / "emulator"
    required_emulator = ["firmware.js", "firmware.wasm", "firmware.data", "provenance.json"]
    for name in required_emulator:
        if not (emulator_dir / name).is_file():
            raise PublishError(f"web-preview baseline is missing {name}")
    if not (emulator_dir / "apps" / "apps.json").is_file():
        raise PublishError("web-preview baseline is missing staged apps/apps.json")
    try:
        baseline_provenance = json.loads(
            (emulator_dir / "provenance.json").read_text()
        )
    except (OSError, json.JSONDecodeError) as exc:
        raise PublishError("web-preview baseline provenance.json is invalid") from exc
    if not isinstance(baseline_provenance, dict):
        raise PublishError("web-preview baseline provenance.json must be an object")
    if "preview_key" in baseline_provenance and baseline_provenance["preview_key"] != keys.preview_key:
        raise PublishError(
            "web-preview baseline preview_key does not match current inputs; rebuild the preview"
        )
    if "apps_key" in baseline_provenance and baseline_provenance["apps_key"] != keys.apps_key:
        raise PublishError(
            "web-preview baseline apps_key does not match current bundled apps; rebuild and restage apps"
        )

    if stage_root is None:
        stage_root = root / "build" / "prebuilt" / "stage" / build_id
    stage_root = pathlib.Path(stage_root).resolve()
    package_dir = (
        stage_root
        / "firmwares"
        / "prebuilt"
        / keys.firmware_key
        / build_id
    )
    if package_dir.exists():
        shutil.rmtree(package_dir)
    package_dir.mkdir(parents=True, exist_ok=True)

    firmware_dir = package_dir / "firmware"
    firmware_dir.mkdir(parents=True, exist_ok=True)
    staged_app = firmware_dir / version_app_name
    staged_full = firmware_dir / version_full_name
    shutil.copy2(app_bin, staged_app)
    shutil.copy2(full_bin, staged_full)
    app_sha = cache.sha256_file(staged_app)
    full_sha = cache.sha256_file(staged_full)
    provenance = {
        "schema": 1,
        "target": "x4pro",
        "version": version,
        "commit": commit,
        "date": timestamp,
        "build_id": build_id,
        "firmware_key": keys.firmware_key,
        "checksums": {
            version_app_name: f"sha256:{app_sha}",
            version_full_name: f"sha256:{full_sha}",
        },
        "files": [
            {
                "name": version_app_name,
                "size": staged_app.stat().st_size,
                "sha256": app_sha,
            },
            {
                "name": version_full_name,
                "size": staged_full.stat().st_size,
                "sha256": full_sha,
            },
        ],
    }
    provenance_path = firmware_dir / "provenance.json"
    provenance_path.write_text(json.dumps(provenance, indent=2) + "\n")

    simulator_dir = package_dir / "simulator"
    simulator_dir.mkdir(parents=True, exist_ok=True)
    simulator_archive = simulator_dir / "simulator_x4_pro-build.tar.zst"
    log("Packaging simulator build tree ...")
    generated_entries: list[tuple[pathlib.Path, str]] = []
    for generated in sorted((root / "src").rglob("*.generated.h")):
        if generated.is_file():
            generated_entries.append(
                (generated, generated.relative_to(root).as_posix())
            )
    for rel_generated in (
        "lib/I18n/I18nKeys.h",
        "lib/I18n/I18nStrings.h",
        "lib/I18n/I18nStrings.cpp",
    ):
        path = root / rel_generated
        if path.is_file():
            generated_entries.append((path, rel_generated))
    cache.create_tar_zst(
        simulator_archive,
        [
            (project_checksum, ".pio/build/project.checksum"),
            (sim_build_dir, ".pio/build/simulator_x4_pro"),
            (sim_libdeps_dir, ".pio/libdeps/simulator_x4_pro"),
            (sconsign, f".cache/{sconsign.name}"),
            *generated_entries,
        ],
        excluded={
            ".pio/build/simulator_x4_pro/sim_apps",
            ".pio/build/simulator_x4_pro/src/activities/apps/SimulatorTallyApp.o",
            ".pio/build/simulator_x4_pro/src/activities/apps/SimulatorTallyApp.d",
            ".pio/build/simulator_x4_pro/.prebuilt-cache.json",
        },
        include_git_prefixes=(".pio/libdeps/simulator_x4_pro",),
    )

    web_dir = package_dir / "web-preview"
    web_dir.mkdir(parents=True, exist_ok=True)
    web_archive = web_dir / "web-preview-objects.tar.zst"
    objects_dir = web_preview_dir / "build" / ".build" / "obj"
    log("Packaging web-preview firmware objects and baseline ...")
    web_entries = _web_preview_object_entries(objects_dir, keys)
    web_entries.append((emulator_dir, "web-preview/emulator"))
    cache.create_tar_zst(
        web_archive,
        web_entries,
        excluded={
            "web-preview/build/.build/cache.json",
            "web-preview/emulator/.prebuilt-cache.json",
        },
    )

    artifacts_files = {
        "firmware.app": (version_app_name, staged_app, "application/octet-stream"),
        "firmware.full": (version_full_name, staged_full, "application/octet-stream"),
        "firmware.provenance": ("provenance.json", provenance_path, "application/json"),
        "simulator.tree": (
            "simulator/simulator_x4_pro-build.tar.zst",
            simulator_archive,
            "application/zstd",
        ),
        "web-preview.objects": (
            "web-preview/web-preview-objects.tar.zst",
            web_archive,
            "application/zstd",
        ),
    }

    source = {
        "commit": commit,
        "version": version,
        "timestamp": timestamp,
        "branch": branch,
        "title": read_source_title(root, title),
    }
    package_prefix = cache.validate_package_prefix(keys.firmware_key, build_id)
    artifacts: dict[str, dict] = {}
    upload_entries: list[tuple[pathlib.Path, str, str]] = []
    for name, (relative, path, content_type) in artifacts_files.items():
        relative_key = {
            "firmware.app": f"firmware/{version_app_name}",
            "firmware.full": f"firmware/{version_full_name}",
            "firmware.provenance": "firmware/provenance.json",
            "simulator.tree": "simulator/simulator_x4_pro-build.tar.zst",
            "web-preview.objects": "web-preview/web-preview-objects.tar.zst",
        }[name]
        key = cache.validate_prebuilt_key(package_prefix + relative_key)
        artifacts[name] = {
            "key": key,
            "size": path.stat().st_size,
            "sha256": cache.sha256_file(path),
        }
        upload_entries.append((path, key, content_type))

    manifest = {
        "schema": cache.SCHEMA_VERSION,
        "package": "crosspoint-x4pro-prebuilt",
        "firmware_key": keys.firmware_key,
        "preview_key": keys.preview_key,
        "apps_key": keys.apps_key,
        "build_id": build_id,
        "source": source,
        "artifacts": artifacts,
    }
    manifest_path = package_dir / "manifest.json"
    manifest_path.write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n")
    manifest_key = cache.validate_prebuilt_key(package_prefix + "manifest.json")
    manifest_size = manifest_path.stat().st_size
    manifest_sha = cache.sha256_file(manifest_path)
    upload_entries.append((manifest_path, manifest_key, "application/json"))

    latest = {
        "schema": cache.SCHEMA_VERSION,
        "firmware_key": keys.firmware_key,
        "preview_key": keys.preview_key,
        "apps_key": keys.apps_key,
        "build_id": build_id,
        "manifest_key": manifest_key,
        "manifest_size": manifest_size,
        "manifest_sha256": manifest_sha,
        "checksums": {"manifest.json": f"sha256:{manifest_sha}"},
        "source": source,
    }
    latest_path = stage_root / "firmwares" / "prebuilt" / "latest.json"
    latest_path.write_text(json.dumps(latest, indent=2, sort_keys=True) + "\n")

    upload_keys: list[tuple[str, pathlib.Path, str]] = [
        (key, path, content_type)
        for path, key, content_type in upload_entries
    ]
    # latest.json is intentionally appended only when publish_package is asked
    # to update the pointer; it is never part of the immutable package list.
    return Package(
        root=root,
        stage_root=stage_root,
        package_dir=package_dir,
        firmware_key=keys.firmware_key,
        preview_key=keys.preview_key,
        apps_key=keys.apps_key,
        build_id=build_id,
        manifest_key=manifest_key,
        manifest=manifest,
        latest=latest,
        upload_keys=upload_keys,
    )


def _upload_bytes(s3, bucket: str, key: str, body: bytes, content_type: str, cache_control: str) -> None:
    cache.validate_prebuilt_key(key)
    try:
        s3.put_object(
            Bucket=bucket,
            Key=key,
            Body=body,
            ContentType=content_type,
            CacheControl=cache_control,
        )
    except Exception as exc:
        raise PublishError(
            f"S3 upload failed for {key} ({fw_publish.error_code(exc)})"
        ) from exc


def publish_package(
    package: Package,
    *,
    s3=None,
    bucket: str = "",
    dry_run: bool = False,
    update_latest: bool = False,
    log=print,
) -> list[str]:
    latest_path = package.stage_root / "firmwares" / "prebuilt" / "latest.json"
    uploaded: list[str] = []
    for key, path, content_type in package.upload_keys:
        cache.validate_prebuilt_key(key)
        if dry_run:
            log(f"dry-run: would upload {key} ({path.stat().st_size} bytes)")
        else:
            _upload_bytes(
                s3,
                bucket,
                key,
                path.read_bytes(),
                content_type,
                IMMUTABLE_CACHE,
            )
            log(f"uploaded {key}")
        uploaded.append(key)
    if update_latest:
        latest_bytes = latest_path.read_bytes()
        if dry_run:
            log(
                f"dry-run: would update {cache.LATEST_KEY} last "
                f"({len(latest_bytes)} bytes)"
            )
        else:
            _upload_bytes(
                s3,
                bucket,
                cache.LATEST_KEY,
                latest_bytes,
                "application/json",
                REVALIDATE_CACHE,
            )
            log(f"updated {cache.LATEST_KEY}")
        uploaded.append(cache.LATEST_KEY)
    else:
        log(
            "latest.json not updated (pass --latest on main to advance the trusted pointer)"
        )
    return uploaded


def _publish_s3_client(bucket: str, access_key: str, secret_key: str, region: str | None, endpoint: str | None):
    return fw_publish.make_s3_client(bucket, access_key, secret_key, region, endpoint)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", default=None, help="repository root")
    parser.add_argument("--version", default=None, help="firmware version (default: platformio.ini)")
    parser.add_argument("--commit", default=None, help="source commit (default: HEAD)")
    parser.add_argument("--timestamp", default=None, help="UTC timestamp (default: now)")
    parser.add_argument("--build-id", default=None, help="override path-safe build-id")
    parser.add_argument("--app-bin", default=None, help="app-only firmware binary")
    parser.add_argument("--full-bin", default=None, help="full USB-install firmware binary")
    parser.add_argument("--sim-build-dir", default=None, help="simulator build directory")
    parser.add_argument("--sim-libdeps-dir", default=None, help="simulator libdeps directory")
    parser.add_argument("--sconsign", default=None, help="SCons signature database")
    parser.add_argument("--web-preview-dir", default=None, help="web-preview directory")
    parser.add_argument("--apps-dir", default=None, help="baseline SD-card apps directory")
    parser.add_argument("--stage-dir", default=None, help="local staging directory")
    parser.add_argument("--title", default=None, help="source title metadata")
    parser.add_argument("--latest", action="store_true", help="update latest.json (main only)")
    parser.add_argument("--git-ref", default=None, help="override ref used by the --latest guard")
    parser.add_argument("--dry-run", action="store_true", help="stage locally without uploading")
    parser.add_argument("--region", default=None, help="override S3 region")
    parser.add_argument(
        "--endpoint-url",
        default=os.environ.get("AWS_ENDPOINT_URL") or os.environ.get("S3_ENDPOINT_URL"),
        help="custom S3-compatible endpoint URL",
    )
    args = parser.parse_args(argv)

    try:
        root = pathlib.Path(args.root or SCRIPT_DIR.parent).resolve()
        commit = args.commit or git_value(root, "rev-parse", "HEAD") or "unknown"
        timestamp = args.timestamp or cache.utc_now()
        version = args.version or platformio_version(root)
        branch = "main"
        if args.latest:
            branch = require_main_ref(root, args.git_ref)
        else:
            branch = git_value(root, "rev-parse", "--abbrev-ref", "HEAD") or "unknown"
        package = stage_package(
            root=root,
            version=version,
            commit=commit,
            timestamp=timestamp,
            build_id=args.build_id,
            app_bin=args.app_bin,
            full_bin=args.full_bin,
            sim_build_dir=args.sim_build_dir,
            sim_libdeps_dir=args.sim_libdeps_dir,
            sconsign=args.sconsign,
            web_preview_dir=args.web_preview_dir,
            stage_root=args.stage_dir,
            title=args.title,
            branch=branch,
        )
        if args.dry_run:
            publish_package(
                package,
                dry_run=True,
                update_latest=args.latest,
            )
        else:
            bucket, access_key, secret_key = fw_publish.resolve_config()
            s3 = _publish_s3_client(
                bucket, access_key, secret_key, args.region, args.endpoint_url
            )
            publish_package(
                package,
                s3=s3,
                bucket=bucket,
                update_latest=args.latest,
            )
    except (PublishError, cache.PrebuiltError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2
    print(
        f"Prebuilt package {package.build_id} staged beneath "
        f"{package.package_dir.relative_to(package.stage_root).as_posix()} "
        f"({len(package.upload_keys)} immutable objects)"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
