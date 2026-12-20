# Building SD-card apps

This is the step-by-step guide for building, installing and creating standalone
CrossPoint SD-card apps. For the ABI contract, API reference, file format and
build/runtime rules, see [`docs/apps-sdk.md`](apps-sdk.md).

## Orientation

CrossPoint loads apps from `/Apps/*.bin` on the SD card; the firmware contains no
built-in app code (no built-in Calculator, Backgammon, Sudoku, Chess, Poker, Reading Stats, Tally or Toybox).

- **Built-in firmware features** are compiled into the firmware image with the
  rest of the reader.
- **Standalone SD-card apps** are native Xtensa `.bin` files built against the
  public App SDK. They are copied to `/Apps/` on the SD card and launched from
  **Home → APPS** without rebuilding or reflashing the firmware. The fork's
  Calculator, Backgammon, Sudoku, Chess, Poker, Reading Stats and Tally apps are standalone SD-card apps, and
  developers can build their own. `/Apps/` is the only app source; a missing or
  empty directory simply shows an empty Apps list.

This guide covers standalone SD-card apps only.

**Hardware support:** this fork supports only devices with PSRAM; the current
maintained target is the **Xteink X4 Pro**. Other upstream CrossPoint device
profiles are not supported or verified by this fork.

SD-card apps are trusted native code. They are not sandboxed, and only one app
runs at a time.

## Prerequisites and source setup

Clone the fork and initialize the submodules (the build uses headers from
`freeink-sdk/`):

```bash
git clone --recursive https://github.com/onurcancamci/crosspoint-extended.git
cd crosspoint-extended
# If the repository was cloned without --recursive:
git submodule update --init --recursive
```

You need:

- **Python 3** (used by the build scripts).
- **PlatformIO / pioarduino**, with the Xtensa ESP32-S3 toolchain installed.
  `scripts/build_app.py` finds `xtensa-esp32s3-elf-gcc`/`g++`/`readelf`/`objcopy`
  under PlatformIO packages or `PATH`, or honours `CROSSPOINT_XTENSA_GCC` (and
  `CROSSPOINT_XTENSA_GXX` for C++ sources) when those point to the toolchain
  binaries. If the toolchain is missing, install the PlatformIO packages (for
  example `pio pkg install`) or platforms; compiling an app does **not** require
  building or flashing the firmware.

Running an app on hardware requires a supported PSRAM device with the fork
firmware installed and a copy of the built `.bin` under `/Apps/`.

## Prebuilt cache workflow for app work

App work should compile only app translation units, never firmware translation
units. The prebuilt artifact cache (`firmwares/prebuilt/latest.json`) provides
the latest verified X4 Pro firmware binaries, native simulator build tree and
web-preview firmware objects/baseline built from `main`; the separate sccache
object cache accelerates C/C++ compiles. Both are described in
[`docs/build-cache.md`](build-cache.md). Aglio containers have an empty disk,
so restore the cache before building/testing in each new container.

### Prerequisites and restore

The checkout must be at a commit whose firmware inputs match `latest.json`.
Restore reads the same environment variables used by the other S3 scripts
(`AWS_BUCKET_NAME`, `AWS_USER_ID`, `AWS_USER_KEY`; optional
`AWS_REGION`/`AWS_DEFAULT_REGION` and `AWS_ENDPOINT_URL`/`S3_ENDPOINT_URL`) and
never prints them. If S3 credentials are unavailable or the network is down,
the command fails open with a concise notice and fallback instructions.

```bash
# Default profile: firmware binaries + simulator + web-preview objects/baseline
python3 scripts/prebuilt_cache.py download --profile all

# Or restore one component:
python3 scripts/prebuilt_cache.py download --profile simulator
python3 scripts/prebuilt_cache.py download --profile web-preview
python3 scripts/prebuilt_cache.py download --profile firmware
```

Profiles and restore locations (all ignored/build paths; tracked files are
never modified):

| Profile | Restores |
| --- | --- |
| `firmware` | `build/prebuilt/firmware/crosspoint-<version>-x4pro.bin`, `-full.bin`, `provenance.json` |
| `simulator` | `.pio/build/project.checksum`, `.pio/build/simulator_x4_pro/` (objects, `program`, marker), `.pio/libdeps/simulator_x4_pro/`, `.cache/.sconsign*.dblite`, and ignored generated headers under `src/*.generated.h` / `lib/I18n/` |
| `web-preview` | `web-preview/build/.build/obj/` firmware objects/meta, baseline `web-preview/emulator/`, and baseline app bins seeded into `build/apps/` |

