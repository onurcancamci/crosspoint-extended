#!/usr/bin/env python3
"""Build the X4 Pro firmware simulator as a browser WebAssembly preview.

Prerequisites:
  1. Emscripten 6.0.6 activated in the current environment (emcc/em++ on PATH).
  2. A fresh PlatformIO compilation database:
       pio run -e simulator_x4_pro -t compiledb

Usage:
    python3 web-preview/build/build.py [--jobs N] [--clean] [--build-id ID] [--title TITLE]

The preview title shown by the switcher and firmware manager defaults to the
current git branch name, or the HEAD commit subject on main/detached checkouts
(falling back to the firmware version), and can be overridden with --title or
WEB_PREVIEW_TITLE (for example "aglio/card-name fixed-header-issue").
"""

from __future__ import annotations

import argparse
import concurrent.futures
import hashlib
import json
import os
import pathlib
import shutil
import struct
import subprocess
import sys
import time
from datetime import datetime, timezone

ROOT = pathlib.Path(__file__).resolve().parents[2]
SCRIPTS_DIR = ROOT / "scripts"
if str(SCRIPTS_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPTS_DIR))
import prebuilt_cache  # noqa: E402

WEB_PREVIEW = ROOT / "web-preview"
BUILD_DIR = WEB_PREVIEW / "build"
EMULATOR_DIR = WEB_PREVIEW / "emulator"
CACHE_DIR = BUILD_DIR / ".build"
APP_BUILD_DIR = ROOT / "build" / "apps"
PREVIEW_VERSION_DEFINE = "dev-simulator"
APP_SOURCE_PREFIXES = ("apps/", "sdk/runtime/", "sdk/framework/toybox/")
COMPILE_DB = ROOT / "compile_commands.json"
APP_META_MAGIC = 0x50415043  # "CPAP"
APP_META_SIZE = 92

EXCLUDED_SOURCES = {
    ".pio/libdeps/simulator_x4_pro/simulator/src/simulator_main.cpp",
    ".pio/libdeps/simulator_x4_pro/simulator/src/NetworkClient.cpp",
    ".pio/libdeps/simulator_x4_pro/simulator/src/SimHttpRoutes.cpp",
}

ADDED_SOURCES = [
    BUILD_DIR / "emulator_entry.cpp",
    BUILD_DIR / "stubs" / "SDL.cpp",
    BUILD_DIR / "stubs" / "network_stubs.cpp",
    BUILD_DIR / "stubs" / "compat.cpp",
]

EXPORTED_FUNCTIONS = [
    "_main",
    "_firmware_start",
    "_firmware_frame_ptr",
    "_firmware_frame_width",
    "_firmware_frame_height",
    "_firmware_frame_rotation",
    "_firmware_consume_dirty",
    "_firmware_touch",
    "_firmware_key",
]


def run(command: list[str], *, cwd: pathlib.Path = ROOT, check: bool = True) -> subprocess.CompletedProcess:
    return subprocess.run(command, cwd=str(cwd), text=True, capture_output=True, check=check)


def git_value(*args: str) -> str:
    try:
        result = run(["git", *args], check=False)
    except OSError:
        return ""
    return result.stdout.strip() if result.returncode == 0 else ""


def git_dirty() -> bool:
    result = run(["git", "status", "--porcelain", "--untracked-files=no"], check=False)
    return result.returncode == 0 and bool(result.stdout.strip())


GENERIC_BRANCHES = {"", "HEAD", "main", "master"}


def commit_subject() -> str:
    return git_value("log", "-1", "--format=%s").strip()


