"""Validate the restored simulator prebuilt-cache marker before building.

Restored simulator build trees carry ``.prebuilt-cache.json`` with the
firmware-key they were built from. If the checkout's firmware inputs changed,
the marker is stale and the whole simulator build directory is discarded so
SCons cannot reuse incompatible objects. Ordinary local builds have no marker
and are left untouched.
"""

from __future__ import annotations

import json
import pathlib
import shutil
import sys

Import("env")  # noqa: F821 - SCons injects this

PROJECT_DIR = pathlib.Path(env.subst("$PROJECT_DIR")).resolve()  # noqa: F821
BUILD_DIR = pathlib.Path(env.subst("$BUILD_DIR")).resolve()  # noqa: F821
MARKER = ".prebuilt-cache.json"


def main() -> None:
    marker_path = BUILD_DIR / MARKER
    if not marker_path.is_file():
        return
    try:
        marker = json.loads(marker_path.read_text())
    except (OSError, json.JSONDecodeError):
        marker = None
    if not isinstance(marker, dict) or marker.get("schema") != 1:
        print("[prebuilt-cache] invalid simulator cache marker; clearing build tree")
        shutil.rmtree(BUILD_DIR, ignore_errors=True)
        BUILD_DIR.mkdir(parents=True, exist_ok=True)
        return
    scripts_dir = str(PROJECT_DIR / "scripts")
    if scripts_dir not in sys.path:
        sys.path.insert(0, scripts_dir)
    import prebuilt_cache

    try:
        keys = prebuilt_cache.compute_keys(PROJECT_DIR)
    except Exception as exc:  # noqa: BLE001 - fail open to a full build
        print(f"[prebuilt-cache] could not validate simulator cache marker: {exc}")
        return
    if marker.get("firmware_key") != keys.firmware_key:
        print(
            "[prebuilt-cache] simulator firmware-key mismatch; clearing restored "
            "build tree for a full rebuild"
        )
        shutil.rmtree(BUILD_DIR, ignore_errors=True)
        BUILD_DIR.mkdir(parents=True, exist_ok=True)
        return
    print(
        "[prebuilt-cache] using restored simulator objects "
        f"({marker.get('build_id', 'unknown')})"
    )


main()