The script validates schema, keys, sizes and SHA-256 checksums and writes
markers. A `firmware-key` mismatch refuses restore because the branch changed
firmware inputs; a `preview-key` mismatch refuses only web-preview. If only
`apps-key` differs (app source changes), firmware/simulator/web-preview
objects are still restored and the changed app is compiled and linked. Repeat
downloads are idempotent.

### Compile only the changed app

```bash
# Xtensa SD-card binary for the changed app only
python3 scripts/build_app.py apps/<name> --output build/apps/<name>.bin

# Native simulator: restored firmware objects stay up to date; SCons compiles
# only restored app translation units + link
pio run -e simulator_x4_pro

# Browser web preview: generate the compile database (no firmware compile),
# then compile only app objects and link against restored firmware objects
pio run -e simulator_x4_pro -t compiledb
source ~/emsdk/emsdk_env.sh
python3 web-preview/build/build.py --apps-dir build/apps
```

`build/apps/` is seeded with baseline bundled apps by the web-preview restore;
passing `--apps-dir build/apps` reuses the app you just rebuilt and does not
rebuild all bundled apps. Use `python3 scripts/build_apps.py --output-dir
build/apps` only when you need all app binaries. The build logs report what was
restored and each `[app]`/`[firmware]` object compiled; with a valid cache no
firmware translation unit compiles.

Run the native baseline with `.pio/build/simulator_x4_pro/program`. The
PlatformIO simulator build needs SDL2 on both platforms: macOS uses
`brew install sdl2` with Xcode Command Line Tools and needs no OpenSSL package
(CommonCrypto and host `curl` are used); Linux/WSL also needs OpenSSL headers,
e.g. `sudo apt install libsdl2-dev libssl-dev`. On macOS you can also build and
launch the native AppKit wrapper, which runs the same
`pio run -e simulator_x4_pro` build and shows build plus simulator/firmware logs
(`[SIM] SCREEN:` included) in one window:

```bash
scripts/build_macos_simulator_app.sh
open "build/macos/CrossPoint Simulator.app"
```

See [`macos/README.md`](../macos/README.md) for prerequisites, repo selection and
the manual macOS smoke test. CI runs on Linux, so macOS app verification is
manual.

For the browser preview, serve it with `python3 web-preview/serve.py 8099`, open
`http://127.0.0.1:8099/`, import the changed app from the **Import apps** panel
(or place its `.bin` under `/Apps/` in the virtual SD card), and capture a
screenshot for UI verification. The cache restore marker and web-preview
`preview-key` marker make incompatible object reuse impossible: changed headers
or `web-preview/build` inputs clear incompatible objects instead of mixing
stale ones.

### Fallback: full simulator/web-preview build

If `latest.json` is missing, the package is corrupt, S3 is unreachable, or the
branch changes firmware inputs (`firmware-key` mismatch), do **not** use stale
objects. Run the full build and report the fallback in the task summary:

```bash
pio run -e simulator_x4_pro
pio run -e simulator_x4_pro -t compiledb
source ~/emsdk/emsdk_env.sh
python3 web-preview/build/build.py
```

The last command builds all bundled SD-card apps into `build/apps` unless
`--apps-dir DIR` is passed. Firmware binaries are not required for app-only
work; if you explicitly need a firmware image, build it with
`pio run -e x4pro-gh_release` (or `pio run -e x4pro` for development).

### Cache troubleshooting

- **Missing credentials / network / S3 error:** `prebuilt_cache.py` prints a
  non-sensitive notice, fallback commands and exits nonzero; run the full build
  fallback above. Never print or echo S3 variables.
- **`firmware-key mismatch`:** the branch changed firmware-affecting inputs
  (`src/`, `lib/`, `sdk/`, config, etc.) relative to `latest.json`. Use the
  full fallback until a main workflow publishes a new package.
- **`preview-key mismatch`:** only `web-preview/build/` or other web-preview
  build inputs changed; simulator restore still works, but rebuild the web
  preview with the full fallback (or run `build.py --clean`).
- **Checksum/schema/key error:** the package or pointer is corrupt or unsafe;
  restore refuses to extract it and exits nonzero. Fall back to a full build.
- **Stale objects:** restored simulator/web-preview paths carry markers tied to
  the current keys. If firmware inputs change after restore, the simulator
  pre-build guard clears its build tree and `build.py` clears incompatible
  web-preview objects before compiling.

## Build and run an existing app

Start with the Tally example from the repository root:

```bash
python3 scripts/build_app.py apps/tally
```

