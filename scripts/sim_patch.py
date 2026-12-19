"""Patch the fetched CrossPoint simulator for the current firmware HAL.

The simulator package tracks CrossPoint develop, and this fork is built from a
newer commit than its last release.  These edits are intentionally local to
.pio/libdeps/<env>/simulator and are reapplied on every simulator build.

Run as a PlatformIO `pre:` script; see platformio.sim.ini.
"""

import pathlib

Import("env")  # noqa: F821 - SCons injects this


def _patch(path, old, new, marker):
    if not path.exists():
        raise SystemExit(f"[sim-patch] missing {path}")
    text = path.read_text()
    if marker in text:
        return
    if old not in text:
        raise SystemExit(f"[sim-patch] anchor not found in {path}: {old[:60]!r}")
    path.write_text(text.replace(old, new, 1))


def main(env):
    project = pathlib.Path(env.subst("$PROJECT_DIR"))
    libdeps_sim = pathlib.Path(env.subst("$PROJECT_LIBDEPS_DIR")) / env.subst("$PIOENV") / "simulator"
    sim = libdeps_sim / "src"
    sdk_board = project / "freeink-sdk/libs/hardware/BoardConfig/include/BoardConfig.h"

    # The simulator ships an older BoardConfig.  The firmware uses the current
    # profile shape (input.back/power, hasHorizontalKeys, image gray levels...).
    (sim / "BoardConfig.h").write_text(sdk_board.read_text())

    # The current BoardConfig calls these Arduino/gpio helpers; the older
    # simulator BoardConfig did not, so its shims do not define them.
    _patch(sim / "Arduino.h",
           "#define PROGMEM\n",
           "#ifndef HIGH\n#define HIGH 1\n#define LOW 0\n#define OUTPUT 1\n#define INPUT 0\n#endif\n"
           "inline void pinMode(int, int) {}\n"
           "inline void digitalWrite(int, int) {}\n\n"
           "#define PROGMEM\n",
           "inline void digitalWrite(int, int) {}")
    _patch(sim / "driver/gpio.h",
           "inline void gpio_hold_dis(gpio_num_t /*pin*/) {}",
           "inline void gpio_hold_dis(gpio_num_t /*pin*/) {}\n"
           "inline void gpio_hold_en(gpio_num_t /*pin*/) {}",
           "inline void gpio_hold_en")

    # HAL methods added by CrossPoint after the simulator's last update.
    _patch(sim / "HalDisplay.h",
           "  void controllerIdle() {}\n",
           "  void controllerIdle() {}\n"
           "  void refreshVcom() {}\n"
           "  void imageGrayLevels(uint8_t levels[4]) const { levels[0]=0; levels[1]=85; levels[2]=170; levels[3]=255; }\n",
           "void imageGrayLevels(uint8_t levels[4])")
    _patch(sim / "HalDisplay.h",
           "  void displayWindow(int x, int y, int w, int h);\n",
           "  void displayWindow(int x, int y, int w, int h);\n"
           "  void displayWindow(int x, int y, int w, int h, bool /*turnOffScreen*/) { displayWindow(x, y, w, h); }\n",
           "void displayWindow(int x, int y, int w, int h, bool")
    _patch(sim / "HalGPIO.h",
           "  bool verifyPowerButtonWakeup();",
           "  bool verifyPowerButtonWakeup(unsigned long = 0);\n"
           "  bool consumeTouchEdge() { return false; }",
           "bool consumeTouchEdge()")
    _patch(sim / "HalGPIO.cpp",
           "bool HalGPIO::verifyPowerButtonWakeup() { return true; }",
           "bool HalGPIO::verifyPowerButtonWakeup(unsigned long) { return true; }",
           "verifyPowerButtonWakeup(unsigned long)")
    _patch(sim / "HalClock.h",
           "#pragma once\n",
           "#pragma once\n#include <ctime>\n",
           "bool utcNow(time_t& out) const")
    _patch(sim / "HalClock.h",
           "class HalClock {",
           "class HalClock {\n public:\n  bool utcNow(time_t& out) const { out = time(nullptr); return true; }",
           "bool utcNow(time_t& out) const")

    # Features the simulator knows about but this firmware does not.
    _patch(sim / "HalFrontlight.cpp",
           "BoardConfig::isX4Pro() || BoardConfig::isMetalioEInk4Plus() ||",
           "BoardConfig::isX4Pro() ||",
           "return BoardConfig::isX4Pro() ||\n         ((BoardConfig::isEegoA4()")
    _patch(sim / "HalGPIO.cpp",
           "!BoardConfig::isMetalioEInk4() && !BoardConfig::isMetalioEInk4Plus()",
           "!BoardConfig::isMetalioEInk4()",
           "if (!BoardConfig::isMetalioEInk4())\n    return true;")
    _patch(sim / "HalGPIO.cpp",
           "(!BoardConfig::isMetalioEInk4() && !BoardConfig::isMetalioEInk4Plus())",
           "(!BoardConfig::isMetalioEInk4())",
           "if ((!BoardConfig::isMetalioEInk4()) ||")

    display = sim / "HalDisplay.cpp"
    text = display.read_text()
    for old in ('    case BoardConfig::DisplayController::Epdiy:\n      return "EPDiy";\n',
                '    case BoardConfig::DisplayController::Epdiy:\n      return "EPDIY";\n'):
        text = text.replace(old, "")
    display.write_text(text)

    # Keep the generated patched GfxRenderer.cpp path-independent so restored
    # simulator/web-preview object caches stay valid across checkout paths.
    _patch(
        libdeps_sim / "run_simulator.py",
        "    source = node.srcnode().get_abspath()\n",
        "    source = node.srcnode().get_abspath()\n"
        '    project_dir = os.path.abspath(lib_env.subst("$PROJECT_DIR"))\n'
        '    display_source = os.path.relpath(source, project_dir).replace("\\\\", "/")\n',
        "display_source = os.path.relpath",
    )
    _patch(
        libdeps_sim / "run_simulator.py",
        '    patched = [\'#include "SimScreenText.h"\\n\', \'#line 1 "%s"\\n\' % source.replace("\\\\", "/")]',
        '    patched = [\'#include "SimScreenText.h"\\n\', \'#line 1 "%s"\\n\' % display_source]',
        "% display_source]",
    )


main(env)
