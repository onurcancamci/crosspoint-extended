"""
PlatformIO post-load script: register a `unit-tests` custom target so
`pio run -t unit-tests` builds and runs the host gtest suites under test/.

The target shells out to CMake/CTest; the gtest framework is fetched and
the suites are built outside the PlatformIO/ESP-IDF toolchain (this is a
host build, not a firmware build). CMake commands run through the shared
object-cache wrapper so local host-test compilation uses the same sccache/S3
cache as firmware and simulator builds.
"""

import os
import sys

Import("env")  # noqa: F821  -- provided by PlatformIO at script load

PROJECT_DIR = env["PROJECT_DIR"]  # noqa: F821
BUILD_DIR = os.path.join(PROJECT_DIR, "build", "test")
TEST_SRC_DIR = os.path.join(PROJECT_DIR, "test")
CACHE_WRAPPER = os.path.join(PROJECT_DIR, "scripts", "with_object_cache.py")
PYTHON = sys.executable

env.AddCustomTarget(  # noqa: F821
    name="unit-tests",
    dependencies=None,
    actions=[
        f'"{PYTHON}" "{CACHE_WRAPPER}" --quiet -- cmake -S "{TEST_SRC_DIR}" -B "{BUILD_DIR}" -DCMAKE_BUILD_TYPE=Release',
        f'"{PYTHON}" "{CACHE_WRAPPER}" --quiet -- cmake --build "{BUILD_DIR}"',
        f'ctest --test-dir "{BUILD_DIR}" --output-on-failure -j',
    ],
    title="Host unit tests",
    description="Build and run gtest suites in test/ via CMake/CTest",
)
