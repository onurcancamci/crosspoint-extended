#!/usr/bin/env python3
"""Shared key computation and restore CLI for the S3 prebuilt artifact cache.

The cache layout is content-addressed and immutable:

  firmwares/prebuilt/<firmware-key>/<build-id>/
    firmware/crosspoint-<version>-x4pro.bin
    firmware/crosspoint-<version>-x4pro-full.bin
    firmware/provenance.json
    simulator/simulator_x4_pro-build.tar.zst
    web-preview/web-preview-objects.tar.zst
    manifest.json
  firmwares/prebuilt/latest.json

Only ``latest.json`` is mutable. It is written last by the main-branch
publisher after every immutable package object has uploaded successfully.

Restore usage:
  python3 scripts/prebuilt_cache.py download --profile all
  python3 scripts/prebuilt_cache.py download --profile simulator
  python3 scripts/prebuilt_cache.py download --profile web-preview

Restored files are written only under ignored/build paths:
  build/prebuilt/firmware/
  .pio/build/simulator_x4_pro/ and .pio/libdeps/simulator_x4_pro/ and .cache/
  web-preview/build/.build/ and web-preview/emulator/

S3 credentials come from the existing environment variables
``AWS_BUCKET_NAME``, ``AWS_USER_ID`` and ``AWS_USER_KEY``; optional overrides
are ``AWS_REGION``/``AWS_DEFAULT_REGION`` and
``AWS_ENDPOINT_URL``/``S3_ENDPOINT_URL``. Secrets, the bucket name and the
endpoint are never printed.
"""

from __future__ import annotations

import argparse
import ctypes
import ctypes.util
import hashlib
import io
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
from dataclasses import dataclass
from datetime import datetime, timezone
from pathlib import PurePosixPath

PREBUILT_PREFIX = "firmwares/prebuilt"
LATEST_KEY = f"{PREBUILT_PREFIX}/latest.json"
SCHEMA_VERSION = 1
SHA256_RE = re.compile(r"^[0-9a-f]{64}$")
COMPONENT_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._-]*$")
BUILD_ID_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._-]*$")

FIRMWARE_ROOT_DIRS = ("src", "lib", "include", "sdk", "boards")
FIRMWARE_ROOT_FILES = ("platformio.ini", "platformio.sim.ini")
FIRMWARE_SCRIPTS = (
    "scripts/build_cache.py",
    "scripts/build_html.py",
    "scripts/gen_app_exports.py",
    "scripts/gen_i18n.py",
    "scripts/git_branch.py",
    "scripts/patch_animatedgif.py",
    "scripts/patch_arduino_ble_controller.py",
    "scripts/patch_arduino_c61_isa.py",
    "scripts/patch_arduino_dns.py",
    "scripts/patch_arduino_rom_libc.py",
    "scripts/patch_jpegdec.py",
    "scripts/patch_pioarduino_cache.py",
    "scripts/patch_pngdec.py",
    "scripts/prebuilt_cache_guard.py",
    "scripts/sim_prebuilt_paths.py",
    "scripts/patch_sdfat.py",
    "scripts/patch_wolfssl.py",
    "scripts/register_unit_tests_target.py",
    "scripts/sccache_compiler.py",
    "scripts/sim_apps.py",
    "scripts/sim_cflags.py",
    "scripts/sim_patch.py",
    "scripts/with_object_cache.py",
)
FIRMWARE_SCRIPT_GLOBS = (
    "scripts/patch_*.py",
    "scripts/sdfat_patches/*",
    "scripts/jpegdec_patches/*",
)
PREVIEW_EXTRA_DIRS = ("web-preview/build", "web-preview/switcher")
PREVIEW_EXTRA_FILES = (
    "web-preview/apps.js",
    "web-preview/emulator.js",
    "web-preview/index.html",
    "web-preview/requirements.txt",
    "web-preview/sdcard.js",
)
APP_EXTRA_DIRS = ("apps", "include/crosspoint_apps", "sdk")
APP_EXTRA_FILES = (
    "scripts/app_exports.txt",
    "scripts/build_app.py",
    "scripts/build_apps.py",
    "scripts/gen_app_exports.py",
    "scripts/gen_calc_fonts.py",
    "scripts/gen_toybox_fonts.py",
    "scripts/sim_apps.py",
    "scripts/validate_release_apps.py",
)

GENERATED_PATHS = {
    "lib/I18n/I18nKeys.h",
    "lib/I18n/I18nStrings.h",
    "lib/I18n/I18nStrings.cpp",
}
SKIP_PARTS = {"__pycache__", ".pio", ".cache", "node_modules"}

GENERATED_RESTORE_EXACT = {
    "lib/I18n/I18nKeys.h",
    "lib/I18n/I18nStrings.h",
    "lib/I18n/I18nStrings.cpp",
}
ALLOWED_RESTORE_PREFIXES = (
    "build/prebuilt/firmware",
    ".pio/build/project.checksum",
    ".pio/build/simulator_x4_pro",
    ".pio/libdeps/simulator_x4_pro",
    ".cache",
    "web-preview/build/.build",
    "web-preview/emulator",
)
FALLBACK_COMMANDS = {
    "firmware": ("pio run -e x4pro-gh_release",),
    "simulator": ("pio run -e simulator_x4_pro",),
    "web-preview": (
        "pio run -e simulator_x4_pro -t compiledb",
        "source ~/emsdk/emsdk_env.sh",
        "python3 web-preview/build/build.py",
    ),
}


class PrebuiltError(RuntimeError):
    """A safe-to-print prebuilt cache failure (no credentials or endpoints)."""


class ChecksumMismatchError(PrebuiltError):
    """A downloaded or restored object failed size/SHA-256 validation."""


@dataclass(frozen=True)
class CacheKeys:
    firmware_key: str
    preview_key: str
    apps_key: str

    def as_dict(self) -> dict[str, str]:
        return {
            "firmware_key": self.firmware_key,
            "preview_key": self.preview_key,
            "apps_key": self.apps_key,
        }


