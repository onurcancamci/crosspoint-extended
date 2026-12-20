#!/usr/bin/env python3
"""Fetch, patch and build the pinned ESP32-S3 QEMU for the X4 Pro harness.

The upstream Espressif QEMU tree is pinned by commit and tarball SHA-256.
CrossPoint's board machine/devices live in qemu/overlay and qemu/upstream.patch
in this repository, so no prebuilt binaries are committed.
"""
import argparse
import hashlib
import os
import shutil
import subprocess
import sys
import urllib.request
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
QEMU_DIR = REPO_ROOT / "qemu"
CACHE_ROOT = REPO_ROOT / ".cache" / "qemu"

UPSTREAM_COMMIT = "093b0c343e5457f16ead57d89cf2a75361cf3acf"
UPSTREAM_SHA256 = "28e04d3eb55358d5a67726b68b4fb32943af1f2a761766e06180674499168498"
UPSTREAM_URL = f"https://codeload.github.com/espressif/qemu/tar.gz/{UPSTREAM_COMMIT}"

SUBPROJECTS = [
    ("keycodemapdb", "https://github.com/qemu/keycodemapdb.git", "f5772a62ec52591ff6870b7e8ef32482371f22c6"),
    ("berkeley-softfloat-3", "https://github.com/qemu/berkeley-softfloat-3.git", "b64af41c3276f97f0e181920400ee056b9c88037"),
    ("berkeley-testfloat-3", "https://github.com/qemu/berkeley-testfloat-3.git", "e7af9751d9f9fd3b47911f51a5cfd08af256a9ab"),
]


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def run(cmd, cwd=None, env=None):
    print("+", " ".join(str(c) for c in cmd), flush=True)
    subprocess.run(cmd, cwd=cwd, env=env, check=True)


def check_host_tools():
    missing = [t for t in ("meson", "ninja", "flex", "bison", "git", "patch") if not shutil.which(t)]
    if missing:
        raise SystemExit(
            "error: missing host tools: " + ", ".join(missing) + "\n"
            "Install with: sudo apt-get install -y meson ninja-build flex bison "
            "libglib2.0-dev libpixman-1-dev libgcrypt20-dev patch git"
        )
    for pkg in ("glib-2.0", "pixman-1", "libgcrypt"):
        r = subprocess.run(["pkg-config", "--exists", pkg])
        if r.returncode != 0:
            raise SystemExit(
                f"error: pkg-config cannot find {pkg}; install libglib2.0-dev libpixman-1-dev libgcrypt20-dev"
            )


def download_upstream() -> Path:
    downloads = CACHE_ROOT / "downloads"
    downloads.mkdir(parents=True, exist_ok=True)
    tar = downloads / f"qemu-{UPSTREAM_COMMIT[:12]}.tar.gz"
    if not tar.is_file() or sha256_file(tar) != UPSTREAM_SHA256:
        print(f"Downloading {UPSTREAM_URL}", flush=True)
        tmp = tar.with_suffix(".part")
        with urllib.request.urlopen(UPSTREAM_URL, timeout=120) as resp, open(tmp, "wb") as out:
            shutil.copyfileobj(resp, out)
        actual = sha256_file(tmp)
        if actual != UPSTREAM_SHA256:
            tmp.unlink()
            raise SystemExit(f"error: QEMU tarball checksum mismatch: got {actual}, expected {UPSTREAM_SHA256}")
        tmp.replace(tar)
    else:
        print(f"Using cached {tar} (sha256 ok)", flush=True)
    return tar


def prepare_source(clean: bool = False) -> Path:
    src = CACHE_ROOT / f"src-{UPSTREAM_COMMIT[:12]}"
    marker = src / ".crosspoint-overlay-ok"
    if clean and src.exists():
        shutil.rmtree(src)
    if not marker.is_file():
        if src.exists():
            shutil.rmtree(src)
        tar = download_upstream()
        tmp_src = CACHE_ROOT / "extract-tmp"
        if tmp_src.exists():
            shutil.rmtree(tmp_src)
        tmp_src.mkdir(parents=True)
        run(["tar", "-xzf", str(tar), "-C", str(tmp_src)])
        extracted = next(tmp_src.iterdir())
        extracted.rename(src)
        shutil.rmtree(tmp_src)
        patch = QEMU_DIR / "upstream.patch"
        if patch.stat().st_size:
            run(["patch", "-p1", "-i", str(patch)], cwd=src)
        overlay = QEMU_DIR / "overlay"
        for root, _, files in os.walk(overlay):
            for name in files:
                s = Path(root) / name
                rel = s.relative_to(overlay)
                dst = src / rel
                dst.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(s, dst)
        for name, url, rev in SUBPROJECTS:
            d = src / "subprojects" / name
            if not (d / ".git").exists():
                if d.exists():
                    shutil.rmtree(d)
                d.mkdir(parents=True)
                run(["git", "init", "-q"], cwd=d)
                run(["git", "fetch", "--depth", "1", url, rev], cwd=d)
                run(["git", "checkout", "-q", "FETCH_HEAD"], cwd=d)
            pkg = src / "subprojects" / "packagefiles" / name
            if pkg.is_dir():
                for item in pkg.iterdir():
                    if item.is_file():
                        shutil.copyfile(item, d / item.name)
        marker.write_text(f"{UPSTREAM_COMMIT}\n")
    else:
        print(f"Using prepared QEMU source at {src}", flush=True)
    return src


def build_qemu(src: Path, install_dir: Path, jobs: int):
    # Enable the SDL display when SDL2 dev headers are available so humans can
    # run qemu-system-xtensa with a visible window; agents/headless runs do not
    # need it and use -display none. The QEMU panel console/screendump works
    # either way.
    sdl = subprocess.run(["pkg-config", "--exists", "sdl2"]).returncode == 0
    configure = [
        "./configure", "--target-list=xtensa-softmmu", "--disable-werror",
        "--disable-docs", "--disable-gtk", "--enable-sdl" if sdl else "--disable-sdl",
        "--disable-vnc", "--disable-fdt",
    ]
    if not (src / "build" / "build.ninja").is_file():
        run(configure, cwd=src)
    run(["ninja", "-C", "build", "-j", str(jobs), "qemu-system-xtensa"], cwd=src)
    bindir = install_dir / "bin"
    sharedir = install_dir / "share" / "qemu"
    bindir.mkdir(parents=True, exist_ok=True)
    sharedir.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src / "build" / "qemu-system-xtensa", bindir / "qemu-system-xtensa")
    for item in (src / "pc-bios").iterdir():
        if item.is_file():
            shutil.copy2(item, sharedir / item.name)
    current = CACHE_ROOT / "current"
    if current.is_symlink() or current.exists():
        if current.is_dir() and not current.is_symlink():
            shutil.rmtree(current)
        else:
            current.unlink()
    current.symlink_to(install_dir.relative_to(CACHE_ROOT))
    print(f"Installed QEMU: {bindir / 'qemu-system-xtensa'}")


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--clean", action="store_true", help="re-extract upstream source")
    ap.add_argument("--jobs", "-j", type=int, default=os.cpu_count() or 4)
    args = ap.parse_args(argv)
    check_host_tools()
    src = prepare_source(clean=args.clean)
    install_dir = CACHE_ROOT / UPSTREAM_COMMIT[:12]
    build_qemu(src, install_dir, args.jobs)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
