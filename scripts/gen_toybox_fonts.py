#!/usr/bin/env python3
"""Generate FreeInkUI BitmapFont headers for the app SDK Toybox framework.

Reads the committed 1-bit EpdFont headers (CrossPlay's Toybox UI cuts and the
fork's calculator cuts) and emits app-ready BitmapFont headers plus one small
source per cut, so scripts/build_app.py can link only the cuts an app uses.

Usage:
    python3 scripts/gen_toybox_fonts.py \
        --toybox-fonts /path/to/crossplay/src/apps_local/ui/fonts \
        --calc-fonts src/activities/calculator/fonts \
        --out sdk/framework/toybox/fonts
"""

from __future__ import annotations

import argparse
import re
from pathlib import Path

PROJECT = Path(__file__).resolve().parent.parent

CUTS = [
    # (source name, output name, license file, attribution)
    ("toybox_10", "toybox_10", "OFL-Jersey25.txt", "Jersey 25"),
    ("toybox_14", "toybox_14", "OFL-Jersey25.txt", "Jersey 25"),
    ("toybox_20", "toybox_20", "OFL-Jersey25.txt", "Jersey 25"),
    ("toybox_30", "toybox_30", "OFL-Jersey25.txt", "Jersey 25"),
    ("toybox_44", "toybox_44", "OFL-Jersey25.txt", "Jersey 25"),
    ("toybox_64", "toybox_64", "OFL-Jersey25.txt", "Jersey 25"),
    ("instrument_10", "instrument_10", "OFL-InstrumentSerif.txt", "Instrument Serif"),
    ("instrument_13", "instrument_13", "OFL-InstrumentSerif.txt", "Instrument Serif"),
    ("instrument_24", "instrument_24", "OFL-InstrumentSerif.txt", "Instrument Serif"),
    ("reading_serif_11", "reading_serif_11", "OFL-NotoSerif.txt", "Noto Serif"),
    ("reading_serif_14", "reading_serif_14", "OFL-NotoSerif.txt", "Noto Serif"),
    ("reading_serif_bold_12", "reading_serif_bold_12", "OFL-NotoSerif.txt", "Noto Serif Bold"),
    ("reading_serif_bold_16", "reading_serif_bold_16", "OFL-NotoSerif.txt", "Noto Serif Bold"),
    ("reading_serif_bold_18", "reading_serif_bold_18", "OFL-NotoSerif.txt", "Noto Serif Bold"),
    ("calc_6_regular", "calc_6_regular", "OFL-NotoSansMono.txt", "NotoSansMono Regular"),
    ("calc_8_regular", "calc_8_regular", "OFL-NotoSansMono.txt", "NotoSansMono Regular"),
    ("calc_8_bold", "calc_8_bold", "OFL-NotoSansMono.txt", "NotoSansMono Bold"),
    ("calc_10_regular", "calc_10_regular", "OFL-NotoSansMono.txt", "NotoSansMono Regular"),
    ("calc_10_bold", "calc_10_bold", "OFL-NotoSansMono.txt", "NotoSansMono Bold"),
]