def utc_now() -> str:
    return (
        datetime.now(timezone.utc)
        .replace(microsecond=0)
        .isoformat()
        .replace("+00:00", "Z")
    )


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def sha256_file(path: pathlib.Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as body:
        for chunk in iter(lambda: body.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def validate_component(value: str, name: str = "key") -> str:
    if not isinstance(value, str) or not value or not COMPONENT_RE.fullmatch(value):
        raise PrebuiltError(
            f"{name} must be a single path-safe component using letters, digits, '.', '_' or '-'"
        )
    return value


def validate_build_id(build_id: str) -> str:
    if (
        not isinstance(build_id, str)
        or not build_id
        or not BUILD_ID_RE.fullmatch(build_id)
        or ".." in build_id
    ):
        raise PrebuiltError("build-id must be a non-empty path-safe component")
    return build_id


def validate_sha256(value: str, name: str = "sha256") -> str:
    if not isinstance(value, str) or not SHA256_RE.fullmatch(value):
        raise PrebuiltError(f"{name} must be a lowercase 64-character SHA-256 hex digest")
    return value


def validate_prebuilt_key(key: str) -> str:
    if not isinstance(key, str) or not key:
        raise PrebuiltError("refusing an empty prebuilt object key")
    if (
        not key.startswith(PREBUILT_PREFIX + "/")
        or key.endswith("/")
        or "//" in key
        or "\\" in key
        or any(ord(ch) < 32 or ord(ch) == 127 for ch in key)
    ):
        raise PrebuiltError("refusing a key outside firmwares/prebuilt/")
    parts = key.split("/")
    if any(part in ("", ".", "..") for part in parts):
        raise PrebuiltError("refusing an unsafe prebuilt object key")
    return key


def validate_package_prefix(firmware_key: str, build_id: str) -> str:
    validate_sha256(firmware_key, "firmware_key")
    validate_build_id(build_id)
    return f"{PREBUILT_PREFIX}/{firmware_key}/{build_id}/"


def verify_checksum(
    size: int, sha256: str, expected_size: int, expected_sha256: str, name: str
) -> None:
    validate_sha256(expected_sha256, f"{name} sha256")
    if not isinstance(size, int) or size < 0 or size != expected_size:
        raise ChecksumMismatchError(
            f"size mismatch for {name}: got {size}, expected {expected_size}"
        )
    if sha256 != expected_sha256:
        raise ChecksumMismatchError(f"checksum mismatch for {name}")


def verify_bytes(data: bytes, expected_size: int, expected_sha256: str, name: str) -> None:
    verify_checksum(len(data), sha256_bytes(data), expected_size, expected_sha256, name)


def verify_file(path: pathlib.Path, expected_size: int, expected_sha256: str, name: str) -> None:
    if not path.is_file():
        raise ChecksumMismatchError(f"missing file for {name}: {path}")
    verify_checksum(path.stat().st_size, sha256_file(path), expected_size, expected_sha256, name)


def _git_output(root: pathlib.Path, args: list[str]) -> bytes | None:
    try:
        proc = subprocess.run(
            ["git", "-C", str(root), *args],
            capture_output=True,
            check=False,
        )
    except OSError:
        return None
    if proc.returncode != 0:
        return None
    return proc.stdout


def is_git_repo(root: pathlib.Path) -> bool:
    output = _git_output(root, ["rev-parse", "--is-inside-work-tree"])
    return output is not None and output.strip() == b"true"


def _excluded(rel: str) -> bool:
    posix = PurePosixPath(rel)
    parts = posix.parts
    if any(part in SKIP_PARTS for part in parts):
        return True
    if posix.name.lower().startswith("readme"):
        return True
    if rel in GENERATED_PATHS or rel.endswith(".generated.h") or rel.endswith(".pyc"):
        return True
    if parts and parts[0] == "web-preview":
        if ".build" in parts or ".publish" in parts or "emulator" in parts:
            return True
    if parts and parts[0] == "apps" and "build" in parts:
        return True
    if ".git" in parts:
        return True
    if parts and parts[0] == "lib" and len(parts) > 2 and parts[1] == "EpdFont" and parts[2] == "fontsrc":
        return True
    return False


def _in_includes(rel: str, includes: tuple[str, ...]) -> bool:
    for include in includes:
        inc = include.strip("/")
        if rel == inc or rel.startswith(inc + "/"):
            return True
    return False


def _walk_files(root: pathlib.Path, includes: tuple[str, ...]) -> set[str]:
    found: set[str] = set()
    for include in includes:
        base = root / include
        if base.is_file():
            rel = base.relative_to(root).as_posix()
            if not _excluded(rel):
                found.add(rel)
            continue
        if not base.is_dir():
            continue
        for dirpath, dirnames, filenames in os.walk(base):
            dirnames[:] = sorted(
                d
                for d in dirnames
                if d not in SKIP_PARTS
                and not (pathlib.Path(dirpath) / d).is_symlink()
                and not _excluded(
                    (pathlib.Path(dirpath) / d).relative_to(root).as_posix() + "/x"
                )
            )
            for filename in sorted(filenames):
                full = pathlib.Path(dirpath) / filename
                rel = full.relative_to(root).as_posix()
                if full.is_file() and not full.is_symlink() and not _excluded(rel):
                    found.add(rel)
    return found


def _collect_files(root: pathlib.Path, includes: tuple[str, ...]) -> list[str]:
    ordered = tuple(dict.fromkeys(p for p in includes if p))
    files: set[str] = set()
    if is_git_repo(root):
        for extra in (
            ["ls-files", "-z", "--", *ordered],
            ["ls-files", "-z", "--others", "--exclude-standard", "--", *ordered],
        ):
            output = _git_output(root, extra)
            if not output:
                continue
            for raw in output.split(b"\0"):
                if not raw:
                    continue
                rel = raw.decode("utf-8", "replace")
                if not _in_includes(rel, ordered) or _excluded(rel):
                    continue
                full = root / rel
                if full.is_file() and not full.is_symlink():
                    files.add(rel)
    else:
        files.update(_walk_files(root, ordered))
    return sorted(files)


def _hash_file_set(
    root: pathlib.Path,
    files: list[str],
    *,
    prefix: str,
    extra_lines: tuple[str, ...] = (),
) -> str:
    digest = hashlib.sha256()
    digest.update(prefix.encode("utf-8"))
    digest.update(b"\0")
    for line in extra_lines:
        digest.update(line.encode("utf-8"))
        digest.update(b"\0")
    for rel in files:
        path = root / rel
        digest.update(b"file\0")
        digest.update(rel.encode("utf-8"))
        digest.update(b"\0")
        data = path.read_bytes()
        digest.update(str(len(data)).encode("ascii"))
        digest.update(b"\0")
        digest.update(data)
        digest.update(b"\0")
    return digest.hexdigest()


def _submodule_revision(root: pathlib.Path) -> str:
    output = _git_output(root, ["ls-tree", "HEAD", "--", "freeink-sdk"])
    if output:
        text = output.decode("utf-8", "replace").strip()
        match = re.search(r"^160000 commit ([0-9a-f]{40,64})\tfreeink-sdk$", text)
        if match:
            return f"gitlink:{match.group(1)}"
    submodule = root / "freeink-sdk"
    if (submodule / ".git").exists():
        nested = _git_output(submodule, ["rev-parse", "HEAD"])
        if nested:
            return f"git:{nested.decode().strip()}"
    if submodule.is_dir():
        files = sorted(
            rel
            for rel in _walk_files(root, ("freeink-sdk",))
            if rel.startswith("freeink-sdk/")
        )
        if files:
            return "content:" + _hash_file_set(
                root, files, prefix="freeink-sdk-content-v1"
            )
    return "unavailable"


def _glob_files(root: pathlib.Path, patterns: tuple[str, ...]) -> list[str]:
    result: set[str] = set()
    for pattern in patterns:
        for path in root.glob(pattern):
            if path.is_file() and not path.is_symlink():
                rel = path.relative_to(root).as_posix()
                if not _excluded(rel):
                    result.add(rel)
    return sorted(result)


def compute_keys(root: pathlib.Path | str | None = None) -> CacheKeys:
    root_path = pathlib.Path(root or pathlib.Path(__file__).resolve().parents[1]).resolve()
    if not root_path.is_dir():
        raise PrebuiltError(f"repository root does not exist: {root_path}")

    partitions = sorted(
        path.relative_to(root_path).as_posix()
        for path in root_path.glob("partitions*.csv")
        if path.is_file()
    )
    firmware_includes = (
        *FIRMWARE_ROOT_DIRS,
        *FIRMWARE_ROOT_FILES,
        *partitions,
        *FIRMWARE_SCRIPTS,
        *_glob_files(root_path, FIRMWARE_SCRIPT_GLOBS),
    )
    firmware_files = _collect_files(root_path, firmware_includes)
    firmware_key = _hash_file_set(
        root_path,
        firmware_files,
        prefix="crosspoint-firmware-key-v1",
        extra_lines=(f"freeink-sdk={_submodule_revision(root_path)}",),
    )

    preview_includes = (
        *PREVIEW_EXTRA_DIRS,
        *PREVIEW_EXTRA_FILES,
        *_glob_files(root_path, ("web-preview/build/**/*",)),
    )
    preview_files = _collect_files(root_path, preview_includes)
    preview_digest = _hash_file_set(
        root_path,
        preview_files,
        prefix="crosspoint-preview-inputs-v1",
        extra_lines=(f"firmware-key={firmware_key}",),
    )
    preview_key = sha256_bytes(
        f"crosspoint-preview-key-v1\0{firmware_key}\0{preview_digest}".encode("utf-8")
    )

    app_includes = (
        *APP_EXTRA_DIRS,
        *APP_EXTRA_FILES,
        *_glob_files(root_path, ("apps/**/*",)),
    )
    app_files = _collect_files(root_path, app_includes)
    apps_key = _hash_file_set(
        root_path,
        app_files,
        prefix="crosspoint-apps-key-v1",
    )
    return CacheKeys(
        firmware_key=firmware_key,
        preview_key=preview_key,
        apps_key=apps_key,
    )


# ---------------------------------------------------------------------------
# S3/local object access
# ---------------------------------------------------------------------------


class LocalBucket:
    """Read-only local bucket directory used by offline restore tests."""

    def __init__(self, root: pathlib.Path):
        self.root = pathlib.Path(root)

    def get_object(self, **kwargs):
        key = validate_prebuilt_key(kwargs["Key"])
        path = self.root / key
        if not path.is_file():
            error = FileNotFoundError(f"NoSuchKey: {key}")
            error.response = {"Error": {"Code": "NoSuchKey"}}  # type: ignore[attr-defined]
            raise error
        return {"Body": io.BytesIO(path.read_bytes())}


def _safe_error_code(exc: Exception) -> str:
    response = getattr(exc, "response", None)
    if isinstance(response, dict):
        error = response.get("Error") or {}
        code = error.get("Code")
        if code:
            return str(code)
    return type(exc).__name__


def _read_object_bytes(s3_client, bucket: str, key: str) -> bytes:
    validate_prebuilt_key(key)
    try:
        response = s3_client.get_object(Bucket=bucket, Key=key)
    except Exception as exc:
        raise PrebuiltError(
            f"could not read prebuilt object {key} ({_safe_error_code(exc)})"
        ) from exc
    body = response.get("Body") if isinstance(response, dict) else response
    if hasattr(body, "read"):
        data = body.read()
    elif isinstance(body, (bytes, bytearray)):
        data = bytes(body)
    else:
        raise PrebuiltError(f"unexpected object payload for {key}")
    return bytes(data)


def _download_to_file(
    s3_client, bucket: str, key: str, dest: pathlib.Path
) -> str:
    validate_prebuilt_key(key)
    dest.parent.mkdir(parents=True, exist_ok=True)
    try:
        response = s3_client.get_object(Bucket=bucket, Key=key)
    except Exception as exc:
        raise PrebuiltError(
            f"could not download prebuilt object {key} ({_safe_error_code(exc)})"
        ) from exc
    body = response.get("Body") if isinstance(response, dict) else response
    digest = hashlib.sha256()
    size = 0
    with dest.open("wb") as out:
        if hasattr(body, "read"):
            while True:
                chunk = body.read(1024 * 1024)
                if not chunk:
                    break
                if isinstance(chunk, str):
                    chunk = chunk.encode("utf-8")
                out.write(chunk)
                digest.update(chunk)
                size += len(chunk)
        elif isinstance(body, (bytes, bytearray)):
            data = bytes(body)
            out.write(data)
            digest.update(data)
            size = len(data)
        else:
            raise PrebuiltError(f"unexpected object payload for {key}")
    return digest.hexdigest(), size


# ---------------------------------------------------------------------------
# zstd tar helpers (zstandard module, zstd CLI, or libzstd via ctypes)
# ---------------------------------------------------------------------------


def _libzstd():
    candidates = [ctypes.util.find_library("zstd"), "libzstd.so.1", "libzstd.so"]
    for candidate in candidates:
        if not candidate:
            continue
        try:
            lib = ctypes.CDLL(candidate)
        except OSError:
            continue
        lib.ZSTD_compressBound.argtypes = [ctypes.c_size_t]
        lib.ZSTD_compressBound.restype = ctypes.c_size_t
        lib.ZSTD_compress.argtypes = [
            ctypes.c_void_p,
            ctypes.c_size_t,
            ctypes.c_void_p,
            ctypes.c_size_t,
            ctypes.c_int,
        ]
        lib.ZSTD_compress.restype = ctypes.c_size_t
        lib.ZSTD_decompress.argtypes = [
            ctypes.c_void_p,
            ctypes.c_size_t,
            ctypes.c_void_p,
            ctypes.c_size_t,
        ]
        lib.ZSTD_decompress.restype = ctypes.c_size_t
        lib.ZSTD_isError.argtypes = [ctypes.c_size_t]
        lib.ZSTD_isError.restype = ctypes.c_uint
        lib.ZSTD_getErrorName.argtypes = [ctypes.c_size_t]
        lib.ZSTD_getErrorName.restype = ctypes.c_char_p
        lib.ZSTD_getFrameContentSize.argtypes = [ctypes.c_void_p, ctypes.c_size_t]
        lib.ZSTD_getFrameContentSize.restype = ctypes.c_ulonglong
        return lib
    return None


def _zstd_compress_one_shot(data: bytes) -> bytes:
    lib = _libzstd()
    if lib is None:
        raise PrebuiltError(
            "zstd support is unavailable; install the Python 'zstandard' package or libzstd"
        )
    bound = lib.ZSTD_compressBound(len(data))
    out = ctypes.create_string_buffer(bound)
    src = ctypes.create_string_buffer(data, len(data))
    size = lib.ZSTD_compress(out, bound, src, len(data), 3)
    if lib.ZSTD_isError(size):
        message = lib.ZSTD_getErrorName(size).decode("utf-8", "replace")
        raise PrebuiltError(f"zstd compression failed: {message}")
    return out.raw[:size]


def _zstd_decompress_one_shot(data: bytes) -> bytes:
    lib = _libzstd()
    if lib is None:
        raise PrebuiltError(
            "zstd support is unavailable; install the Python 'zstandard' package or libzstd"
        )
    src = ctypes.create_string_buffer(data, len(data))
    frame_size = lib.ZSTD_getFrameContentSize(src, len(data))
    if frame_size in (0xFFFFFFFFFFFFFFFF, 0xFFFFFFFFFFFFFFFE):
        raise PrebuiltError("zstd frame does not declare an uncompressed size")
    out = ctypes.create_string_buffer(frame_size)
    size = lib.ZSTD_decompress(out, frame_size, src, len(data))
    if lib.ZSTD_isError(size):
        message = lib.ZSTD_getErrorName(size).decode("utf-8", "replace")
        raise PrebuiltError(f"zstd decompression failed: {message}")
    return out.raw[:size]


def compress_zstd(source: pathlib.Path, dest: pathlib.Path) -> None:
    dest.parent.mkdir(parents=True, exist_ok=True)
    try:
        import zstandard  # type: ignore
    except ImportError:
        zstandard = None
    if zstandard is not None:
        with source.open("rb") as src, dest.open("wb") as out:
            compressor = zstandard.ZstdCompressor(level=3)
            with compressor.stream_writer(out) as writer:
                shutil.copyfileobj(src, writer, length=1024 * 1024)
        return
    zstd_cli = shutil.which("zstd")
    if zstd_cli:
        proc = subprocess.run(
            [zstd_cli, "-q", "-f", "-T0", str(source), "-o", str(dest)],
            capture_output=True,
            check=False,
        )
        if proc.returncode == 0:
            return
    dest.write_bytes(_zstd_compress_one_shot(source.read_bytes()))


def decompress_zstd(source: pathlib.Path, dest: pathlib.Path) -> None:
    dest.parent.mkdir(parents=True, exist_ok=True)
    try:
        import zstandard  # type: ignore
    except ImportError:
        zstandard = None
    if zstandard is not None:
        with source.open("rb") as src, dest.open("wb") as out:
            reader = zstandard.ZstdDecompressor().stream_reader(src)
            shutil.copyfileobj(reader, out, length=1024 * 1024)
        return
    zstd_cli = shutil.which("zstd")
    if zstd_cli:
        proc = subprocess.run(
            [zstd_cli, "-q", "-f", "-d", str(source), "-o", str(dest)],
            capture_output=True,
            check=False,
        )
        if proc.returncode == 0:
            return
    dest.write_bytes(_zstd_decompress_one_shot(source.read_bytes()))


def _is_allowed_generated_path(arc_str: str) -> bool:
    if arc_str in GENERATED_RESTORE_EXACT:
        return True
    parts = PurePosixPath(arc_str).parts
    return (
        bool(parts)
        and parts[0] == "src"
        and arc_str.endswith(".generated.h")
        and all(part not in ("", ".", "..") for part in parts)
    )


def _safe_tar_name(name: str) -> PurePosixPath:
    if not name or "\\" in name or any(ord(ch) < 32 or ord(ch) == 127 for ch in name):
        raise PrebuiltError(f"refusing unsafe archive member name: {name!r}")
    path = PurePosixPath(name)
    if path.is_absolute() or any(part in ("", ".", "..") for part in path.parts):
        raise PrebuiltError(f"refusing unsafe archive member path: {name!r}")
    return path


def _is_executable(path: pathlib.Path) -> bool:
    return bool(path.stat().st_mode & 0o111)


def create_tar_zst(
    dest: pathlib.Path,
    entries: list[tuple[pathlib.Path, str]],
    *,
    excluded: set[str] | None = None,
    include_git_prefixes: tuple[str, ...] = (),
) -> None:
    """Create a .tar.zst from (source_path, archive_name) pairs.

    Directories are walked recursively. Symlinks and special files are skipped;
    excluded archive names (and directories) are omitted.
    """
    excluded = {e.strip("/") for e in (excluded or set())}
    files: list[tuple[pathlib.Path, str]] = []
    for source, arcname in entries:
        arc = arcname.strip("/")
        if not arc:
            raise PrebuiltError("archive entry name must not be empty")
        _safe_tar_name(arc)
        if source.is_symlink():
            continue
        if source.is_file():
            if arc not in excluded:
                files.append((source, arc))
        elif source.is_dir():
            for dirpath, dirnames, filenames in os.walk(source, followlinks=False):
                dirpath_obj = pathlib.Path(dirpath)
                rel_dir = dirpath_obj.relative_to(source).as_posix()
                dir_arc = arc if rel_dir == "." else f"{arc}/{rel_dir}"
                include_git_here = any(
                    dir_arc == prefix or dir_arc.startswith(prefix + "/")
                    for prefix in include_git_prefixes
                )
                kept_dirs = []
                for d in sorted(dirnames):
                    if d in SKIP_PARTS or (dirpath_obj / d).is_symlink():
                        continue
                    if d == ".git" and not include_git_here:
                        continue
                    kept_dirs.append(d)
                dirnames[:] = kept_dirs
                for filename in sorted(filenames):
                    full = pathlib.Path(dirpath) / filename
                    if full.is_symlink() or not full.is_file():
                        continue
                    rel = full.relative_to(source).as_posix()
                    arc_path = f"{arc}/{rel}" if rel != "." else arc
                    if arc_path in excluded or any(
                        arc_path.startswith(ex + "/") for ex in excluded
                    ):
                        continue
                    _safe_tar_name(arc_path)
                    files.append((full, arc_path))
        else:
            raise PrebuiltError(f"archive input is missing: {source}")
    files.sort(key=lambda item: item[1])
    dest.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(
        prefix="prebuilt-", suffix=".tar", dir=str(dest.parent), delete=False
    ) as tmp_file:
        tmp_path = pathlib.Path(tmp_file.name)
    try:
        with tarfile.open(tmp_path, "w") as tar:
            for full, arc_path in files:
                info = tar.gettarinfo(str(full), arcname=arc_path)
                info.uid = 0
                info.gid = 0
                info.uname = ""
                info.gname = ""
                info.mtime = int(full.stat().st_mtime)
                info.mode = 0o755 if _is_executable(full) else 0o644
                with full.open("rb") as body:
                    tar.addfile(info, body)
        compress_zstd(tmp_path, dest)
    finally:
        try:
            tmp_path.unlink()
        except FileNotFoundError:
            pass


def list_tar_zst_members(archive: pathlib.Path) -> list[str]:
    with tempfile.NamedTemporaryFile(
        prefix="prebuilt-", suffix=".tar", dir=str(archive.parent), delete=False
    ) as tmp_file:
        tmp_path = pathlib.Path(tmp_file.name)
    try:
        decompress_zstd(archive, tmp_path)
        with tarfile.open(tmp_path, "r:") as tar:
            return [member.name for member in tar.getmembers()]
    finally:
        try:
            tmp_path.unlink()
        except FileNotFoundError:
            pass


def safe_extract_tar(
    archive: pathlib.Path,
    root: pathlib.Path,
    allowed_prefixes: tuple[str, ...] = ALLOWED_RESTORE_PREFIXES,
) -> list[str]:
    """Extract regular files/directories from archive under allowed paths only."""
    root = root.resolve()
    allowed = tuple(prefix.strip("/") for prefix in allowed_prefixes)
    extracted: list[str] = []
    with tempfile.NamedTemporaryFile(
        prefix="prebuilt-", suffix=".tar", dir=str(archive.parent), delete=False
    ) as tmp_file:
        tmp_path = pathlib.Path(tmp_file.name)
    try:
        decompress_zstd(archive, tmp_path)
        with tarfile.open(tmp_path, "r:") as tar:
            for member in tar.getmembers():
                arc = _safe_tar_name(member.name)
                arc_str = arc.as_posix()
                if not (
                    any(
                        arc_str == prefix or arc_str.startswith(prefix + "/")
                        for prefix in allowed
                    )
                    or _is_allowed_generated_path(arc_str)
                ):
                    raise PrebuiltError(
                        f"refusing archive member outside restore paths: {arc_str}"
                    )
                if member.isdir():
                    continue
                if not member.isfile():
                    raise PrebuiltError(
                        f"refusing non-regular archive member: {arc_str}"
                    )
                # Resolve against root and reject any path escaping root or
                # traversing an existing symlink in the destination tree.
                target = root / pathlib.Path(*arc.parts)
                resolved = target.resolve(strict=False)
                if resolved != root and root not in resolved.parents:
                    raise PrebuiltError(f"refusing archive path escape: {arc_str}")
                current = root
                for part in arc.parts[:-1]:
                    current = current / part
                    if current.is_symlink():
                        raise PrebuiltError(
                            f"refusing archive extraction through symlink: {arc_str}"
                        )
                target.parent.mkdir(parents=True, exist_ok=True)
                if target.is_symlink() or target.is_dir():
                    raise PrebuiltError(
                        f"refusing to overwrite directory/symlink: {arc_str}"
                    )
                body = tar.extractfile(member)
                if body is None:
                    raise PrebuiltError(f"could not read archive member: {arc_str}")
                with target.open("wb") as out:
                    shutil.copyfileobj(body, out, length=1024 * 1024)
                os.chmod(target, 0o755 if member.mode & 0o111 else 0o644)
                os.utime(target, None)
                extracted.append(arc_str)
    finally:
        try:
            tmp_path.unlink()
        except FileNotFoundError:
            pass
    return extracted


# ---------------------------------------------------------------------------
# Manifest / latest validation
# ---------------------------------------------------------------------------


def fallback_lines(profiles: list[str] | tuple[str, ...]) -> list[str]:
    lines: list[str] = []
    for profile in profiles:
        if profile == "all":
            keys = ("firmware", "simulator", "web-preview")
        else:
            keys = (profile,)
        for key in keys:
            for command in FALLBACK_COMMANDS.get(key, ()):
                if command not in lines:
                    lines.append(command)
    return lines


def print_fallback(profiles: list[str] | tuple[str, ...], log=print) -> None:
    lines = fallback_lines(profiles)
    if lines:
        log("[prebuilt-cache] fallback full-build commands:")
        for line in lines:
            log(f"  {line}")


def validate_latest(data: object) -> dict:
    if not isinstance(data, dict):
        raise PrebuiltError("latest.json must be a JSON object")
    if data.get("schema") != SCHEMA_VERSION:
        raise PrebuiltError(
            f"unsupported latest.json schema: {data.get('schema')!r} (expected {SCHEMA_VERSION})"
        )
    for field in ("firmware_key", "preview_key", "apps_key"):
        validate_sha256(data.get(field), field)
    validate_build_id(data.get("build_id", ""))
    manifest_key = data.get("manifest_key")
    validate_prebuilt_key(manifest_key)
    expected_prefix = validate_package_prefix(
        data["firmware_key"], data["build_id"]
    )
    if not manifest_key.startswith(expected_prefix):
        raise PrebuiltError(
            "latest.json manifest key is not under the declared firmware-key/build-id package"
        )
    if not isinstance(data.get("manifest_size"), int) or data["manifest_size"] < 0:
        raise PrebuiltError("latest.json manifest_size must be a non-negative integer")
    validate_sha256(data.get("manifest_sha256"), "manifest_sha256")
    source = data.get("source")
    if not isinstance(source, dict):
        raise PrebuiltError("latest.json source metadata must be an object")
    return data


def validate_manifest(
    data: object, *, latest: dict | None = None
) -> dict:
    if not isinstance(data, dict):
        raise PrebuiltError("manifest.json must be a JSON object")
    if data.get("schema") != SCHEMA_VERSION:
        raise PrebuiltError(
            f"unsupported manifest.json schema: {data.get('schema')!r}"
        )
    for field in ("firmware_key", "preview_key", "apps_key"):
        validate_sha256(data.get(field), field)
    validate_build_id(data.get("build_id", ""))
    expected_prefix = validate_package_prefix(
        data["firmware_key"], data["build_id"]
    )
    if not isinstance(data.get("source"), dict):
        raise PrebuiltError("manifest.json source metadata must be an object")
    artifacts = data.get("artifacts")
    if not isinstance(artifacts, dict) or not artifacts:
        raise PrebuiltError("manifest.json artifacts must be a non-empty object")
    normalized: dict[str, dict] = {}
    for name, entry in artifacts.items():
        if not isinstance(name, str) or not name:
            raise PrebuiltError("manifest artifact name must be a non-empty string")
        if not isinstance(entry, dict):
            raise PrebuiltError(f"manifest artifact {name} must be an object")
        key = validate_prebuilt_key(entry.get("key"))
        if not key.startswith(expected_prefix):
            raise PrebuiltError(
                f"manifest artifact {name} key is outside its package prefix"
            )
        size = entry.get("size")
        if not isinstance(size, int) or size < 0:
            raise PrebuiltError(f"manifest artifact {name} has invalid size")
        validate_sha256(entry.get("sha256"), f"{name} sha256")
        normalized[name] = {"key": key, "size": size, "sha256": entry["sha256"]}
    if latest is not None:
        for field in ("firmware_key", "preview_key", "apps_key", "build_id"):
            if data.get(field) != latest.get(field):
                raise PrebuiltError(
                    f"manifest.json {field} does not match latest.json"
                )
    return {**data, "artifacts": normalized}


def read_json_bytes(data: bytes, name: str) -> object:
    try:
        return json.loads(data.decode("utf-8"))
    except (UnicodeDecodeError, json.JSONDecodeError) as exc:
        raise PrebuiltError(f"{name} is not valid JSON: {exc}") from exc


# ---------------------------------------------------------------------------
# Restore implementation
# ---------------------------------------------------------------------------


def _write_json_atomic(path: pathlib.Path, data: dict) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_name(path.name + ".tmp")
    tmp.write_text(json.dumps(data, indent=2, sort_keys=True) + "\n")
    tmp.replace(path)


def _read_marker(path: pathlib.Path) -> dict | None:
    if not path.is_file():
        return None
    try:
        data = json.loads(path.read_text())
    except (OSError, json.JSONDecodeError):
        return None
    return data if isinstance(data, dict) else None


def _firmware_filenames(version: str) -> tuple[str, str]:
    validate_component(version, "version")
    return (
        f"crosspoint-{version}-x4pro.bin",
        f"crosspoint-{version}-x4pro-full.bin",
    )


def _restore_firmware(
    root: pathlib.Path,
    bucket_client,
    bucket: str,
    latest: dict,
    manifest: dict,
    temp_dir: pathlib.Path,
    *,
    force: bool,
    log,
) -> bool:
    artifacts = manifest["artifacts"]
    for name in ("firmware.app", "firmware.full", "firmware.provenance"):
        if name not in artifacts:
            raise PrebuiltError(f"manifest is missing {name}")
    fw_dir = root / "build" / "prebuilt" / "firmware"
    marker_path = fw_dir / ".prebuilt-cache.json"
    marker = _read_marker(marker_path)
    source = manifest.get("source", {})
    version = str(source.get("version", ""))
    app_name, full_name = _firmware_filenames(version)
    provision = artifacts["firmware.provenance"]
    if (
        not force
        and marker
        and marker.get("build_id") == latest["build_id"]
        and marker.get("firmware_key") == latest["firmware_key"]
        and marker.get("artifact_sha256") == provision["sha256"]
        and (fw_dir / app_name).is_file()
        and (fw_dir / full_name).is_file()
    ):
        try:
            verify_file(
                fw_dir / app_name,
                artifacts["firmware.app"]["size"],
                artifacts["firmware.app"]["sha256"],
                "firmware.app",
            )
            verify_file(
                fw_dir / full_name,
                artifacts["firmware.full"]["size"],
                artifacts["firmware.full"]["sha256"],
                "firmware.full",
            )
            log(
                f"[prebuilt-cache] firmware already restored ({latest['build_id']})"
            )
            return False
        except PrebuiltError:
            pass

    entries = {
        "firmware.app": (app_name, artifacts["firmware.app"]),
        "firmware.full": (full_name, artifacts["firmware.full"]),
        "firmware.provenance": ("provenance.json", provision),
    }
    for name, (filename, entry) in entries.items():
        local = temp_dir / filename
        digest, size = _download_to_file(bucket_client, bucket, entry["key"], local)
        verify_checksum(size, digest, entry["size"], entry["sha256"], name)
        fw_dir.mkdir(parents=True, exist_ok=True)
        dest = fw_dir / filename
        tmp_dest = dest.with_name(dest.name + ".tmp")
        shutil.copyfile(local, tmp_dest)
        tmp_dest.replace(dest)
        local.unlink(missing_ok=True)
    _write_json_atomic(
        marker_path,
        {
            "schema": SCHEMA_VERSION,
            "component": "firmware",
            "build_id": latest["build_id"],
            "firmware_key": latest["firmware_key"],
            "preview_key": latest["preview_key"],
            "apps_key": latest["apps_key"],
            "artifact_sha256": provision["sha256"],
            "source": source,
        },
    )
    log(
        f"[prebuilt-cache] restored firmware binaries into {fw_dir.relative_to(root)} "
        f"({latest['build_id']})"
    )
    return True


def _compute_project_checksum(root: pathlib.Path) -> str | None:
    """Ask PlatformIO for the project checksum for this checkout path.

    PlatformIO cleans the environment build directory when
    ``.pio/build/project.checksum`` does not match the current absolute
    checkout/config. Recompute it after relocating a restored tree so the
    restored objects are actually reused instead of deleted before SCons runs.
    """
    script = (
        "from platformio.project.config import ProjectConfig\n"
        "from platformio.project.helpers import compute_project_checksum\n"
        "print(compute_project_checksum(ProjectConfig()))\n"
    )
    candidates: list[str] = []
    pio = shutil.which("pio")
    if pio:
        try:
            first = pathlib.Path(pio).read_text(errors="replace").splitlines()[0]
        except (OSError, IndexError):
            first = ""
        if first.startswith("#!"):
            parts = first[2:].strip().split()
            if parts:
                candidate = parts[0]
                if pathlib.Path(candidate).name == "env" and len(parts) > 1:
                    candidate = shutil.which(parts[1]) or ""
                if candidate and candidate not in candidates:
                    candidates.append(candidate)
    for candidate in (sys.executable, shutil.which("python3")):
        if candidate and candidate not in candidates:
            candidates.append(candidate)
    for candidate in candidates:
        try:
            proc = subprocess.run(
                [candidate, "-c", script],
                cwd=str(root),
                capture_output=True,
                text=True,
                timeout=30,
                check=False,
            )
        except (OSError, subprocess.SubprocessError):
            continue
        value = proc.stdout.strip()
        if proc.returncode == 0 and re.fullmatch(r"[0-9a-f]{40}", value):
            return value
    return None


def _restore_simulator(
    root: pathlib.Path,
    bucket_client,
    bucket: str,
    latest: dict,
    manifest: dict,
    temp_dir: pathlib.Path,
    *,
    force: bool,
    log,
) -> bool:
    entry = manifest["artifacts"].get("simulator.tree")
    if entry is None:
        raise PrebuiltError("manifest is missing simulator.tree")
    build_dir = root / ".pio" / "build" / "simulator_x4_pro"
    marker_path = build_dir / ".prebuilt-cache.json"
    marker = _read_marker(marker_path)
    if (
        not force
        and marker
        and marker.get("build_id") == latest["build_id"]
        and marker.get("firmware_key") == latest["firmware_key"]
        and marker.get("artifact_sha256") == entry["sha256"]
        and (build_dir / "program").is_file()
    ):
        log(
            f"[prebuilt-cache] simulator build tree already restored ({latest['build_id']})"
        )
        return False

    archive = temp_dir / "simulator_x4_pro-build.tar.zst"
    digest, size = _download_to_file(bucket_client, bucket, entry["key"], archive)
    verify_checksum(size, digest, entry["size"], entry["sha256"], "simulator.tree")

    # Remove bundled app objects so SCons compiles only app translation units
    # after restoring the frozen firmware object tree.
    sim_apps = build_dir / "sim_apps"
    if sim_apps.exists():
        shutil.rmtree(sim_apps, ignore_errors=True)
    tally_obj = build_dir / "src" / "activities" / "apps" / "SimulatorTallyApp.o"
    tally_obj.unlink(missing_ok=True)
    tally_dep = tally_obj.with_suffix(".d")
    tally_dep.unlink(missing_ok=True)

    extracted = safe_extract_tar(
        archive,
        root,
        allowed_prefixes=(
            ".pio/build/project.checksum",
            ".pio/build/simulator_x4_pro",
            ".pio/libdeps/simulator_x4_pro",
            ".cache",
        ),
    )
    archive.unlink(missing_ok=True)
    # PlatformIO symlink lib records store the absolute checkout root; rewrite
    # them so restored libdeps resolve against the current checkout.
    libdeps_dir = root / ".pio" / "libdeps" / "simulator_x4_pro"
    if libdeps_dir.is_dir():
        for link_path in libdeps_dir.glob("*.pio-link"):
            try:
                link_data = json.loads(link_path.read_text())
            except (OSError, json.JSONDecodeError):
                continue
            if isinstance(link_data, dict) and link_data.get("cwd") != str(root):
                link_data["cwd"] = str(root)
                link_path.write_text(json.dumps(link_data))
    checksum = _compute_project_checksum(root)
    if checksum:
        checksum_path = root / ".pio" / "build" / "project.checksum"
        checksum_path.parent.mkdir(parents=True, exist_ok=True)
        checksum_path.write_text(checksum)
    _write_json_atomic(
        marker_path,
        {
            "schema": SCHEMA_VERSION,
            "component": "simulator",
            "build_id": latest["build_id"],
            "firmware_key": latest["firmware_key"],
            "preview_key": latest["preview_key"],
            "apps_key": latest["apps_key"],
            "artifact_sha256": entry["sha256"],
            "source": manifest.get("source", {}),
        },
    )
    log(
        f"[prebuilt-cache] restored simulator build tree "
        f"({len(extracted)} files, {latest['build_id']})"
    )
    return True


def _restore_web_preview(
    root: pathlib.Path,
    bucket_client,
    bucket: str,
    latest: dict,
    manifest: dict,
    temp_dir: pathlib.Path,
    *,
    force: bool,
    log,
) -> bool:
    entry = manifest["artifacts"].get("web-preview.objects")
    if entry is None:
        raise PrebuiltError("manifest is missing web-preview.objects")
    build_root = root / "web-preview" / "build" / ".build"
    marker_path = build_root / "cache.json"
    baseline_ok = all(
        (root / "web-preview" / "emulator" / name).is_file()
        for name in ("firmware.js", "firmware.wasm", "firmware.data", "provenance.json")
    )
    marker = _read_marker(marker_path)
    if (
        not force
        and marker
        and marker.get("build_id") == latest["build_id"]
        and marker.get("preview_key") == latest["preview_key"]
        and marker.get("artifact_sha256") == entry["sha256"]
        and marker.get("kind") == "prebuilt-cache"
        and baseline_ok
    ):
        log(
            f"[prebuilt-cache] web-preview objects already restored ({latest['build_id']})"
        )
        return False

    archive = temp_dir / "web-preview-objects.tar.zst"
    digest, size = _download_to_file(bucket_client, bucket, entry["key"], archive)
    verify_checksum(size, digest, entry["size"], entry["sha256"], "web-preview.objects")

    # Never mix objects built from different firmware inputs.
    if marker is None or marker.get("preview_key") != latest["preview_key"]:
        shutil.rmtree(build_root, ignore_errors=True)
    else:
        shutil.rmtree(build_root / "obj", ignore_errors=True)

    extracted = safe_extract_tar(
        archive,
        root,
        allowed_prefixes=("web-preview/build/.build", "web-preview/emulator"),
    )
    archive.unlink(missing_ok=True)
    # Seed the ignored build/apps directory with baseline app binaries so a
    # later `--apps-dir build/apps` only needs the changed app rebuilt.
    baseline_apps = root / "web-preview" / "emulator" / "apps"
    local_apps = root / "build" / "apps"
    if baseline_apps.is_dir():
        local_apps.mkdir(parents=True, exist_ok=True)
        for app_bin in sorted(baseline_apps.glob("*.bin")):
            target = local_apps / app_bin.name
            if not target.exists():
                shutil.copy2(app_bin, target)
    _write_json_atomic(
        marker_path,
        {
            "schema": SCHEMA_VERSION,
            "kind": "prebuilt-cache",
            "component": "web-preview",
            "build_id": latest["build_id"],
            "firmware_key": latest["firmware_key"],
            "preview_key": latest["preview_key"],
            "apps_key": latest["apps_key"],
            "artifact_sha256": entry["sha256"],
            "source": manifest.get("source", {}),
        },
    )
    log(
        f"[prebuilt-cache] restored web-preview objects and baseline "
        f"({len(extracted)} files, {latest['build_id']})"
    )
    return True


def download_cache(
    *,
    profile: str = "all",
    root: pathlib.Path | str | None = None,
    s3_client=None,
    bucket: str = "",
    local_bucket: pathlib.Path | str | None = None,
    environ: dict[str, str] | None = None,
    force: bool = False,
    log=print,
) -> int:
    """Download and restore the trusted prebuilt cache.

    Returns 0 when every requested profile is available and restored, 3 when
    the cache is missing, incompatible, corrupt or unavailable (fallback
    commands are printed).
    """
    if profile not in ("firmware", "simulator", "web-preview", "all"):
        raise PrebuiltError(f"unknown profile: {profile}")
    root_path = pathlib.Path(root or pathlib.Path(__file__).resolve().parents[1]).resolve()
    requested: list[str] = (
        ["firmware", "simulator", "web-preview"]
        if profile == "all"
        else [profile]
    )
    try:
        local_keys = compute_keys(root_path)
    except PrebuiltError as exc:
        log(f"[prebuilt-cache] could not compute local keys: {exc}")
        return 3

    temp_dir = root_path / "build" / "prebuilt" / "tmp"
    temp_dir.mkdir(parents=True, exist_ok=True)
    try:
        if local_bucket is not None:
            bucket_client = LocalBucket(local_bucket)
            bucket_name = "local"
        elif s3_client is not None:
            bucket_client = s3_client
            bucket_name = bucket
        else:
            fw_publish = None
            try:
                sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
                import publish_firmware_s3 as fw_publish

                resolved_bucket, access_key, secret_key = fw_publish.resolve_config()
                env = os.environ if environ is None else environ
                region = env.get("AWS_REGION") or env.get("AWS_DEFAULT_REGION")
                endpoint = env.get("AWS_ENDPOINT_URL") or env.get("S3_ENDPOINT_URL")
                bucket_client = fw_publish.make_s3_client(
                    resolved_bucket, access_key, secret_key, region, endpoint
                )
                bucket_name = resolved_bucket
            except Exception as exc:
                code = (
                    exc.args[0]
                    if fw_publish is not None
                    and isinstance(exc, fw_publish.PublishError)
                    else _safe_error_code(exc)
                )
                log(
                    "[prebuilt-cache] S3 unavailable "
                    f"({code}); skipping prebuilt restore and falling back to a full build."
                )
                print_fallback(requested, log)
                return 3

        try:
            latest_bytes = _read_object_bytes(bucket_client, bucket_name, LATEST_KEY)
        except PrebuiltError as exc:
            log(f"[prebuilt-cache] latest cache pointer unavailable: {exc}")
            log("[prebuilt-cache] no trusted prebuilt cache found; use a full build.")
            print_fallback(requested, log)
            return 3
        latest_raw = read_json_bytes(latest_bytes, "latest.json")
        try:
            latest = validate_latest(latest_raw)
        except PrebuiltError as exc:
            log(f"[prebuilt-cache] invalid latest.json: {exc}")
            print_fallback(requested, log)
            return 3

        if local_keys.firmware_key != latest["firmware_key"]:
            log(
                "[prebuilt-cache] firmware-key mismatch: local firmware inputs differ from "
                f"latest.json ({latest['build_id']}); refusing to restore stale objects."
            )
            print_fallback(requested, log)
            return 3

        manifest_bytes = _read_object_bytes(
            bucket_client, bucket_name, latest["manifest_key"]
        )
        try:
            verify_bytes(
                manifest_bytes,
                latest["manifest_size"],
                latest["manifest_sha256"],
                "manifest.json",
            )
        except ChecksumMismatchError as exc:
            log(f"[prebuilt-cache] {exc}; refusing corrupt package.")
            print_fallback(requested, log)
            return 3
        try:
            manifest = validate_manifest(
                read_json_bytes(manifest_bytes, "manifest.json"), latest=latest
            )
        except PrebuiltError as exc:
            log(f"[prebuilt-cache] invalid manifest.json: {exc}")
            print_fallback(requested, log)
            return 3

        failed = False
        for component in requested:
            try:
                if component == "firmware":
                    _restore_firmware(
                        root_path,
                        bucket_client,
                        bucket_name,
                        latest,
                        manifest,
                        temp_dir,
                        force=force,
                        log=log,
                    )
                elif component == "simulator":
                    _restore_simulator(
                        root_path,
                        bucket_client,
                        bucket_name,
                        latest,
                        manifest,
                        temp_dir,
                        force=force,
                        log=log,
                    )
                elif component == "web-preview":
                    if local_keys.preview_key != latest["preview_key"]:
                        log(
                            "[prebuilt-cache] preview-key mismatch: web-preview build inputs "
                            "differ from latest.json; refusing to restore stale preview objects."
                        )
                        print_fallback(["web-preview"], log)
                        failed = True
                        continue
                    _restore_web_preview(
                        root_path,
                        bucket_client,
                        bucket_name,
                        latest,
                        manifest,
                        temp_dir,
                        force=force,
                        log=log,
                    )
            except ChecksumMismatchError as exc:
                log(f"[prebuilt-cache] {exc}; refusing corrupt {component} package.")
                print_fallback([component], log)
                failed = True
            except PrebuiltError as exc:
                log(f"[prebuilt-cache] {component} restore failed: {exc}")
                print_fallback([component], log)
                failed = True
        return 3 if failed else 0
    finally:
        shutil.rmtree(temp_dir, ignore_errors=True)


# ---------------------------------------------------------------------------
# CLI
# ---------------------------------------------------------------------------


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    subparsers = parser.add_subparsers(dest="command", required=True)
    download = subparsers.add_parser("download", help="download and restore the prebuilt cache")
    download.add_argument(
        "--profile",
        choices=("firmware", "simulator", "web-preview", "all"),
        default="all",
        help="component profile to restore (default: all)",
    )
    download.add_argument(
        "--root",
        default=None,
        help="repository root (default: checkout containing this script)",
    )
    download.add_argument(
        "--local-bucket",
        default=None,
        help="read objects from a local directory instead of S3 (offline testing)",
    )
    download.add_argument(
        "--force",
        action="store_true",
        help="re-download and re-extract even when the local marker already matches",
    )
    download.add_argument("--region", default=None, help="override S3 region")
    download.add_argument("--endpoint-url", default=None, help="custom S3 endpoint URL")
    keys_parser = subparsers.add_parser("keys", help="print local cache keys as JSON")
    keys_parser.add_argument("--root", default=None, help="repository root")
    args = parser.parse_args(argv)

    try:
        if args.command == "keys":
            keys = compute_keys(args.root)
            print(json.dumps(keys.as_dict(), indent=2, sort_keys=True))
            return 0
        if args.local_bucket:
            return download_cache(
                profile=args.profile,
                root=args.root,
                local_bucket=args.local_bucket,
                force=args.force,
            )
        if args.region or args.endpoint_url:
            sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
            import publish_firmware_s3 as fw_publish

            bucket, access_key, secret_key = fw_publish.resolve_config()
            client = fw_publish.make_s3_client(
                bucket, access_key, secret_key, args.region, args.endpoint_url
            )
            return download_cache(
                profile=args.profile,
                root=args.root,
                s3_client=client,
                bucket=bucket,
                force=args.force,
            )
        return download_cache(
            profile=args.profile,
            root=args.root,
            force=args.force,
        )
    except PrebuiltError as exc:
        print(f"[prebuilt-cache] error: {exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
