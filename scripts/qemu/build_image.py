#!/usr/bin/env python3
"""Build a 16 MB QEMU flash image from the PlatformIO qemu_x4pro build outputs.

Layout matches the X4 Pro 16 MB flash:
  bootloader.bin @ 0x000000
  partitions.bin @ 0x008000
  firmware.bin   @ 0x010000
"""
import argparse
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
DEFAULT_BUILD_DIR = REPO_ROOT / ".pio" / "build" / "qemu_x4pro"
DEFAULT_OUT = REPO_ROOT / ".cache" / "qemu" / "firmware-merged.bin"
FLASH_SIZE = 16 * 1024 * 1024
LAYOUT = [
    ("bootloader.bin", 0x000000),
    ("partitions.bin", 0x008000),
    ("firmware.bin", 0x010000),
]


def build_image(build_dir: Path, out: Path, size: int = FLASH_SIZE) -> Path:
    image = bytearray(size)
    for name, offset in LAYOUT:
        src = build_dir / name
        if not src.is_file():
            raise SystemExit(f"error: missing {src}; run `pio run -e qemu_x4pro` first")
        data = src.read_bytes()
        if offset + len(data) > size:
            raise SystemExit(f"error: {name} at 0x{offset:x} exceeds {size} byte flash")
        image[offset : offset + len(data)] = data
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(image)
    return out


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--build-dir", type=Path, default=DEFAULT_BUILD_DIR)
    ap.add_argument("--out", type=Path, default=DEFAULT_OUT)
    ap.add_argument("--size-mb", type=int, default=16)
    args = ap.parse_args(argv)
    out = build_image(args.build_dir, args.out, args.size_mb * 1024 * 1024)
    print(f"Wrote {out} ({out.stat().st_size} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