def parse_header(path: Path, name: str):
    text = path.read_text(encoding="utf-8")

    def array_body(decl_pattern: str) -> str:
        match = re.search(decl_pattern, text, re.S)
        if not match:
            raise SystemExit(f"error: {path}: missing {decl_pattern}")
        return match.group(1)

    bitmap_body = array_body(rf"Bitmaps\[\d+\]\s*=\s*\{{(.*?)\}}\s*;")
    bitmap = [int(value, 0) for value in re.findall(r"0x[0-9A-Fa-f]+|\b\d+\b", bitmap_body)]

    glyph_body = array_body(rf"Glyphs\[\]\s*=\s*\{{(.*?)\}}\s*;")
    glyphs = []
    for match in re.finditer(r"\{([^{}]*)\}", glyph_body):
        values = [int(value.strip(), 0) for value in match.group(1).split(",") if value.strip()]
        if len(values) != 7:
            raise SystemExit(f"error: {path}: malformed EpdGlyph {match.group(0)}")
        glyphs.append(values)

    interval_body = array_body(rf"Intervals\[\]\s*=\s*\{{(.*?)\}}\s*;")
    intervals = []
    for match in re.finditer(r"\{([^{}]*)\}", interval_body):
        values = [int(value.strip(), 0) for value in match.group(1).split(",") if value.strip()]
        if len(values) != 3:
            raise SystemExit(f"error: {path}: malformed interval {match.group(0)}")
        intervals.append(values)

    data_body = array_body(rf"EpdFontData\s+{re.escape(name)}\s*=\s*\{{(.*?)\}}\s*;")
    data_body = re.sub(r"//[^\n]*", "", data_body)
    data = [token.strip() for token in data_body.split(",") if token.strip()]
    advance_y = int(data[4], 0)
    ascender = int(data[5], 0)
    is_2bit = data[7].lower() == "true"
    if is_2bit:
        raise SystemExit(f"error: {path}: expected a 1-bit cut")
    return bitmap, glyphs, intervals, advance_y, ascender


def convert(name: str, source: Path):
    bitmap, glyphs, intervals, advance_y, ascender = parse_header(source, name)
    cp_to_glyph = {}
    for first, last, offset in intervals:
        for cp in range(first, last + 1):
            index = offset + (cp - first)
            if index >= len(glyphs):
                raise SystemExit(f"error: {source}: interval U+{cp:04X} maps past glyph table")
            cp_to_glyph[cp] = glyphs[index]

    first = min(cp_to_glyph)
    last = max(cp_to_glyph)
    table = []
    for cp in range(first, last + 1):
        glyph = cp_to_glyph.get(cp)
        if glyph is None:
            table.append((0, 0, 0, 0, 0, 0))
            continue
        width, height, advance_x, left, top, data_len, data_offset = glyph
        if width * height > 0 and data_offset + data_len > len(bitmap):
            raise SystemExit(f"error: {source}: glyph U+{cp:04X} bitmap out of range")
        expected_len = (width * height + 7) // 8
        if data_len != expected_len:
            raise SystemExit(
                f"error: {source}: glyph U+{cp:04X} dataLength {data_len} != expected {expected_len}"
            )
        adv = (advance_x + 8) >> 4
        if data_offset > 0xFFFF or width > 0xFF or height > 0xFF or adv > 0xFF:
            raise SystemExit(f"error: {source}: glyph U+{cp:04X} exceeds BitmapFont limits")
        if not -128 <= left <= 127 or not -128 <= -top <= 127:
            raise SystemExit(f"error: {source}: glyph U+{cp:04X} offset exceeds FontGlyph limits")
        table.append((data_offset, width, height, adv, left, -top))
    max_width = max((entry[1] for entry in table), default=0)
    max_height = max((entry[2] for entry in table), default=0)
    if not 0 <= advance_y <= 255 or not 0 <= ascender <= 255:
        raise SystemExit(f"error: {source}: metrics exceed BitmapFont limits")
    return {
        "bitmap": bitmap,
        "glyphs": table,
        "first": first,
        "last": last,
        "advance_y": advance_y,
        "ascender": ascender,
        "max_width": max_width,
        "max_height": max_height,
    }


def symbol_name(name: str) -> str:
    return "cp_sdk_font_" + name


def alias_name(name: str) -> str:
    parts = name.split("_")
    return "k" + "".join(part[:1].upper() + part[1:] for part in parts)


