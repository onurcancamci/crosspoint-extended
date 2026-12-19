#!/usr/bin/env python3
"""Build a CrossPoint SD-card native app into a relocatable Xtensa ELF.

Usage:
    python3 scripts/build_app.py apps/tally [--output path/to/app.bin]
    python3 scripts/build_app.py examples/apps/smoke --sdk-source sdk/framework

The default SDK includes the public app ABI (include/), the freestanding C/C++
runtime (sdk/runtime/), the small SDK framework fixture (sdk/framework/) and
the FreeInkUI headers/source from the pinned freeink-sdk submodule. Optional
framework components and font cuts listed in sdk/framework/sdk_sources.json are
compiled only when the app actually references one of their symbols.
"""

import argparse
import glob
import json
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
RUNTIME_DIR = os.path.join(REPO_ROOT, "sdk", "runtime")
RUNTIME_INCLUDE_DIR = os.path.join(RUNTIME_DIR, "include")
FRAMEWORK_INCLUDE_DIR = os.path.join(REPO_ROOT, "sdk", "framework", "include")
FRAMEWORK_TOYBOX_DIR = os.path.join(REPO_ROOT, "sdk", "framework", "toybox")
FREEINKUI_DIR = os.path.join(REPO_ROOT, "freeink-sdk", "libs", "ui", "FreeInkUI")
FREEINKUI_INCLUDE_DIR = os.path.join(FREEINKUI_DIR, "include")
FREEINK_ICONS_INCLUDE_DIR = os.path.join(REPO_ROOT, "freeink-sdk", "libs", "assets", "Icons", "include")
DEFAULT_MANIFEST = os.path.join(REPO_ROOT, "sdk", "framework", "sdk_sources.json")
EXPORTS_MANIFEST = os.path.join(REPO_ROOT, "scripts", "app_exports.txt")
TOOL_NAMES = {
    "gcc": "xtensa-esp32s3-elf-gcc",
    "g++": "xtensa-esp32s3-elf-g++",
    "readelf": "xtensa-esp32s3-elf-readelf",
    "objcopy": "xtensa-esp32s3-elf-objcopy",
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
]
SHT_SYMTAB = 2
SHT_STRTAB = 3
SHN_UNDEF = 0
STB_LOCAL = 0


def find_tool(kind):
    name = TOOL_NAMES[kind]
    if kind == "gcc" and os.environ.get("CROSSPOINT_XTENSA_GCC"):
        return os.environ["CROSSPOINT_XTENSA_GCC"]
    if kind == "g++" and os.environ.get("CROSSPOINT_XTENSA_GXX"):
        return os.environ["CROSSPOINT_XTENSA_GXX"]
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
    return sorted(files)


def runtime_sources():
    return sorted(
        path
        for path in glob.glob(os.path.join(RUNTIME_DIR, "cp_app_*"))
        if path.endswith((".c", ".cc", ".cpp"))
    )


def load_export_symbols():
    symbols = set()
    with open(EXPORTS_MANIFEST, "r", encoding="utf-8") as f:
        for line in f:
            name = line.split("#", 1)[0].strip()
            if name:
                symbols.add(name)
    return symbols


def read_elf_header_and_sections(data):
    if len(data) < 52 or data[:4] != b"\x7fELF" or data[4] != 1 or data[5] != 1:
        return None
    e_type, e_machine = struct.unpack_from("<HH", data, 16)
    e_shoff, e_flags, e_ehsize, e_phentsize, e_phnum, e_shentsize, e_shnum, e_shstrndx = struct.unpack_from(
        "<IIHHHHHH", data, 32
    )
    if e_shentsize != 40 or e_shnum == 0 or e_shstrndx >= e_shnum:
        return None
    sections = []
    for i in range(e_shnum):
        off = e_shoff + i * 40
        sections.append(struct.unpack_from("<IIIIIIIIII", data, off))
    shstr = sections[e_shstrndx]
    if shstr[4] + shstr[5] > len(data):
        return None
    strdata = data[shstr[4] : shstr[4] + shstr[5]]
    names = []
    for sh in sections:
        name_off = sh[0]
        end = strdata.find(b"\0", name_off)
        if end < 0:
            return None
        names.append(strdata[name_off:end].decode("ascii", "replace"))
    return e_type, e_machine, sections, names