def read_app_metadata(path: pathlib.Path) -> dict:
    """Read the .crosspoint_app metadata from a built Xtensa app ELF."""
    data = path.read_bytes()
    if len(data) < 52 or data[:4] != b"\x7fELF" or data[4] != 1 or data[5] != 1:
        raise ValueError(f"{path}: not an ELF32 little-endian file")
    e_type, e_machine = struct.unpack_from("<HH", data, 16)
    if e_type != 1 or e_machine != 94:
        raise ValueError(f"{path}: not an Xtensa ET_REL app")
    e_shoff, _flags, _ehsize, _phentsize, _phnum, e_shentsize, e_shnum, e_shstrndx = struct.unpack_from(
        "<IIHHHHHH", data, 32
    )
    if e_shentsize != 40 or e_shnum == 0 or e_shstrndx >= e_shnum:
        raise ValueError(f"{path}: invalid ELF section table")
    if e_shoff + e_shnum * 40 > len(data):
        raise ValueError(f"{path}: truncated ELF section table")
    sections = [struct.unpack_from("<IIIIIIIIII", data, e_shoff + i * 40) for i in range(e_shnum)]
    shstr = sections[e_shstrndx]
    if shstr[4] + shstr[5] > len(data):
        raise ValueError(f"{path}: truncated ELF section names")
    names_raw = data[shstr[4] : shstr[4] + shstr[5]]
    names = []
    for sh in sections:
        name_off = sh[0]
        end = names_raw.find(b"\0", name_off)
        if end < 0:
            raise ValueError(f"{path}: invalid ELF section name")
        names.append(names_raw[name_off:end].decode("ascii", "replace"))
    if ".crosspoint_app" not in names:
        raise ValueError(f"{path}: missing .crosspoint_app metadata section")
    section = sections[names.index(".crosspoint_app")]
    sh_type, sh_offset, sh_size = section[1], section[4], section[5]
    if sh_type != 1 or sh_size < APP_META_SIZE or sh_offset + sh_size > len(data):
        raise ValueError(f"{path}: invalid .crosspoint_app metadata section")
    magic, struct_size, app_version, required_abi, id_bytes, name_bytes = struct.unpack_from(
        "<IHHI32s48s", data, sh_offset
    )
    if magic != APP_META_MAGIC or struct_size != APP_META_SIZE:
        raise ValueError(f"{path}: unsupported app metadata")
    if id_bytes[-1] != 0 or name_bytes[-1] != 0:
        raise ValueError(f"{path}: unterminated app metadata string")
    app_id = id_bytes.split(b"\0", 1)[0].decode("ascii", "strict")
    app_name = name_bytes.split(b"\0", 1)[0].decode("utf-8", "strict")
    if not app_id or not app_name:
        raise ValueError(f"{path}: empty app id or name")
    return {
        "id": app_id,
        "name": app_name,
        "version": app_version,
        "required_abi": required_abi,
    }


def stage_apps(apps_dir: pathlib.Path, out_dir: pathlib.Path) -> list[dict]:
    """Copy built app binaries into the emulator tree and write apps.json."""
    if not apps_dir.is_dir():
        raise SystemExit(f"SD-card app directory not found: {apps_dir}")
    app_paths = sorted(path for path in apps_dir.glob("*.bin") if path.is_file())
    if not app_paths:
        raise SystemExit(f"no SD-card app binaries found in {apps_dir}")

    if out_dir.exists():
        shutil.rmtree(out_dir)
    out_dir.mkdir(parents=True)

    entries: list[dict] = []
    seen_ids: set[str] = set()
    for app_path in app_paths:
        try:
            metadata = read_app_metadata(app_path)
        except (OSError, ValueError, struct.error) as exc:
            raise SystemExit(f"invalid SD-card app {app_path}: {exc}") from exc
        if "/" in metadata["id"] or "\\" in metadata["id"] or metadata["id"] in (".", ".."):
            raise SystemExit(f"invalid app id {metadata['id']!r} in {app_path}")
        if metadata["id"] in seen_ids:
            raise SystemExit(f"duplicate app id {metadata['id']!r} in {apps_dir}")
        seen_ids.add(metadata["id"])
        shutil.copy2(app_path, out_dir / app_path.name)
        entries.append(
            {
                **metadata,
                "file": app_path.name,
                "size": app_path.stat().st_size,
            }
        )

    entries.sort(key=lambda entry: (entry["name"].casefold(), entry["id"]))
    manifest = {"schema": 1, "apps": entries}
    (out_dir / "apps.json").write_text(json.dumps(manifest, indent=2) + "\n")
    return entries