def write_cut(out_dir: Path, name: str, license_file: str, attribution: str, source_name: str, data):
    raw = Path(source_name).read_text(encoding="utf-8")
    source_comment = ""
    match = re.search(r"/\*\*(.*?)\*/", raw, re.S)
    if match:
        source_comment = "\n".join(line.rstrip() for line in match.group(1).strip().splitlines())

    header_path = out_dir / f"{name}.h"
    cpp_path = out_dir / f"{name}.cpp"
    sym = symbol_name(name)
    alias = alias_name(name)
    header = []
    P = header.append
    P("#pragma once")
    P("")
    P("// AUTO-GENERATED by scripts/gen_toybox_fonts.py — do not edit by hand.")
    P(f"// Source typeface: {attribution} (SIL Open Font License 1.1).")
    P(f"// License text: sdk/framework/toybox/licenses/{license_file}.")
    P("// Converted from the committed 1-bit cut; no TTF or font tool is needed at build time.")
    if source_comment:
        for line in source_comment.splitlines():
            P("// " + line)
    P("")
    P("#include <FreeInkUIFont.h>")
    P("#include <stdint.h>")
    P("")
    P("namespace toybox {")
    P("namespace fonts {")
    P("")
    P(f"inline constexpr uint8_t {alias}Bitmap[] = {{")
    bitmap = data["bitmap"]
    for i in range(0, len(bitmap), 16):
        P("    " + ", ".join(f"0x{b:02X}" for b in bitmap[i : i + 16]) + ",")
    P("};")
    P("")
    P(f"inline constexpr freeink::ui::FontGlyph {alias}Glyphs[] = {{")
    for offset, width, height, adv, xoff, yoff in data["glyphs"]:
        P(f"    {{{offset}, {width}, {height}, {adv}, {xoff}, {yoff}}},")
    P("};")
    P("")
    P("}  // namespace fonts")
    P("}  // namespace toybox")
    P("")
    P(f'extern "C" const freeink::ui::BitmapFont {sym};')
    P("")
    P("namespace toybox {")
    P("namespace fonts {")
    P("")
    P(f"inline constexpr const freeink::ui::BitmapFont& {alias} = {sym};")
    P("")
    P("}  // namespace fonts")
    P("}  // namespace toybox")
    P("")
    header_path.write_text("\n".join(header), encoding="utf-8")

    source = [
        f'#include "{name}.h"',
        "",
        "namespace toybox {",
        "namespace fonts {",
        "",
        f'extern "C" const freeink::ui::BitmapFont {sym} = {{',
        f"    {alias}Bitmap,",
        f"    {alias}Glyphs,",
        f"    0x{data['first']:04X},",
        f"    0x{data['last']:04X},",
        f"    {data['advance_y']},",
        f"    {data['ascender']},",
        f"    {data['max_width']},",
        f"    {data['max_height']},",
        "    1,",
        "};",
        "",
        "}  // namespace fonts",
        "}  // namespace toybox",
        "",
    ]
    cpp_path.write_text("\n".join(source), encoding="utf-8")
    glyph_count = len(data["glyphs"])
    print(
        f"{name}: U+{data['first']:04X}..U+{data['last']:04X} glyphs={glyph_count} "
        f"bitmap={len(data['bitmap'])} yAdvance={data['advance_y']} ascent={data['ascender']} "
        f"max={data['max_width']}x{data['max_height']}"
    )


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--toybox-fonts", default="/tmp/crossplay/src/apps_local/ui/fonts")
    parser.add_argument("--calc-fonts", default=str(PROJECT / "src/activities/calculator/fonts"))
    parser.add_argument("--out", default=str(PROJECT / "sdk/framework/toybox/fonts"))
    args = parser.parse_args()
    toybox_dir = Path(args.toybox_fonts)
    calc_dir = Path(args.calc_fonts)
    out_dir = Path(args.out)
    out_dir.mkdir(parents=True, exist_ok=True)
    for name, out_name, license_file, attribution in CUTS:
        source = (calc_dir if name.startswith("calc_") else toybox_dir) / f"{name}.h"
        if not source.is_file():
            raise SystemExit(f"error: missing source cut {source}")
        data = convert(name, source)
        write_cut(out_dir, out_name, license_file, attribution, str(source), data)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
