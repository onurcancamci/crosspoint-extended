# macOS Simulator App

`CrossPoint Simulator` is a small native AppKit scaffold for running the
existing SDL2 `simulator_x4_pro` on macOS. It builds the normal PlatformIO
simulator environment, launches the separate interactive SDL window, and
streams build and simulator/firmware output (including `[SIM] SCREEN:` lines)
into one log pane. It is a local development launcher only: no sandbox,
notarization or distribution packaging.

CI runs on Linux, so building and smoke-testing the macOS app is manual.

## Prerequisites

1. Xcode Command Line Tools (provides `swiftc`, `codesign`, `plutil`):

   ```sh
   xcode-select --install
   ```

2. SDL2 from Homebrew:

   ```sh
   brew install sdl2
   ```

3. PlatformIO/pioarduino set up as described in
   [Getting Started](../docs/contributing/getting-started.md). Using the
   repository-local virtual environment (`python3 -m venv .venv ...`) is
   recommended because the app checks `<repo>/.venv/bin/pio` before Homebrew
   and `PATH`.

macOS does not need OpenSSL: the simulator uses CommonCrypto for MD5 and host
`curl` for HTTP. The PlatformIO environment adds the macOS SDK libc++
availability override and Apple clang's narrowing flag automatically.

## Build the app

From the repository root:

```sh
scripts/build_macos_simulator_app.sh
```

This compiles `macos/*.swift` with `swiftc`, writes `Info.plist` into the
bundle, ad-hoc signs it, and outputs:

```text
build/macos/CrossPoint Simulator.app
```

On non-macOS hosts the script exits nonzero with a macOS-only message. To
rebuild after pulling changes, run the script again.

## Run the app

Double-click `build/macos/CrossPoint Simulator.app` in Finder or run:

```sh
open "build/macos/CrossPoint Simulator.app"
```

The app finds the repository in this order:

1. `CROSSPOINT_ROOT` environment variable.
2. The last repository chosen in the app (saved in `UserDefaults`).
3. Walking up from the app bundle location looking for `platformio.sim.ini`
   (so the built app under `build/macos/` normally finds the repo itself).
4. A folder picker; the chosen folder is saved for next time. Folders without
   `platformio.sim.ini` are rejected.

To select a different checkout, click **Choose Repo…**. `pio` is resolved from
`CROSSPOINT_PIO`, `<repo>/.venv/bin/pio`, `/opt/homebrew/bin/pio`,
`/usr/local/bin/pio`, then `PATH`. Child processes run from the repository root
with Homebrew's `/opt/homebrew/bin` and `/usr/local/bin` in `PATH`.

In the window:

- **Build & Run** runs `<pio> run -e simulator_x4_pro`, streams combined build
  output, and on success launches `.pio/build/simulator_x4_pro/program` in a
  separate SDL window with `CROSSPOINT_SIM_SCREEN_TEXT=1` unless you already set
  it. Firmware logs and `[SIM] SCREEN:` lines stream into the log pane.
- **Stop** cancels an in-progress build or terminates the simulator.
- **Clear Log** clears the log pane.
- The status label shows build progress, failures, and simulator exit
  code/signal. The app stays open after the simulator exits.

The SDL window remains interactive exactly as when the simulator is launched
from a terminal. Quitting the app while a build or simulator is running stops
the child process before quitting.

## Manual macOS verification

Run this smoke check on a Mac before relying on the scaffold:

1. `brew install sdl2`, activate or create `.venv`/PlatformIO per
   [Getting Started](../docs/contributing/getting-started.md), and run
   `scripts/build_macos_simulator_app.sh`.
2. `open "build/macos/CrossPoint Simulator.app"`; confirm the title is
   `CrossPoint Simulator` and the repository is auto-detected (or select it
   once with **Choose Repo…**).
3. Click **Build & Run**. Confirm the build streams live, the SDL simulator
   window opens, and the log pane shows firmware log lines plus `[SIM] SCREEN:`
   lines. Interact with the SDL window using keyboard/mouse.
4. Click **Stop**; confirm the status reports the simulator's exit code/signal
   and `pgrep -fl '/simulator_x4_pro/program'` shows no remaining process. Click
   **Build & Run** again without restarting the app.
5. Click **Build & Run** once more and quit the app while the simulator is
   running; confirm no simulator `program` process remains.
6. Verify failure paths: a failed build (or missing `pio` / missing simulator
   binary) shows a clear status/log error and does not launch a stale binary.