def build_bundled_apps(output_dir: pathlib.Path) -> None:
    script = ROOT / "scripts" / "build_apps.py"
    print(f"Building SD-card apps into {output_dir.relative_to(ROOT)} ...")
    result = subprocess.run(
        [sys.executable, str(script), "--output-dir", str(output_dir)],
        cwd=str(ROOT),
        text=True,
        capture_output=True,
    )
    if result.returncode != 0:
        raise SystemExit(
            "building SD-card apps failed. Install the Xtensa toolchain with "
            "`pio pkg install -e x4pro` or pass --apps-dir with prebuilt binaries.\n"
            f"{result.stdout}\n{result.stderr}"
        )


def preview_title(
    cli_title: str | None,
    firmware_version: str,
    *,
    branch: str | None = None,
    subject: str | None = None,
) -> str:
    override = (cli_title or "").strip() or os.environ.get("WEB_PREVIEW_TITLE", "").strip()
    if override:
        return override
    if branch is None:
        branch = git_value("rev-parse", "--abbrev-ref", "HEAD").strip()
    branch = (branch or "").strip()
    if branch not in GENERIC_BRANCHES:
        return branch
    if subject is None:
        subject = commit_subject()
    subject = (subject or "").strip()
    if subject:
        return subject
    return firmware_version


def emscripten_version(emcc: str) -> str:
    result = run([emcc, "--version"], check=False)
    first = result.stdout.splitlines()[0] if result.stdout else ""
    # "emcc (Emscripten gcc/clang-like replacement + linker emulating GNU ld) 6.0.6 (...)"
    for token in first.split():
        if token and token[0].isdigit():
            return token
    return first or "unknown"


def find_tool(name: str) -> str:
    found = shutil.which(name)
    if found:
        return found
    for candidate in (
        pathlib.Path.home() / "emsdk" / "upstream" / "emscripten" / name,
        pathlib.Path("/root/emsdk/upstream/emscripten") / name,
    ):
        if candidate.is_file() and os.access(candidate, os.X_OK):
            return str(candidate)
    raise SystemExit(
        f"{name} not found. Install/activate Emscripten 6.0.6 first:\n"
        "  git clone --depth 1 https://github.com/emscripten-core/emsdk.git ~/emsdk\n"
        "  ~/emsdk/emsdk install 6.0.6 && ~/emsdk/emsdk activate 6.0.6\n"
        "  source ~/emsdk/activate"
    )


def is_app_source(source: pathlib.Path) -> bool:
    try:
        rel = source.relative_to(ROOT).as_posix()
    except ValueError:
        return False
    if rel == "src/activities/apps/SimulatorTallyApp.c":
        return True
    return rel.startswith(APP_SOURCE_PREFIXES)


def prepare_cache(
    cache_dir: pathlib.Path, preview_key: str, apps_key: str, clean: bool
) -> dict:
    """Validate the object-cache marker against the current preview-key.

    A missing or incompatible marker clears cached objects instead of mixing
    objects built from stale firmware headers. App-source changes do not change
    preview-key; they are handled per object through apps_key.
    """
    marker_path = cache_dir / "cache.json"
    marker: dict | None = None
    if marker_path.is_file():
        try:
            raw = json.loads(marker_path.read_text())
            if isinstance(raw, dict):
                marker = raw
        except (OSError, json.JSONDecodeError):
            marker = None
    valid = (
        marker is not None
        and marker.get("schema") == 1
        and marker.get("preview_key") == preview_key
    )
    obj_dir = cache_dir / "obj"
    had_objects = obj_dir.exists() and any(obj_dir.iterdir())
    if clean or not valid:
        if cache_dir.exists():
            shutil.rmtree(cache_dir)
        cache_dir.mkdir(parents=True, exist_ok=True)
        if not clean and had_objects:
            reason = "preview-key mismatch" if marker is not None else "cache marker missing"
            print(
                f"[prebuilt-cache] {reason}; cleared web-preview objects before rebuilding",
                flush=True,
            )
        marker = {
            "schema": 1,
            "kind": "build-cache",
            "preview_key": preview_key,
            "apps_key": apps_key,
        }
    else:
        assert marker is not None
        marker["apps_key"] = apps_key
        if marker.get("kind") == "prebuilt-cache" and marker.get("build_id"):
            print(
                "[prebuilt-cache] using restored prebuilt web-preview objects "
                f"({marker['build_id']})",
                flush=True,
            )
    marker_path.write_text(json.dumps(marker, indent=2, sort_keys=True) + "\n")
    return marker