This writes `apps/tally/build/tally.bin` and its build report
`apps/tally/build/tally.bin.sdk.json`. Copy the binary to the SD card:

```text
/Apps/tally.bin
```

Then open **Home → APPS** on the device and select **Tally**. It runs without
rebooting; Back exits to the Apps menu. Tally stores its count at
`/.crosspoint/apps/tally/state`.

Nightly releases also attach validated, metadata-named app assets
`<app>-abi<required_abi>-<app_version>.bin` (currently `tally-abi2-1.bin`,
`calculator-abi2-1.bin`, `backgammon-abi2-1.bin`, `chess-abi2-2.bin`,
`sudoku-abi2-1.bin`, `poker-abi2-1.bin` and `reading-stats-abi2-1.bin`). Copy a
release `.bin` into `/Apps/` the same way; the filename does not need to match
the app id. Nightly releases also attach `apps.json` for the built-in App Store
(**Home → APPS → App Store**); see [`docs/app-store.md`](app-store.md).

To choose the output path, pass `--output`:

```bash
python3 scripts/build_app.py apps/tally --output build/tally.bin
# writes build/tally.bin and build/tally.bin.sdk.json
```

Run `python3 scripts/build_app.py --help` for the remaining options
(`--keep-objects`, repeatable `--sdk-include` and `--sdk-source` for extra SDK
roots).

Build every app folder under `apps/` with sources:

```bash
python3 scripts/build_apps.py --output-dir build/apps
```

