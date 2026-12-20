"""Host compiler/platform flags for native simulator builds.

Linux links OpenSSL for the simulator's MD5 support and uses GCC's narrowing
flag.  macOS uses CommonCrypto/curl instead, builds with Apple clang, and must
find Homebrew's ``sdl2-config`` even when launched with a minimal GUI PATH.
"""

from __future__ import annotations

import os
import shutil
import sys

Import("env")  # noqa: F821 - SCons injects this

env.Append(CFLAGS=["-std=gnu17"])

if sys.platform == "darwin":
    # GUI-launched builds have a minimal PATH; prefer Homebrew's sdl2-config.
    homebrew_bins = ["/opt/homebrew/bin", "/usr/local/bin"]
    env_vars = env.get("ENV") or {}
    path_entries = [
        entry for entry in env_vars.get("PATH", "").split(os.pathsep) if entry
    ]
    for directory in reversed(homebrew_bins):
        if directory in path_entries:
            path_entries.remove(directory)
        path_entries.insert(0, directory)
    env_vars["PATH"] = os.pathsep.join(path_entries)
    env["ENV"] = env_vars

    if shutil.which("sdl2-config", path=env_vars["PATH"]) is None:
        raise SystemExit(
            "[sim] sdl2-config was not found; install SDL2 with: brew install sdl2"
        )

    # Keep Linux's GCC flags unchanged on Darwin: drop OpenSSL and use Apple
    # clang's narrowing flag, plus libc++'s from_chars availability override.
    build_flags = list(env.get("BUILD_FLAGS") or [])
    removed = {"-lssl", "-lcrypto", "-Wno-narrowing"}
    build_flags = [
        flag for flag in build_flags
        if not (isinstance(flag, str) and flag.strip() in removed)
    ]
    build_flags.extend([
        "-Wno-c++11-narrowing",
        "-D_LIBCPP_DISABLE_AVAILABILITY",
    ])
    env["BUILD_FLAGS"] = build_flags