def strip_compile_command(entry: dict, version: str, stubs_dir: pathlib.Path) -> tuple[str, list[str], pathlib.Path]:
    # Keep the cached version define stable across commits; provenance.json
    # records the real commit/version/title.
    import shlex

    tokens = shlex.split(entry["command"])
    source = pathlib.Path(entry["file"])
    if not source.is_absolute():
        source = pathlib.Path(entry["directory"]) / source
    source = source.resolve()

    # The PlatformIO compile database may start with the shared cache wrapper.
    compiler_index = 0
    while compiler_index < len(tokens):
        token_name = pathlib.Path(tokens[compiler_index]).name
        if token_name in ("sccache", "ccache", "sccache_compiler.py"):
            compiler_index += 1
            continue
        if (
            token_name.startswith("python")
            and compiler_index + 1 < len(tokens)
            and pathlib.Path(tokens[compiler_index + 1]).name == "sccache_compiler.py"
        ):
            compiler_index += 2
            continue
        break
    compiler = tokens[compiler_index] if compiler_index < len(tokens) else ""

    root_text = str(ROOT)

    def normalize_path_token(token: str) -> str:
        if root_text in token:
            return token.replace(root_text + "/", "").replace(root_text, ".")
        return token

    try:
        stubs_rel = stubs_dir.relative_to(ROOT).as_posix()
    except ValueError:
        stubs_rel = str(stubs_dir)

    flags: list[str] = []
    index = compiler_index + 1
    while index < len(tokens):
        token = tokens[index]
        if token == "-o":
            index += 2
            continue
        if token == "-c":
            index += 1
            continue
        if token == str(entry["file"]) or token == str(source):
            index += 1
            continue
        if token == "-I/usr/include/SDL2":
            index += 1
            continue
        if token.startswith("-DCROSSPOINT_VERSION="):
            index += 1
            continue
        flags.append(normalize_path_token(token))
        index += 1

    # Put our SDL stub include directory ahead of every other include path.
    flags = [
        f"-I{stubs_rel}",
        "-include",
        f"{stubs_rel}/compat.h",
        "-O2",
        "-pthread",
        "-Wno-error",
        f'-DCROSSPOINT_VERSION="{PREVIEW_VERSION_DEFINE}"',
        *flags,
    ]
    return compiler, flags, source


def stubs_digest(stubs_dir: pathlib.Path) -> str:
    digest = hashlib.sha256()
    for path in sorted(stubs_dir.rglob("*")):
        if path.is_file():
            digest.update(path.relative_to(stubs_dir).as_posix().encode())
            digest.update(path.read_bytes())
    return digest.hexdigest()


def object_fingerprint(
    source: pathlib.Path,
    flags: list[str],
    compiler: str,
    stub_salt: str,
    preview_key: str,
    apps_key: str,
    kind: str,
) -> str:
    digest = hashlib.sha256()
    digest.update(source.read_bytes())
    compiler_name = pathlib.Path(compiler).name
    parts = [compiler_name, stub_salt, preview_key, *flags]
    if kind == "app":
        parts.append(apps_key)
    digest.update(("\0".join(parts)).encode())
    return digest.hexdigest()


