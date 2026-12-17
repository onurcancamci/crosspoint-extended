#!/usr/bin/env python3
"""Build a CrossPoint SD-card native app into a relocatable Xtensa ELF.

Usage:
    python3 scripts/build_app.py apps/tally [--output path/to/app.bin]
"""

import argparse
import glob
import os
import shutil
import struct
import subprocess
import sys

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
_SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
if _SCRIPT_DIR not in sys.path:
    sys.path.insert(0, _SCRIPT_DIR)
import build_cache  # noqa: E402

INCLUDE_DIR = os.path.join(REPO_ROOT, "include")
RUNTIME_SOURCE = os.path.join(REPO_ROOT, "sdk", "runtime", "cp_app_minlibc.c")
TOOL_NAMES = {
    "gcc": "xtensa-esp32s3-elf-gcc",
    "g++": "xtensa-esp32s3-elf-g++",
    "readelf": "xtensa-esp32s3-elf-readelf",
}
COMMON_FLAGS = [
    "-Os",
    "-ffreestanding",
    "-fno-builtin",
    "-fno-exceptions",
    "-fno-asynchronous-unwind-tables",
    "-fno-unwind-tables",
    "-fno-stack-protector",
    "-fno-common",
    "-fno-jump-tables",
    "-mlongcalls",
    f"-I{INCLUDE_DIR}",
]


def find_tool(kind):
    name = TOOL_NAMES[kind]
    if kind == "gcc" and os.environ.get("CROSSPOINT_XTENSA_GCC"):
        return os.environ["CROSSPOINT_XTENSA_GCC"]
    found = shutil.which(name)
    if found:
        return found
    patterns = [
        os.path.expanduser(f"~/.platformio/packages/toolchain-xtensa-esp-elf/bin/{name}"),
        f"/root/.platformio/packages/toolchain-xtensa-esp-elf/bin/{name}",
        os.path.join(REPO_ROOT, ".pio", "packages", "toolchain-xtensa-esp-elf", "bin", name),
    ]
    for pattern in patterns:
        matches = sorted(glob.glob(pattern))
        if matches:
            return matches[0]
    raise SystemExit(f"error: {name} not found; install PlatformIO's Espressif toolchain or set CROSSPOINT_XTENSA_GCC")


def source_files(app_dir):
    files = []
    for root, dirs, names in os.walk(app_dir):
        dirs[:] = [d for d in dirs if d not in ("build", ".git")]
        for name in sorted(names):
            if name.endswith((".c", ".cc", ".cpp")):
                files.append(os.path.join(root, name))
    return files


def validate_elf(path):
    with open(path, "rb") as f:
        data = f.read()
    if len(data) < 52 or data[:4] != b"\x7fELF" or data[4] != 1 or data[5] != 1:
        raise SystemExit(f"error: {path} is not an ELF32 little-endian file")
    e_type, e_machine = struct.unpack_from("<HH", data, 16)
    if e_type != 1 or e_machine != 94:
        raise SystemExit(f"error: {path} is not an Xtensa ET_REL object (type={e_type} machine={e_machine})")
    e_shoff, e_flags, e_ehsize, e_phentsize, e_phnum, e_shentsize, e_shnum, e_shstrndx = struct.unpack_from(
        "<IIHHHHHH", data, 32
    )
    if e_shentsize != 40 or e_shnum == 0 or e_shstrndx >= e_shnum:
        raise SystemExit(f"error: {path} has an invalid section table")
    sections = []
    for i in range(e_shnum):
        off = e_shoff + i * 40
        sh = struct.unpack_from("<IIIIIIIIII", data, off)
        sections.append(sh)
    shstr = sections[e_shstrndx]
    strdata = data[shstr[4] : shstr[4] + shstr[5]]
    names = []
    for sh in sections:
        name_off = sh[0]
        end = strdata.find(b"\0", name_off)
        names.append(strdata[name_off:end].decode("ascii", "replace"))
    if ".crosspoint_app" not in names:
        raise SystemExit(f"error: {path} has no .crosspoint_app metadata section")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("app_dir", help="directory containing the app source")
    parser.add_argument("--output", help="output .bin path")
    parser.add_argument("--keep-objects", action="store_true", help="keep intermediate object files")
    args = parser.parse_args()

    app_dir = os.path.abspath(args.app_dir)
    if not os.path.isdir(app_dir):
        raise SystemExit(f"error: app directory not found: {app_dir}")
    srcs = source_files(app_dir)
    if not srcs:
        raise SystemExit(f"error: no C/C++ sources in {app_dir}")

    app_name = os.path.basename(app_dir.rstrip(os.sep))
    build_dir = os.path.join(app_dir, "build")
    os.makedirs(build_dir, exist_ok=True)
    output = os.path.abspath(args.output) if args.output else os.path.join(build_dir, f"{app_name}.bin")
    os.makedirs(os.path.dirname(output), exist_ok=True)

    gcc = find_tool("gcc")
    gxx = find_tool("g++")
    cache_enabled, sccache_path, notice = build_cache.configure_process_environment(
        REPO_ROOT
    )
    print(f"{build_cache.NOTICE_PREFIX} {notice}")
    compiler_cache = [sccache_path] if cache_enabled and sccache_path else []
    objects = []

    def compile_one(src, index, extra_flags=()):
        is_cpp = src.endswith((".cc", ".cpp"))
        compiler = gxx if is_cpp else gcc
        obj = os.path.join(build_dir, f"obj_{index}_{os.path.basename(src)}.o")
        cmd = [*compiler_cache, compiler, *(extra_flags or COMMON_FLAGS)]
        if is_cpp:
            cmd += ["-fno-rtti", "-std=gnu++20"]
        else:
            cmd.append("-std=gnu11")
        cmd += ["-c", src, "-o", obj]
        subprocess.run(cmd, check=True)
        objects.append(obj)

    all_sources = srcs + [RUNTIME_SOURCE]
    for index, src in enumerate(all_sources):
        flags = COMMON_FLAGS
        if os.path.abspath(src) == os.path.abspath(RUNTIME_SOURCE):
            flags = COMMON_FLAGS + ["-fno-tree-loop-distribute-patterns"]
        compile_one(src, index, flags)

    cmd = [gcc, "-nostdlib", "-r", "-Wl,--no-relax", "-o", output, *objects]
    subprocess.run(cmd, check=True)

    if not args.keep_objects:
        for obj in objects:
            try:
                os.remove(obj)
            except OSError:
                pass

    validate_elf(output)
    print(f"Built {output} ({os.path.getsize(output)} bytes)")


if __name__ == "__main__":
    main()