This writes `build/apps/tally.bin`, `build/apps/calculator.bin`,
`build/apps/backgammon.bin`, `build/apps/chess.bin`, `build/apps/sudoku.bin`,
`build/apps/poker.bin` and `build/apps/reading-stats.bin` (plus each app's `.sdk.json` report). Run `python3 scripts/build_apps.py --help` for
`--apps-dir` and the default output directory.

### Read the SDK report

Every build writes `<output>.sdk.json` next to the `.bin`. It records the app
name, output path, the exact runtime sources, SDK framework sources and font
cuts linked into the app, the selected components, and the `cp_*` host symbols
the app references. Use it to confirm that optional framework components or
font cuts were linked as expected and that the app only references public host
symbols. For a release-style check of all seven built apps, run
`python3 scripts/validate_release_apps.py --input-dir <dir>` on a directory such
as `build/apps` from `build_apps.py`; it validates metadata, size, selective
linkage and the host symbol allowlist, and `--output-dir <dir>` stages
metadata-named assets.

## Create a new app

Start from the Tally example:

```bash
cp -r apps/tally apps/myapp
rm -rf apps/myapp/build
```

Edit `apps/myapp/tally.c` (or rename it) and change its metadata to match your
app. A minimal source needs:

- `#include <crosspoint_apps/cp_app.h>` (and optionally
  `crosspoint_apps/cp_app_support.h` for helper shims).
- Exactly one `CP_APP_METADATA(id, name, version, abi)` declaration. For
  example:

  ```c
  CP_APP_METADATA("myapp", "My App", 1, CP_HOST_ABI_VERSION);
  ```

  The `id` must be a non-empty, null-terminated string of at most 31 characters
  using only `[A-Za-z0-9._-]`, and must not be `.` or `..`; it is used for the
  app's state folder `/.crosspoint/apps/<id>/`. The display `name` must be
  non-empty and fit in 47 characters. `required_abi` must not be newer than the
  device firmware's host ABI; use `CP_HOST_ABI_VERSION` when building for the
  current firmware.
- An `int cp_app_entry(void)` entry point. Returning exits the app;
  `cp_request_exit()`/`cp_exit_requested()` provide cooperative exit.

The default output name comes from the app directory, so build and install your
copy with:

```bash
python3 scripts/build_app.py apps/myapp
# writes apps/myapp/build/myapp.bin
```

Copy it to `/Apps/myapp.bin` and launch it from **Home → APPS**.

### SDK capabilities and optional components

The public API in `include/crosspoint_apps/cp_app.h` covers:

- Display drawing helpers and the panel-native 1-bit framebuffer
  (`cp_framebuffer*`, ABI v2), plus refresh control through `cp_display()`.
- Input snapshots with buttons, touch, swipe and `cp_input_swallow_touch()`,
  plus time helpers (`cp_millis`, `cp_uptime_us`, `cp_delay_ms`).
- Scoped storage under `/.crosspoint/apps/<id>/` with atomic writes on close,
  and ABI v2 unscoped absolute-path storage APIs.
- Explicit PSRAM/internal allocations (`cp_malloc_psram`,
  `cp_malloc_internal`, `cp_free`), with all app allocations released on exit.
  Automatic app allocation uses PSRAM only and never falls back to internal
  DRAM.
- Logging through `cp_log()` and lifecycle calls (`cp_request_exit`,
  `cp_exit_requested`).

Optional Toybox/FreeInkUI components and font cuts are available when the
`freeink-sdk` submodule is initialized. They are declared in
`sdk/framework/sdk_sources.json` and linked only when the app references their
symbols, so unused components and font cuts do not bloat the `.bin`; see
`examples/apps/toybox/` and [`docs/apps-sdk.md`](apps-sdk.md) for details.

Apps may call only exported `cp_*`/app-support runtime symbols. They must not
link firmware-private APIs or the firmware's libc; the build uses the
freestanding SDK runtime and fails on any unresolved symbol that is not app-local
or listed in `scripts/app_exports.txt`.

## Verify, debug and understand limits

### Build failures

- **Unresolved or private symbols:** the build fails with the disallowed symbol
  names. Use only declarations from `cp_app.h`/`cp_app_support.h` and the SDK
  runtime; do not include firmware-private headers or call firmware internals.
- **Toolchain lookup errors:** install the PlatformIO Xtensa packages or set
  `CROSSPOINT_XTENSA_GCC` (and `CROSSPOINT_XTENSA_GXX` for C++) to the
  toolchain compilers, with `readelf`/`objcopy` available as well.
- **Check the SDK report:** `<output>.sdk.json` shows the runtime sources,
  framework sources, font cuts and host symbols actually pulled into the app.
  Missing metadata or an invalid ELF is rejected by the build before output is
  accepted.

### Launch failures

At launch the device validates the `.bin` and its `.crosspoint_app` metadata.
Invalid ELF or metadata, a `required_abi` newer than the installed firmware, a
missing host symbol, unsupported/invalid relocations, or allocation failure
produce an error screen with the reason; dismissing it returns to the Apps menu
without rebooting.

### Runtime logs and faults

Use `cp_log()` (or the `cpapp::log*` helpers) for app logs and read them with
the normal serial monitor, for example `python3 scripts/debugging_monitor.py` or
`pio device monitor`. If a running app faults, the device resets to a safe
screen (Apps/Home or the crash report) with SD state intact instead of wedging
the reader.

### Limits

- The app file limit is **4 MiB**.
- App loading and automatic app allocations use PSRAM only. Executable sections
  are mapped from page-aligned PSRAM onto the X4 Pro instruction bus through the
  cache MMU; data, read-only sections and the ELF read buffer also use PSRAM.
  Internal DRAM is not used as an app-loading fallback, so launch fails cleanly
  on PSRAM allocation failure.
- One app runs at a time; apps are trusted native code and are not sandboxed.
- The native simulator and browser preview cannot execute arbitrary Xtensa
  `.bin` files. They compile the bundled `apps/tally`, `apps/calculator`,
  `apps/backgammon`, `apps/chess`, `apps/sudoku`, `apps/poker` and
  `apps/reading-stats` sources for
  the host/wasm target and run the
  matching app when its `.bin` is opened from `/Apps/`. Apps not bundled with
  the simulator still show an unsupported-platform error screen. The web
  preview's **Import apps** panel lists the built app binaries packaged with the
  preview and copies the selected `.bin` into `/Apps/` on its virtual SD card.

### Sharing apps

Copy the built `.bin` (or a metadata-named release asset) to `/Apps/` on
another supported device; the filename does not need to match the app id. It is
relocatable Xtensa code: symbol names and relocations are resolved against the
firmware's export table at launch, so firmware rebuilds that preserve the app
ABI do not break it. It remains tied to the public SDK and host ABI, so an app
built for a newer ABI requires a newer firmware. Apps are not signed or
sandboxed and do not run on other architectures.

## Next steps

- [`docs/apps-sdk.md`](apps-sdk.md) — complete ABI, API and file-format
  reference.
- [`include/crosspoint_apps/cp_app.h`](../include/crosspoint_apps/cp_app.h) —
  public declarations and constants.
- [`apps/README.md`](../apps/README.md) — app folders and build commands.
- Working examples: [`apps/tally/`](../apps/tally/README.md),
  [`apps/backgammon/`](../apps/backgammon/README.md),
  [`apps/chess/`](../apps/chess/README.md),
  [`apps/poker/`](../apps/poker/README.md),
  [`apps/reading-stats/`](../apps/reading-stats/README.md),
  [`examples/apps/smoke/`](../examples/apps/smoke/README.md) and
  [`examples/apps/toybox/`](../examples/apps/toybox/README.md).
