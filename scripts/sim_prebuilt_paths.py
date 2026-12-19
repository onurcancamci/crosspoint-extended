"""Stabilize PlatformIO library build directory names for the simulator.

PlatformIO hashes the absolute library path into ``lib<hash>``. A prebuilt
simulator build tree restored into a different checkout path would otherwise
look for different directory names and rebuild every firmware object. Hash the
library's project-relative path instead so the same sources map to the same
build directory in any checkout.
"""

from __future__ import annotations

import hashlib
import os
import sys


def _stable_build_dir(self):
    project = os.path.abspath(self.envorigin.subst("$PROJECT_DIR"))
    real_path = os.path.realpath(self.path)
    real_project = os.path.realpath(project)
    try:
        relative = os.path.relpath(real_path, real_project)
    except ValueError:
        relative = real_path
    if relative.startswith(".."):
        relative = real_path
    key = relative.replace(os.sep, "/")
    lib_hash = hashlib.sha1(key.encode("utf-8")).hexdigest()[:3]
    return os.path.join(
        "$BUILD_DIR", "lib%s" % lib_hash, os.path.basename(self.path)
    )


# PlatformIO's SCons tool loader imports piolib under both its bare tool name
# and its package name; patch every loaded copy that exposes LibBuilderBase.
for _module in list(sys.modules.values()):
    _cls = getattr(_module, "LibBuilderBase", None)
    if isinstance(_cls, type):
        _cls.build_dir = property(_stable_build_dir)
