#!/usr/bin/env python3
"""Regenerate the calculator monospaced font headers (NotoSansMono, OFL)."""

from __future__ import annotations

import subprocess
import sys
import tempfile
import urllib.request
from pathlib import Path

PROJECT = Path(__file__).resolve().parent.parent
FONTCONVERT = PROJECT / "lib/EpdFont/scripts/fontconvert.py"
OUT_DIR = PROJECT / "src/activities/calculator/fonts"
SOURCES = {
    "Regular": "https://raw.githubusercontent.com/notofonts/notofonts.github.io/main/fonts/NotoSansMono/hinted/ttf/NotoSansMono-Regular.ttf",
    "Bold": "https://raw.githubusercontent.com/notofonts/notofonts.github.io/main/fonts/NotoSansMono/hinted/ttf/NotoSansMono-Bold.ttf",
}
CUTS = [
    ("calc_6_regular", 6, "Regular"),
    ("calc_8_regular", 8, "Regular"),
    ("calc_8_bold", 8, "Bold"),
    ("calc_10_regular", 10, "Regular"),
    ("calc_10_bold", 10, "Bold"),
]
INTERVALS = """intervals = [
    (0x0020, 0x007E),
    (0x00AC, 0x00AC),
    (0x00B0, 0x00B1),
    (0x00B5, 0x00B5),
    (0x00D7, 0x00D7),
    (0x00F7, 0x00F7),
    (0x0391, 0x03A9),
    (0x03B1, 0x03C9),
    (0x2013, 0x2014),
    (0x2026, 0x2026),
    (0x2032, 0x2032),
    (0x2126, 0x2126),
    (0x2190, 0x2193),
    (0x2212, 0x2212),
    (0x221A, 0x221A),
    (0x221E, 0x221E),
    (0x2227, 0x2228),
    (0x2260, 0x2260),
    (0x2264, 0x2265),
]

"""


def patched_fontconvert(dest: Path) -> None:
    source = FONTCONVERT.read_text(encoding="utf-8")
    start = source.index("intervals = [")
    end = source.index("add_ints = []")
    dest.write_text(source[:start] + INTERVALS + source[end:], encoding="utf-8")


def main() -> int:
    try:
        import fontTools  # noqa: F401
        import freetype  # noqa: F401
    except ImportError:
        print("Install lib/EpdFont/scripts/requirements.txt first", file=sys.stderr)
        return 1
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as temp:
        work = Path(temp)
        converter = work / "fontconvert_calc.py"
        patched_fontconvert(converter)
        fonts = {}
        for style, url in SOURCES.items():
            path = work / f"NotoSansMono-{style}.ttf"
            urllib.request.urlretrieve(url, path)
            fonts[style] = path
        for name, size, style in CUTS:
            result = subprocess.run(
                [sys.executable, str(converter), name, str(size), str(fonts[style]), "--force-autohint"],
                cwd=str(FONTCONVERT.parent),
                check=True,
                capture_output=True,
                text=True,
            )
            (OUT_DIR / f"{name}.h").write_text(result.stdout, encoding="utf-8")
            print(f"generated {name}.h")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
