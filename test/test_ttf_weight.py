"""Check the fork-local TTF font weight step mapping and content-key mixing."""

import os
from pathlib import Path
import shlex
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]


def fnv1a(data, seed=2166136261):
    value = seed
    for byte in data:
        value = ((value ^ byte) * 16777619) & 0xFFFFFFFF
    return value


offsets = [-32, -16, 0, 16, 32, 48, 64]
expected_hashes = [
    fnv1a(offset.to_bytes(4, "little", signed=True), 0x12345678) for offset in offsets
]

checks = []
for step, offset in enumerate(offsets):
    checks.append(f"assert(ttf_weight::offset26_6ForStep({step}) == {offset});")
for step in (7, 8, 255):
    checks.append(f"assert(ttf_weight::offset26_6ForStep({step}) == 0);")

checks.append("assert(ttf_weight::mixIntoContentKey(0x12345678u, 0) == 0x12345678u);")
for offset, expected in zip(offsets, expected_hashes):
    if offset == 0:
        continue
    checks.append(
        f"assert(ttf_weight::mixIntoContentKey(0x12345678u, {offset}) == 0x{expected:08x}u);"
    )
checks.append(
    "assert(ttf_weight::mixIntoContentKey(2166136261u, 0) == 2166136261u);"
)

harness = (
    "#include <TtfWeight.h>\n"
    "#include <cassert>\n"
    "#include <cstdint>\n"
    "int main() {\n"
    + "\n".join(checks)
    + "\n}\n"
)

# The runtime accessor must actually be wired into TtfEpdFont: face setup and
# nonzero content-key invalidation. Guard against future merge regressions.
ttf_source = (ROOT / "lib/EpdFont/TtfEpdFont.cpp").read_text()
content_key = ttf_source.split("uint32_t TtfEpdFont::contentKey() const {", 1)[1].split("\n}\n", 1)[0]
assert "ro.embolden26_6 = ttfWeightOffset26_6();" in ttf_source
assert "ttf_weight::mixIntoContentKey(hash, ttfWeightOffset26_6())" in content_key

with tempfile.TemporaryDirectory(prefix="ttf-weight-") as directory:
    cpp = Path(directory) / "ttf_weight.cpp"
    executable = Path(directory) / "ttf_weight"
    cpp.write_text(harness)
    subprocess.run(
        [
            os.environ.get("CXX", "c++"),
            "-std=c++20",
            "-Wall",
            "-Wextra",
            "-Werror",
            *shlex.split(os.environ.get("CXXFLAGS", "")),
            "-UNDEBUG",
            "-I",
            str(ROOT / "include"),
            str(cpp),
            "-o",
            str(executable),
        ],
        check=True,
    )
    subprocess.run([str(executable)], check=True)

print("TTF font weight checks passed")