def read_elf_symbols(path):
    with open(path, "rb") as f:
        data = f.read()
    parsed = read_elf_header_and_sections(data)
    if parsed is None:
        raise SystemExit(f"error: {path} is not a valid ELF32 little-endian file")
    _, _, sections, names = parsed
    symbols = []
    for index, sh in enumerate(sections):
        sh_type, sh_offset, sh_size, sh_link, sh_entsize = sh[1], sh[4], sh[5], sh[6], sh[9]
        if sh_type != SHT_SYMTAB or sh_entsize == 0:
            continue
        if sh_link >= len(sections):
            continue
        strtab = sections[sh_link]
        if strtab[4] + strtab[5] > len(data):
            continue
        strings = data[strtab[4] : strtab[4] + strtab[5]]
        count = sh_size // sh_entsize
        for i in range(count):
            off = sh_offset + i * sh_entsize
            if off + 16 > len(data):
                break
            st_name, st_value, st_size, st_info, st_other, st_shndx = struct.unpack_from("<IIIBBH", data, off)
            if st_name >= len(strings):
                continue
            end = strings.find(b"\0", st_name)
            if end < 0:
                continue
            name = strings[st_name:end].decode("ascii", "replace")
            bind = st_info >> 4
            symbols.append((name, bind, st_shndx))
    return symbols


def validate_elf(path):
    with open(path, "rb") as f:
        data = f.read()
    parsed = read_elf_header_and_sections(data)
    if parsed is None:
        raise SystemExit(f"error: {path} is not a valid ELF32 little-endian file")
    e_type, e_machine, sections, names = parsed
    if e_type != 1 or e_machine != 94:
        raise SystemExit(f"error: {path} is not an Xtensa ET_REL object (type={e_type} machine={e_machine})")
    if ".crosspoint_app" not in names:
        raise SystemExit(f"error: {path} has no .crosspoint_app metadata section")


def disallowed_undefined_symbols(path, allowed_host_symbols):
    symbols = read_elf_symbols(path)
    undefined = []
    for name, bind, shndx in symbols:
        if shndx != SHN_UNDEF or bind == STB_LOCAL or not name:
            continue
        if name not in allowed_host_symbols:
            undefined.append(name)
    return sorted(set(undefined))


