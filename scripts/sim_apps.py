"""Compile the bundled SD-card apps for the host/Linux/macOS/browser simulator.

The real device loads Xtensa ET_REL binaries from /Apps/*.bin. The simulator
cannot execute Xtensa machine code, so it builds the same app sources for the
host/wasm target and registers each entry point by its metadata id. This script
only runs for the simulator environments (platformio.sim.ini); firmware builds
keep using scripts/build_app.py and the device ELF loader.
"""

import os
import pathlib
import sys

Import("env")  # noqa: F821 - SCons injects this

project = env.subst("$PROJECT_DIR")

# Include roots used by scripts/build_app.py. Host standard library headers are
# provided by the simulator toolchain; sdk/runtime/include is intentionally not
# added here because it replaces libc/C++ with the freestanding app runtime.
host_include = None
if sys.platform == "darwin":
    # Mach-O requires a segment,section pair and cannot use the ELF-style
    # ".crosspoint_app" section name. Generate a host-only wrapper around the
    # public header so the apps keep the same metadata symbol without touching
    # the firmware/device header or the pinned simulator checkout.
    source_header = (pathlib.Path(project) / "include" / "crosspoint_apps" / "cp_app.h").resolve()
    host_include = pathlib.Path(env.subst("$BUILD_DIR")) / "host_include"
    target_header = host_include / "crosspoint_apps" / "cp_app.h"
    target_header.parent.mkdir(parents=True, exist_ok=True)
    wrapper_text = (
        "#pragma once\n"
        f'#include "{source_header.as_posix()}"\n'
        "#undef CP_APP_METADATA_SECTION\n"
        '#define CP_APP_METADATA_SECTION "__DATA,.crosspoint_app"\n'
    )
    if not target_header.exists() or target_header.read_text() != wrapper_text:
        target_header.write_text(wrapper_text)

if host_include is not None:
    env.Prepend(CPPPATH=[str(host_include)])
env.Append(
    CPPPATH=[
        os.path.join(project, "include"),
        os.path.join(project, "sdk", "framework", "include"),
        os.path.join(project, "sdk", "framework", "toybox"),
        os.path.join(project, "freeink-sdk", "libs", "ui", "FreeInkUI", "include"),
        os.path.join(project, "freeink-sdk", "libs", "assets", "Icons", "include"),
    ]
)


def add_sources(name, source_dir, src_filter="+<*>"):
    env.BuildSources(
        f"$BUILD_DIR/sim_apps/{name}",
        source_dir,
        src_filter,
    )


# Bundled apps. Tally is already compiled through SimulatorTallyApp.c; these
# four are compiled directly from the same sources the device builds.
add_sources("calculator", "$PROJECT_DIR/apps/calculator", "+<*.cpp>")
add_sources("backgammon", "$PROJECT_DIR/apps/backgammon", "+<*.cpp>")
add_sources("chess", "$PROJECT_DIR/apps/chess", "+<*.cpp>")
add_sources("sudoku", "$PROJECT_DIR/apps/sudoku", "+<*.cpp>")
add_sources("poker", "$PROJECT_DIR/apps/poker", "+<*.cpp>")
add_sources("reading_stats", "$PROJECT_DIR/apps/reading-stats", "+<*.cpp>")

# App-side SDK helpers and the framework/font cuts referenced by those apps.
add_sources("runtime", "$PROJECT_DIR/sdk/runtime", "+<cp_app_support.cpp>")
add_sources("toybox", "$PROJECT_DIR/sdk/framework/toybox", "+<ToyboxFonts.cpp>")
add_sources(
    "toybox_fonts",
    "$PROJECT_DIR/sdk/framework/toybox/fonts",
    "+<toybox_10.cpp> +<toybox_20.cpp> +<toybox_30.cpp> "
    "+<calc_6_regular.cpp> +<calc_8_regular.cpp> +<calc_8_bold.cpp> "
    "+<calc_10_regular.cpp> +<calc_10_bold.cpp>",
)
