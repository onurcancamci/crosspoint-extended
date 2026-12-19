#!/usr/bin/env python3
"""Run a local build command with the shared sccache/S3 environment.

Usage:
    python3 scripts/with_object_cache.py -- <command> [args...]

The shared configuration is resolved exactly like the PlatformIO pre-build
script. CMake configures the fail-open sccache compiler launcher wrapper when
the cache is enabled. If the cache cannot be used (GitHub Actions, missing
tools/S3 config, unreachable backend or CROSSPOINT_OBJECT_CACHE=0), the command
still runs and one non-sensitive notice is printed.
"""

from __future__ import annotations

import os
import sys

import build_cache


def main(argv: list[str]) -> int:
    quiet = False
    if argv and argv[0] == "--quiet":
        quiet = True
        argv = argv[1:]
    if not argv or argv[0] in ("-h", "--help"):
        print(__doc__.strip())
        return 0 if argv else 2
    if argv[0] == "--":
        argv = argv[1:]
    if not argv:
        print(__doc__.strip())
        return 2

    _enabled, _sccache, notice = build_cache.configure_process_environment()
    if not quiet:
        print(f"{build_cache.NOTICE_PREFIX} {notice}", flush=True)
    try:
        os.execvp(argv[0], argv)
    except FileNotFoundError:
        print(f"with_object_cache.py: command not found: {argv[0]}", file=sys.stderr)
        return 127


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