def load_manifest_components(extra_source_roots):
    components = []

    def add_manifest(path, base_dir, default_manifest=False):
        if not os.path.isfile(path):
            return
        with open(path, "r", encoding="utf-8") as f:
            manifest = json.load(f)
        for entry in manifest.get("components", []):
            source = entry.get("source")
            if not source:
                continue
            if default_manifest:
                resolved = os.path.normpath(os.path.join(REPO_ROOT, source))
            else:
                resolved = os.path.normpath(os.path.join(base_dir, source))
            components.append(
                {
                    "name": entry.get("name", os.path.basename(resolved)),
                    "kind": entry.get("kind", "framework"),
                    "cut": entry.get("cut"),
                    "source": resolved,
                    "provides": list(entry.get("provides", [])),
                    "provides_prefix": list(entry.get("provides_prefix", [])),
                    "unconditional": bool(entry.get("unconditional", False)),
                }
            )

    add_manifest(DEFAULT_MANIFEST, REPO_ROOT, default_manifest=True)
    seen_sources = {component["source"] for component in components}
    for root in extra_source_roots:
        root = os.path.abspath(root)
        if not os.path.isdir(root):
            raise SystemExit(f"error: SDK source root not found: {root}")
        manifest_path = os.path.join(root, "sdk_sources.json")
        if os.path.isfile(manifest_path):
            before = len(components)
            add_manifest(manifest_path, root)
            for component in components[before:]:
                if component["source"] in seen_sources:
                    continue
                seen_sources.add(component["source"])
            continue
        files = []
        for dirpath, dirs, names in os.walk(root):
            dirs[:] = [d for d in dirs if d not in ("build", ".git", "__pycache__")]
            for name in sorted(names):
                if name.endswith((".c", ".cc", ".cpp")):
                    files.append(os.path.join(dirpath, name))
        for source in sorted(files):
            source = os.path.normpath(source)
            if source in seen_sources:
                continue
            seen_sources.add(source)
            components.append(
                {
                    "name": os.path.relpath(source, root),
                    "kind": "framework",
                    "cut": None,
                    "source": source,
                    "provides": [],
                    "provides_prefix": [],
                    "unconditional": True,
                }
            )
    # Drop duplicate source entries if the default manifest was also passed.
    deduped = []
    used = set()
    for component in components:
        if component["source"] in used:
            continue
        used.add(component["source"])
        deduped.append(component)
    return deduped


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("app_dir", help="directory containing the app source")
    parser.add_argument("--output", help="output .bin path")
    parser.add_argument("--keep-objects", action="store_true", help="keep intermediate object files")
    parser.add_argument(
        "--sdk-include",
        action="append",
        default=[],
        metavar="DIR",
        help="additional SDK include root (repeatable)",
    )
    parser.add_argument(
        "--sdk-source",
        action="append",
        default=[],
        metavar="DIR",
        help="additional SDK framework/source root; DIR/sdk_sources.json enables selective linking (repeatable)",
    )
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

    include_roots = []
    for candidate in (
        INCLUDE_DIR,
        RUNTIME_INCLUDE_DIR,
        FRAMEWORK_INCLUDE_DIR,
        FRAMEWORK_TOYBOX_DIR,
        FREEINKUI_INCLUDE_DIR,
        FREEINK_ICONS_INCLUDE_DIR,
    ):
        if os.path.isdir(candidate) and candidate not in include_roots:
            include_roots.append(candidate)
    for extra in args.sdk_include:
        extra = os.path.abspath(extra)
        if not os.path.isdir(extra):
            raise SystemExit(f"error: SDK include root not found: {extra}")
        if extra not in include_roots:
            include_roots.append(extra)
    include_flags = [f"-I{root}" for root in include_roots]
    common_flags = COMMON_FLAGS + include_flags

    gcc = find_tool("gcc")
    gxx = find_tool("g++")
    cache_enabled, compiler_launcher, notice = build_cache.configure_process_environment(REPO_ROOT)
    print(f"{build_cache.NOTICE_PREFIX} {notice}")
    compiler_cache = [compiler_launcher] if cache_enabled and compiler_launcher else []
    objects = []

    def compile_one(src, tag, extra_flags=()):
        is_cpp = src.endswith((".cc", ".cpp"))
        compiler = gxx if is_cpp else gcc
        obj = os.path.join(build_dir, f"obj_{tag}_{os.path.basename(src)}.o")
        cmd = [*compiler_cache, compiler]
        flags = list(extra_flags or common_flags)
        if is_cpp:
            flags += ["-fno-rtti", "-fno-threadsafe-statics", "-std=gnu++20"]
        else:
            flags.append("-std=gnu11")
        cmd += flags + ["-c", src, "-o", obj]
        subprocess.run(cmd, check=True)
        objects.append(obj)
        return obj

    for index, src in enumerate(srcs):
        compile_one(src, f"app_{index}")

    runtime_srcs = runtime_sources()
    if not runtime_srcs:
        raise SystemExit(f"error: no runtime sources in {RUNTIME_DIR}")
    for index, src in enumerate(runtime_srcs):
        compile_one(src, f"runtime_{index}", common_flags + ["-fno-tree-loop-distribute-patterns"])

    def object_undefined(obj):
        return {
            name
            for name, bind, shndx in read_elf_symbols(obj)
            if shndx == SHN_UNDEF and bind != STB_LOCAL and name
        }

    undefined_symbols = set()
    for obj in objects:
        undefined_symbols.update(object_undefined(obj))

    components = load_manifest_components(args.sdk_source)
    selected = []
    selected_sources = set()

    def component_matches(component, names):
        provides = set(component["provides"])
        if provides & names:
            return True
        prefixes = tuple(component["provides_prefix"])
        if prefixes:
            for name in names:
                if name.startswith(prefixes):
                    return True
        return False

    for component in components:
        if component["unconditional"] and os.path.isfile(component["source"]):
            selected.append(component)
            selected_sources.add(component["source"])

    changed = True
    while changed:
        changed = False
        for component in components:
            if component in selected or component["source"] in selected_sources:
                continue
            if not component_matches(component, undefined_symbols):
                continue
            if not os.path.isfile(component["source"]):
                raise SystemExit(
                    f"error: app references SDK component {component['name']} but source is missing: {component['source']}"
                )
            selected.append(component)
            selected_sources.add(component["source"])
            changed = True
            obj = compile_one(component["source"], f"sdk_{len(selected)}_{len(objects)}")
            undefined_symbols.update(object_undefined(obj))

    # Link with the toolchain's compiler-support archive (soft-float and 64-bit
    # division helpers only); no firmware or toolchain libc/libm is pulled in.
    libgcc = subprocess.check_output([gcc, "-print-libgcc-file-name"], text=True).strip()
    cmd = [
        gcc,
        "-nostdlib",
        "-r",
        "-Wl,--no-relax",
        "-o",
        output,
        *objects,
        "-Wl,--start-group",
        libgcc,
        "-Wl,--end-group",
    ]
    subprocess.run(cmd, check=True)

    # Strip debug/unwind/vendor sections pulled from compiler-support archive
    # members. They are not loadable app sections; .eh_frame in particular
    # contains Xtensa PDIFF relocations the ET_REL loader does not need.
    objcopy = find_tool("objcopy")
    subprocess.run(
        [
            objcopy,
            "--remove-section=.eh_frame",
            "--remove-section=.rela.eh_frame",
            "--remove-section=.debug_*",
            "--remove-section=.rela.debug_*",
            "--remove-section=.comment",
            "--remove-section=.xt.prop",
            "--remove-section=.rela.xt.prop",
            "--remove-section=.xt.lit",
            "--remove-section=.rela.xt.lit",
            output,
        ],
        check=True,
    )

    if not args.keep_objects:
        for obj in objects:
            try:
                os.remove(obj)
            except OSError:
                pass

    validate_elf(output)
    allowed_host_symbols = load_export_symbols()
    disallowed = disallowed_undefined_symbols(output, allowed_host_symbols)
    if disallowed:
        raise SystemExit(
            "error: app references symbols that are not app-local and not in scripts/app_exports.txt: "
            + ", ".join(disallowed)
        )

    # Guard against accidental all-components/font-registry linkage: no
    # unselected manifest component may contribute symbols to the final ELF.
    final_symbol_names = {name for name, _, _ in read_elf_symbols(output) if name}
    selected_set = {component["source"] for component in selected}
    for component in components:
        if component["source"] in selected_set or component["unconditional"]:
            continue
        leaked = [symbol for symbol in component["provides"] if symbol in final_symbol_names]
        if leaked:
            raise SystemExit(
                f"error: unselected SDK component {component['name']} leaked symbols into {output}: "
                + ", ".join(leaked)
            )
        for prefix in component["provides_prefix"]:
            prefix_leaked = sorted(name for name in final_symbol_names if name.startswith(prefix))
            if prefix_leaked:
                raise SystemExit(
                    f"error: unselected SDK component {component['name']} leaked symbols into {output}: "
                    + ", ".join(prefix_leaked[:5])
                )

    def rel(path):
        try:
            return os.path.relpath(path, REPO_ROOT)
        except ValueError:
            return path

    framework_sources = sorted(rel(component["source"]) for component in selected if component["kind"] != "font_cut")
    font_components = [component for component in selected if component["kind"] == "font_cut"]
    font_cuts = sorted(
        component.get("cut") or component["name"] for component in font_components
    )
    runtime_report = sorted(rel(path) for path in runtime_srcs)
    host_symbols = sorted(
        name
        for name, bind, shndx in read_elf_symbols(output)
        if shndx == SHN_UNDEF and bind != STB_LOCAL and name
    )
    report = {
        "app": app_name,
        "output": rel(output),
        "runtime_sources": runtime_report,
        "framework_sources": framework_sources,
        "font_cuts": font_cuts,
        "components": [
            {"name": component["name"], "kind": component["kind"], "source": rel(component["source"])}
            for component in selected
        ],
        "host_symbols": sorted(set(host_symbols)),
    }
    report_path = output + ".sdk.json"
    with open(report_path, "w", encoding="utf-8") as f:
        json.dump(report, f, indent=2, sort_keys=True)
        f.write("\n")

    print(f"Built {output} ({os.path.getsize(output)} bytes)")
    print(f"SDK report: {report_path}")
    print("SDK runtime sources: " + (", ".join(runtime_report) if runtime_report else "(none)"))
    print("SDK framework sources: " + (", ".join(framework_sources) if framework_sources else "(none)"))
    print("SDK font cuts: " + (", ".join(font_cuts) if font_cuts else "(none)"))


if __name__ == "__main__":
    main()