def object_paths(
    source: pathlib.Path,
    flags: list[str],
    compiler: str,
    stub_salt: str,
    preview_key: str,
    apps_key: str,
    kind: str,
) -> tuple[pathlib.Path, pathlib.Path, str]:
    fingerprint = object_fingerprint(
        source, flags, compiler, stub_salt, preview_key, apps_key, kind
    )
    key = fingerprint[:16]
    obj = CACHE_DIR / "obj" / f"{source.stem}-{key}.o"
    meta = CACHE_DIR / "obj" / f"{source.stem}-{key}.meta"
    return obj, meta, fingerprint


def expected_meta(
    source: pathlib.Path,
    fingerprint: str,
    preview_key: str,
    apps_key: str,
    kind: str,
) -> dict:
    try:
        source_name = source.relative_to(ROOT).as_posix()
    except ValueError:
        source_name = str(source)
    meta = {
        "schema": 1,
        "kind": kind,
        "source": source_name,
        "fingerprint": fingerprint,
        "preview_key": preview_key,
    }
    if kind == "app":
        meta["apps_key"] = apps_key
    return meta


def compile_one(
    compiler: str,
    source: pathlib.Path,
    flags: list[str],
    output: pathlib.Path,
    compiler_launcher: str | None = None,
) -> None:
    output.parent.mkdir(parents=True, exist_ok=True)
    command = [
        *([compiler_launcher] if compiler_launcher else []),
        compiler,
        *flags,
        "-c",
        str(source),
        "-o",
        str(output),
    ]
    result = subprocess.run(command, cwd=str(ROOT), text=True, capture_output=True)
    if result.returncode != 0:
        raise RuntimeError(
            f"compile failed: {source.relative_to(ROOT) if source.is_relative_to(ROOT) else source}\n"
            f"command: {' '.join(command)}\n{result.stdout}\n{result.stderr}"
        )


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--jobs", type=int, default=min(8, os.cpu_count() or 1))
    parser.add_argument("--clean", action="store_true", help="discard cached objects")
    parser.add_argument("--build-id", default=os.environ.get("WEB_PREVIEW_BUILD_ID", ""))
    parser.add_argument(
        "--apps-dir",
        default=None,
        help="prebuilt SD-card app directory (default: build apps from apps/ into build/apps)",
    )
    parser.add_argument(
        "--title",
        default=None,
        help="display title (default: git branch, or commit subject on main/detached; "
        "WEB_PREVIEW_TITLE env override)",
    )
    args = parser.parse_args()

    if not COMPILE_DB.is_file():
        raise SystemExit(
            "compile_commands.json is missing. Run:\n"
            "  pio run -e simulator_x4_pro -t compiledb"
        )

    sys.path.insert(0, str(ROOT / "scripts"))
    import build_cache

    cache_enabled, compiler_launcher, notice = build_cache.configure_process_environment(
        str(ROOT)
    )
    print(f"{build_cache.NOTICE_PREFIX} {notice}", flush=True)
    compiler_cache = compiler_launcher if cache_enabled else None

    emcc = find_tool("emcc")
    emxx = find_tool("em++")
    version_info = emscripten_version(emcc)

    sha = git_value("rev-parse", "HEAD") or "unknown"
    short = git_value("rev-parse", "--short=7", "HEAD") or "unknown"
    dirty = git_dirty()
    built_at = datetime.now(timezone.utc).replace(microsecond=0).isoformat().replace("+00:00", "Z")
    build_id = args.build_id or f"{time.strftime('%Y%m%dT%H%M%SZ', time.gmtime())}-{short}" + ("-dirty" if dirty else "")
    firmware_version = f"web-{short}" + ("-dirty" if dirty else "")
    branch = git_value("rev-parse", "--abbrev-ref", "HEAD").strip()
    subject = commit_subject()
    title = preview_title(args.title, firmware_version, branch=branch, subject=subject)

    keys = prebuilt_cache.compute_keys(ROOT)
    preview_key = keys.preview_key
    apps_key = keys.apps_key
    prepare_cache(CACHE_DIR, preview_key, apps_key, args.clean)

    stubs_dir = BUILD_DIR / "stubs"
    stub_salt = stubs_digest(stubs_dir)
    entries = json.loads(COMPILE_DB.read_text())
    jobs: list[tuple[str, pathlib.Path, list[str], pathlib.Path, pathlib.Path, str, str, dict]] = []
    base_cpp_flags: list[str] | None = None
    seen: set[pathlib.Path] = set()

    for entry in entries:
        source = pathlib.Path(entry["file"])
        if source.suffix.lower() not in (".c", ".cpp", ".cc", ".cxx"):
            continue
        if not source.is_absolute():
            source = pathlib.Path(entry["directory"]) / source
        source = source.resolve()
        try:
            rel = source.relative_to(ROOT).as_posix()
        except ValueError:
            continue
        if rel in EXCLUDED_SOURCES or rel.endswith("/simulator_main.cpp"):
            continue
        if source in seen:
            continue
        seen.add(source)
        native_compiler, flags, resolved_source = strip_compile_command(entry, firmware_version, stubs_dir)
        compiler = emcc if resolved_source.suffix.lower() == ".c" else emxx
        if resolved_source == ROOT / "src/main.cpp":
            base_cpp_flags = flags
        kind = "app" if is_app_source(resolved_source) else "firmware"
        obj, meta, fingerprint = object_paths(
            resolved_source, flags, compiler, stub_salt, preview_key, apps_key, kind
        )
        jobs.append(
            (
                compiler,
                resolved_source,
                flags,
                obj,
                meta,
                kind,
                fingerprint,
                expected_meta(resolved_source, fingerprint, preview_key, apps_key, kind),
            )
        )

    if base_cpp_flags is None:
        raise SystemExit("src/main.cpp not found in compile_commands.json; regenerate with compiledb")

    for added in ADDED_SOURCES:
        resolved = added.resolve()
        build_rel = BUILD_DIR.relative_to(ROOT).as_posix()
        flags = [*base_cpp_flags, f"-I{build_rel}", "-Isrc"]
        obj, meta, fingerprint = object_paths(
            resolved, flags, emxx, stub_salt, preview_key, apps_key, "firmware"
        )
        jobs.append(
            (
                emxx,
                resolved,
                flags,
                obj,
                meta,
                "firmware",
                fingerprint,
                expected_meta(resolved, fingerprint, preview_key, apps_key, "firmware"),
            )
        )

    # Deduplicate object paths (same source included with a different flag set
    # should produce different hashes, so this is only a safety check).
    object_files = {job[3] for job in jobs}
    if len(object_files) != len(jobs):
        raise SystemExit("object path collision while preparing build")

    started = time.time()
    pending = []
    for job in jobs:
        compiler, source, flags, obj, meta, kind, fingerprint, meta_data = job
        cached = False
        if obj.is_file() and obj.stat().st_size > 0 and meta.is_file():
            try:
                existing = json.loads(meta.read_text())
                cached = existing == meta_data
            except (OSError, json.JSONDecodeError):
                cached = False
        if cached:
            continue
        pending.append(job)

    app_pending = sum(1 for job in pending if job[5] == "app")
    fw_pending = len(pending) - app_pending
    print(
        f"Building web preview {build_id}: {len(pending)}/{len(jobs)} objects "
        f"({len(jobs) - len(pending)} cached; compiling {app_pending} app, "
        f"{fw_pending} firmware), Emscripten {version_info}"
    )
    for job in pending:
        source = job[1]
        try:
            rel_source = source.relative_to(ROOT).as_posix()
        except ValueError:
            rel_source = str(source)
        print(f"  compiling [{job[5]}] {rel_source}")

    completed = 0
    failures: list[str] = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, args.jobs)) as pool:
        future_map = {}
        for compiler, source, flags, obj, meta, kind, fingerprint, meta_data in pending:
            future = pool.submit(
                compile_one, compiler, source, flags, obj, compiler_cache
            )
            future_map[future] = (source, obj, meta, meta_data)
        for future in concurrent.futures.as_completed(future_map):
            source, obj, meta, meta_data = future_map[future]
            try:
                future.result()
                meta.write_text(json.dumps(meta_data, indent=2, sort_keys=True) + "\n")
            except Exception as exc:  # noqa: BLE001
                failures.append(str(exc))
            completed += 1
            if completed % 25 == 0 or completed == len(pending):
                print(f"  compiled {completed}/{len(pending)} objects")

    if failures:
        raise SystemExit("\n\n".join(failures[:5]))

    apps_dir = pathlib.Path(args.apps_dir).resolve() if args.apps_dir else APP_BUILD_DIR
    if args.apps_dir is None:
        build_bundled_apps(APP_BUILD_DIR)
    apps = stage_apps(apps_dir, EMULATOR_DIR / "apps")
    print(f"Staged {len(apps)} SD-card app(s): " + ", ".join(f"{app['id']} ({app['file']})" for app in apps))

    EMULATOR_DIR.mkdir(parents=True, exist_ok=True)
    out_js = EMULATOR_DIR / "firmware.js"
    for stale in ("firmware.js", "firmware.wasm", "firmware.data"):
        try:
            (EMULATOR_DIR / stale).unlink()
        except FileNotFoundError:
            pass

    objects = [str(job[3]) for job in jobs]
    link_command = [
        emxx,
        "-O2",
        "-pthread",
        *objects,
        "-o",
        str(out_js),
        "-sMODULARIZE=1",
        "-sEXPORT_NAME=createFirmware",
        "-sEXPORTED_FUNCTIONS=" + ",".join(EXPORTED_FUNCTIONS),
        "-sEXPORTED_RUNTIME_METHODS=FS,cwrap,HEAPU32",
        "-lidbfs.js",
        "-sALLOW_MEMORY_GROWTH=1",
        "-sINITIAL_MEMORY=134217728",
        "-sMAXIMUM_MEMORY=2147483648",
        "-sSTACK_SIZE=1048576",
        "-sDEFAULT_PTHREAD_STACK_SIZE=524288",
        "-sPTHREAD_POOL_SIZE=2",
        "-sENVIRONMENT=web,worker",
        "-sFORCE_FILESYSTEM=1",
        "--preload-file",
        f"{BUILD_DIR / 'sdcard'}@/fs_seed",
    ]
    print(f"Linking {out_js.relative_to(ROOT)} ...")
    link_result = subprocess.run(link_command, cwd=str(ROOT), text=True, capture_output=True)
    if link_result.returncode != 0:
        raise SystemExit(f"link failed:\n{' '.join(link_command)}\n{link_result.stdout}\n{link_result.stderr}")

    provenance = {
        "schema": 1,
        "build_id": build_id,
        "title": title,
        "branch": branch,
        "commit_subject": subject,
        "git_sha": sha,
        "short_sha": short,
        "dirty": dirty,
        "built_at": built_at,
        "version": firmware_version,
        "target": "simulator_x4_pro",
        "emscripten": version_info,
        "preview_key": preview_key,
        "apps_key": apps_key,
        "apps": apps,
    }
    provenance_path = EMULATOR_DIR / "provenance.json"
    provenance_path.write_text(json.dumps(provenance, indent=2) + "\n")

    elapsed = time.time() - started
    sizes = ", ".join(f"{p.name}={p.stat().st_size}" for p in sorted(EMULATOR_DIR.glob("firmware.*")))
    print(
        f"Built {out_js.relative_to(ROOT)} in {elapsed:.1f}s ({sizes})\n"
        f"Provenance: {provenance_path.relative_to(ROOT)} (title {title!r}, build id {build_id})"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
