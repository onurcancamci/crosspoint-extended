#!/usr/bin/env python3
"""Validate built SD-card apps and stage metadata-named release assets.

Checks every built app against the firmware contract before release:
- required apps are present and are valid Xtensa ET_REL files with metadata;
- each file is non-empty and within kMaxAppFileBytes (4 MiB);
- the app metadata id/version/required ABI are read from .crosspoint_app;
- the .sdk.json report matches the manifest components actually linked;
- no unselected framework component or font cut contributes symbols;
- undefined symbols are limited to the generated host ABI export allowlist.

With --output-dir, validated binaries are copied using the metadata version and
ABI compatibility pair: <app>-abi<required_abi>-<app_version>.bin. The firmware
version is never used in app asset names.
"""

import argparse
import json
import os
import re
import shutil
import struct
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
SCRIPT_DIR = Path(__file__).resolve().parent
if str(SCRIPT_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPT_DIR))
import build_app  # noqa: E402

REQUIRED_APPS = ("tally", "calculator", "backgammon", "chess", "sudoku", "poker", "reading-stats")
MANIFEST_PATH = REPO_ROOT / "sdk" / "framework" / "sdk_sources.json"
APPELF_HEADER = REPO_ROOT / "lib" / "AppRuntime" / "AppElf.h"
META_MAGIC = 0x50415043  # "CPAP"
META_WIRE_SIZE = 92
SHT_PROGBITS = 1
ELF_ET_REL = 1
ELF_EM_XTENSA = 94
STB_LOCAL = 0
SHN_UNDEF = 0


def fail(message):
    raise SystemExit(f"error: {message}")


def parse_cpp_uint(path, name):
    text = path.read_text(encoding="utf-8")
    match = re.search(rf"constexpr\s+uint32_t\s+{re.escape(name)}\s*=\s*([^;]+);", text)
    if not match:
        fail(f"{path}: missing constexpr uint32_t {name}")
    expression = match.group(1).replace("U", "").replace("u", "").strip()
    if not re.fullmatch(r"[0-9\s*()]+", expression):
        fail(f"{path}: cannot evaluate {name}: {expression!r}")
    return int(eval(expression, {"__builtins__": {}}, {}))


def load_manifest():
    try:
        manifest = json.loads(MANIFEST_PATH.read_text(encoding="utf-8"))
    except (OSError, ValueError) as exc:
        fail(f"cannot read {MANIFEST_PATH}: {exc}")
    components = []
    for entry in manifest.get("components", []):
        source = entry.get("source")
        if not source:
            continue
        normalized = os.path.relpath(os.path.normpath(os.path.join(REPO_ROOT, source)), REPO_ROOT)
        components.append(
            {
                "name": entry.get("name", os.path.basename(normalized)),
                "kind": entry.get("kind", "framework"),
                "cut": entry.get("cut"),
                "source": normalized,
                "provides": list(entry.get("provides", [])),
                "provides_prefix": list(entry.get("provides_prefix", [])),
            }
        )
    if not components:
        fail(f"{MANIFEST_PATH}: no components")
    by_source = {}
    for component in components:
        if component["source"] in by_source:
            fail(f"{MANIFEST_PATH}: duplicate source {component['source']}")
        by_source[component["source"]] = component
    return components, by_source


def read_metadata(raw, path):
    parsed = build_app.read_elf_header_and_sections(raw)
    if parsed is None:
        fail(f"{path}: not a valid ELF32 little-endian file")
    e_type, e_machine, sections, names = parsed
    if e_type != ELF_ET_REL or e_machine != ELF_EM_XTENSA:
        fail(f"{path}: expected Xtensa ET_REL (type={e_type}, machine={e_machine})")
    if ".crosspoint_app" not in names:
        fail(f"{path}: missing .crosspoint_app metadata section")
    section = sections[names.index(".crosspoint_app")]
    section_type, offset, size = section[1], section[4], section[5]
    if section_type != SHT_PROGBITS or size < META_WIRE_SIZE or offset + size > len(raw):
        fail(f"{path}: invalid .crosspoint_app section")
    magic, struct_size, app_version, required_abi, id_bytes, name_bytes = struct.unpack_from(
        "<IHHI32s48s", raw, offset
    )
    if magic != META_MAGIC:
        fail(f"{path}: bad app metadata magic 0x{magic:08x}")
    if struct_size != META_WIRE_SIZE:
        fail(f"{path}: unsupported app metadata size {struct_size}")
    if id_bytes[-1] != 0 or name_bytes[-1] != 0:
        fail(f"{path}: unterminated app metadata string")
    app_id = id_bytes.split(b"\0", 1)[0].decode("ascii", "strict")
    app_name = name_bytes.split(b"\0", 1)[0].decode("utf-8", "strict")
    if not app_id or not app_name:
        fail(f"{path}: empty app metadata id or name")
    if app_id in (".", "..") or not re.fullmatch(r"[A-Za-z0-9._-]+", app_id):
        fail(f"{path}: invalid app metadata id {app_id!r}")
    if required_abi == 0:
        fail(f"{path}: app metadata required_abi is zero")
    if app_version == 0:
        fail(f"{path}: app metadata app_version is zero")
    return {
        "id": app_id,
        "name": app_name,
        "version": app_version,
        "required_abi": required_abi,
    }


