#!/usr/bin/env python3
"""FAT32 SD card image helpers for the X4 Pro QEMU harness.

The image is a raw disk with a DOS MBR and one FAT32 LBA partition at 1 MiB.
mtools/dosfstools are used for filesystem creation and offline file edits.
"""
import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

PARTITION_OFFSET = 1024 * 1024
PARTITION_SECTORS = 2048
DEFAULT_SIZE_MB = 128
MT_IMAGE_SUFFIX = f"@@{PARTITION_OFFSET}"


def need_tool(name: str) -> str:
    path = shutil.which(name)
    if not path:
        raise SystemExit(f"error: {name} not found; install dosfstools and mtools")
    return path


def _mt(tool: str, image: Path, *args: str, stdin=None, capture=False):
    exe = need_tool(tool)
    cmd = [exe, "-i", str(image) + MT_IMAGE_SUFFIX, *args]
    return subprocess.run(cmd, input=stdin, check=True, stdout=subprocess.PIPE if capture else None)


def create_image(path: Path, size_mb: int = DEFAULT_SIZE_MB, apps_dir: Path | None = None) -> Path:
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    # Build into a sibling temp file and atomically replace only after the
    # filesystem and baseline directories are complete. A failed/interrupted
    # creation must never leave a truncated image at the final path.
    tmp = path.with_name(path.name + ".tmp")
    if tmp.exists():
        tmp.unlink()
    try:
        size_bytes = size_mb * 1024 * 1024
        with open(tmp, "wb") as f:
            f.truncate(size_bytes)
        sectors = size_bytes // 512
        mbr = bytearray(512)
        mbr[446:462] = bytes([0x00, 0xFE, 0xFF, 0xFF, 0x0C, 0xFE, 0xFF, 0xFF]) + \
            PARTITION_SECTORS.to_bytes(4, "little") + (sectors - PARTITION_SECTORS).to_bytes(4, "little")
        mbr[510:512] = b"\x55\xaa"
        with open(tmp, "r+b") as f:
            f.write(mbr)
        need_tool("mkfs.vfat")
        subprocess.run(
            ["mkfs.vfat", "-F", "32", "-n", "CROSSPOINT", f"--offset={PARTITION_SECTORS}", str(tmp)],
            check=True, stdout=subprocess.DEVNULL,
        )
        _mt("mmd", tmp, "::/Apps", "::/.crosspoint")
        if apps_dir:
            apps_dir = Path(apps_dir)
            if apps_dir.is_dir():
                for item in sorted(apps_dir.iterdir()):
                    if item.is_file() and item.suffix == ".bin":
                        put_file(tmp, f"/Apps/{item.name}", item.read_bytes())
        os.replace(tmp, path)
    finally:
        if tmp.exists():
            try:
                tmp.unlink()
            except OSError:
                pass
    return path


def default_template_path(repo_root: Path) -> Path:
    return repo_root / ".cache" / "qemu" / "template.img"


def _template_ok(template: Path) -> bool:
    if not template.is_file() or template.stat().st_size == 0:
        return False
    try:
        md = need_tool("mdir")
        res = subprocess.run(
            [md, "-i", str(template) + MT_IMAGE_SUFFIX, "-b", "::/"],
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False,
        )
        return res.returncode == 0
    except SystemExit:
        return False


def ensure_template(repo_root: Path, apps_dir: Path | None = None, size_mb: int = DEFAULT_SIZE_MB) -> Path:
    template = default_template_path(repo_root)
    if _template_ok(template):
        return template
    if apps_dir is None:
        built = repo_root / "build" / "apps"
        apps_dir = built if built.is_dir() else None
    create_image(template, size_mb=size_mb, apps_dir=apps_dir)
    return template


def _norm(path: str) -> str:
    p = path.strip()
    if not p.startswith("/"):
        p = "/" + p
    return "::" + p


def ls(image: Path, path: str = "/") -> str:
    res = _mt("mdir", image, "-b", _norm(path), capture=True)
    return res.stdout.decode("utf-8", "replace")


def cat(image: Path, path: str) -> bytes:
    res = _mt("mtype", image, _norm(path), capture=True)
    return res.stdout


def put_file(image: Path, path: str, data: bytes) -> None:
    _mt("mcopy", image, "-o", "-", _norm(path), stdin=data, capture=True)


def get_file(image: Path, path: str) -> bytes:
    return cat(image, path)


def rm(image: Path, path: str) -> None:
    _mt("mdel", image, _norm(path), capture=True)


def mkdir(image: Path, path: str) -> None:
    _mt("mmd", image, _norm(path), capture=True)


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    sub = ap.add_subparsers(dest="cmd", required=True)
    c = sub.add_parser("create")
    c.add_argument("image", type=Path)
    c.add_argument("--size-mb", type=int, default=DEFAULT_SIZE_MB)
    c.add_argument("--apps-dir", type=Path)
    for name in ("ls", "cat", "get"):
        p = sub.add_parser(name)
        p.add_argument("image", type=Path)
        p.add_argument("path")
    p = sub.add_parser("put")
    p.add_argument("image", type=Path)
    p.add_argument("host_path", type=Path)
    p.add_argument("path")
    p = sub.add_parser("rm")
    p.add_argument("image", type=Path)
    p.add_argument("path")
    args = ap.parse_args(argv)
    if args.cmd == "create":
        create_image(args.image, args.size_mb, args.apps_dir)
    elif args.cmd == "ls":
        print(ls(args.image, args.path), end="")
    elif args.cmd in ("cat", "get"):
        sys.stdout.buffer.write(cat(args.image, args.path))
    elif args.cmd == "put":
        put_file(args.image, args.path, args.host_path.read_bytes())
    elif args.cmd == "rm":
        rm(args.image, args.path)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
