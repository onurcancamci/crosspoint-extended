#!/usr/bin/env python3
"""Fail-open sccache compiler launcher.

Usage:
    sccache_compiler.py <real-compiler> [compiler args...]

Normal compilations run exactly as ``sccache <real-compiler> <args...>``. If
sccache itself fails with an infrastructure/fatal marker, the wrapper prints a
single non-sensitive warning and runs the real compiler directly once so an
optional cache failure never aborts a build. Normal compiler failures are
passed through without retrying.
"""

from __future__ import annotations

import os
import re
import shutil
import subprocess
import sys

NOTICE_PREFIX = "[build-cache]"
FATAL_PATTERNS = (
    re.compile(rb"sccache:\s*encountered fatal error", re.IGNORECASE),
    re.compile(rb"sccache:\s*error:", re.IGNORECASE),
    re.compile(rb"while hashing the input file", re.IGNORECASE),
    re.compile(rb"(?:couldn't|failed to) connect to (?:the )?(?:sccache )?server", re.IGNORECASE),
    re.compile(rb"failed to send data to or receive data from server", re.IGNORECASE),
    re.compile(rb"error reading compile response from server", re.IGNORECASE),
    re.compile(rb"failed to read response header", re.IGNORECASE),
    re.compile(rb"server startup failed", re.IGNORECASE),
    re.compile(rb"timed out waiting for server startup", re.IGNORECASE),
    re.compile(rb"sccache server closed the connection", re.IGNORECASE),
)


def is_sccache_fatal(output: bytes) -> bool:
    return any(pattern.search(output) for pattern in FATAL_PATTERNS)


def _warn(message: str) -> None:
    print(f"{NOTICE_PREFIX} {message}", file=sys.stderr, flush=True)


def _run_direct(compiler: str, args: list[str]) -> int:
    try:
        os.execvp(compiler, [compiler, *args])
    except OSError as exc:
        print(
            f"{NOTICE_PREFIX} could not run compiler {os.path.basename(compiler)}: {exc}",
            file=sys.stderr,
        )
        return 127


def _write_output(stream, data: bytes) -> None:
    if not data:
        return
    try:
        stream.buffer.write(data)
        stream.buffer.flush()
    except BrokenPipeError:
        pass


def _is_self(path: str, self_path: str) -> bool:
    resolved = shutil.which(path) or path
    try:
        return os.path.realpath(resolved) == self_path
    except OSError:
        return False


def main(argv: list[str]) -> int:
    if not argv or argv[0] in ("-h", "--help"):
        print(__doc__.strip(), file=sys.stderr if not argv else sys.stdout)
        return 0 if argv else 2

    compiler = argv[0]
    args = argv[1:]
    self_path = os.path.realpath(__file__)

    # Guard against a misconfigured recursive launcher: skip the launcher
    # layer and invoke the next real compiler directly.
    if _is_self(compiler, self_path):
        if not args:
            _warn("compiler launcher invoked without a compiler")
            return 2
        return _run_direct(args[0], args[1:])

    sccache = shutil.which("sccache")
    if not sccache:
        _warn("sccache not found; compiling directly without cache")
        return _run_direct(compiler, args)

    try:
        proc = subprocess.run(
            [sccache, compiler, *args],
            capture_output=True,
            check=False,
        )
    except OSError:
        _warn("sccache failed to start; compiling directly without cache")
        return _run_direct(compiler, args)

    stdout = proc.stdout or b""
    stderr = proc.stderr or b""
    if proc.returncode == 0:
        _write_output(sys.stdout, stdout)
        _write_output(sys.stderr, stderr)
        return 0

    combined = stderr + b"\n" + stdout
    if is_sccache_fatal(combined):
        _warn("sccache infrastructure failure; retrying this compile directly without cache")
        return _run_direct(compiler, args)

    _write_output(sys.stdout, stdout)
    _write_output(sys.stderr, stderr)
    return proc.returncode


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