def validate_app(path, *, max_bytes, host_abi, exports, manifest_components, manifest_by_source):
    try:
        raw = path.read_bytes()
    except OSError as exc:
        fail(f"{path}: cannot read: {exc}")
    if not raw:
        fail(f"{path}: file is empty")
    if len(raw) > max_bytes:
        fail(f"{path}: {len(raw)} bytes exceeds app cap {max_bytes} bytes")
    if len(raw) <= 64:
        fail(f"{path}: truncated app file ({len(raw)} bytes)")

    metadata = read_metadata(raw, path)
    stem = path.stem
    if metadata["id"] != stem:
        fail(f"{path}: metadata id {metadata['id']!r} does not match built app name {stem!r}")
    if metadata["required_abi"] > host_abi:
        fail(
            f"{path}: requires ABI {metadata['required_abi']}, "
            f"newer than firmware host ABI {host_abi}"
        )

    try:
        report_path = Path(str(path) + ".sdk.json")
        report = json.loads(report_path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as exc:
        fail(f"{path}: missing or invalid SDK report {path}.sdk.json: {exc}")
    if report.get("app") != stem:
        fail(f"{path}: SDK report app {report.get('app')!r} does not match {stem!r}")

    symbols = build_app.read_elf_symbols(str(path))
    defined_symbols = {name for name, _, _ in symbols if name}
    undefined_symbols = {
        name
        for name, bind, shndx in symbols
        if shndx == SHN_UNDEF and bind != STB_LOCAL and name
    }
    disallowed = sorted(undefined_symbols - exports)
    if disallowed:
        fail(f"{path}: references non-allowlisted host symbols: {', '.join(disallowed)}")
    report_host_symbols = sorted(set(report.get("host_symbols", [])))
    if report_host_symbols != sorted(undefined_symbols):
        fail(f"{path}: SDK report host_symbols do not match ELF undefined symbols")

    report_components = report.get("components")
    if not isinstance(report_components, list):
        fail(f"{path}: SDK report is missing the selected framework/font components list")
    selected_sources = set()
    selected_font_cuts = []
    selected_framework_sources = []
    for component in report_components:
        source = component.get("source") if isinstance(component, dict) else None
        if source not in manifest_by_source:
            fail(f"{path}: SDK report lists unknown component source {source!r}")
        expected = manifest_by_source[source]
        if component.get("name") != expected["name"] or component.get("kind") != expected["kind"]:
            fail(f"{path}: SDK report component {source!r} does not match sdk_sources.json")
        if source in selected_sources:
            fail(f"{path}: SDK report lists duplicate component source {source!r}")
        selected_sources.add(source)
        if expected["kind"] == "font_cut":
            selected_font_cuts.append(expected["cut"] or expected["name"])
        else:
            selected_framework_sources.append(source)

    if sorted(report.get("framework_sources", [])) != sorted(selected_framework_sources):
        fail(f"{path}: SDK report framework_sources do not match its components")
    if sorted(report.get("font_cuts", [])) != sorted(selected_font_cuts):
        fail(f"{path}: SDK report font_cuts do not match its selected components")

    for component in manifest_components:
        if component["source"] in selected_sources:
            continue
        leaked = [symbol for symbol in component["provides"] if symbol in defined_symbols]
        for prefix in component["provides_prefix"]:
            leaked.extend(sorted(symbol for symbol in defined_symbols if symbol.startswith(prefix)))
        if leaked:
            fail(
                f"{path}: unselected component {component['name']} leaked symbols: "
                + ", ".join(sorted(set(leaked))[:8])
            )

    asset_name = f"{metadata['id']}-abi{metadata['required_abi']}-{metadata['version']}.bin"
    return {
        "path": path,
        "metadata": metadata,
        "asset_name": asset_name,
        "size": len(raw),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--input-dir",
        required=True,
        help="directory containing built <app>.bin and <app>.bin.sdk.json outputs",
    )
    parser.add_argument(
        "--output-dir",
        help="optional directory to stage validated metadata-named release assets",
    )
    args = parser.parse_args()

    input_dir = Path(args.input_dir).resolve()
    if not input_dir.is_dir():
        fail(f"input directory not found: {input_dir}")
    app_paths = sorted(input_dir.glob("*.bin"))
    if not app_paths:
        fail(f"no app binaries found in {input_dir}")

    max_bytes = parse_cpp_uint(APPELF_HEADER, "kMaxAppFileBytes")
    host_abi = parse_cpp_uint(APPELF_HEADER, "kHostAbiVersion")
    exports = build_app.load_export_symbols()
    manifest_components, manifest_by_source = load_manifest()

    results = []
    seen_ids = set()
    seen_assets = set()
    for app_path in app_paths:
        result = validate_app(
            app_path,
            max_bytes=max_bytes,
            host_abi=host_abi,
            exports=exports,
            manifest_components=manifest_components,
            manifest_by_source=manifest_by_source,
        )
        app_id = result["metadata"]["id"]
        if app_id in seen_ids:
            fail(f"duplicate app id {app_id!r} in {input_dir}")
        seen_ids.add(app_id)
        if result["asset_name"] in seen_assets:
            fail(f"duplicate release asset name {result['asset_name']!r}")
        seen_assets.add(result["asset_name"])
        results.append(result)

    missing = sorted(set(REQUIRED_APPS) - seen_ids)
    if missing:
        fail(f"missing required app binaries in {input_dir}: {', '.join(missing)}")

    if args.output_dir:
        output_dir = Path(args.output_dir).resolve()
        if output_dir == input_dir:
            fail("--output-dir must differ from --input-dir")
        output_dir.mkdir(parents=True, exist_ok=True)
        for stale in output_dir.glob("*.bin"):
            stale.unlink()
        for result in results:
            shutil.copy2(result["path"], output_dir / result["asset_name"])

    for result in results:
        meta = result["metadata"]
        print(
            f"validated {meta['id']}: {result['size']} bytes, "
            f"abi={meta['required_abi']}, version={meta['version']} -> {result['asset_name']}"
        )
    print(f"Validated {len(results)} SD-card app(s) within {max_bytes} bytes (host ABI {host_abi})")


if __name__ == "__main__":
    main()
