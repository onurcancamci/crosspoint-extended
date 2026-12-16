# CrossPoint App SDK — SD-card native apps

CrossPoint can load small native applications from `/Apps/*.bin` on the SD
card and launch them from **Home → APPS** without rebooting, rebuilding, or
updating the firmware. Apps are relocatable 32-bit Xtensa ELF files built
against the C ABI in `include/crosspoint_apps/cp_app.h`.

## Quick start

```bash
python3 scripts/build_app.py apps/tally
# → apps/tally/build/tally.bin
```

Copy the `.bin` to `/Apps/tally.bin` on the device SD card, then open
**Home → APPS**. Built-in Calculator, Sudoku and Chess stay first in the list;
SD apps follow in case-insensitive name order. Selecting an SD app loads it
into RAM and runs it in place; Back exits to the Apps menu.

See `apps/tally/README.md` for the hello-world app, its controls and
persisted state path (`/.crosspoint/apps/tally/state`).

## App folders and building

- `apps/tally/` — runnable Tally counter app (C source + README).
- `apps/calculator/`, `apps/chess/`, `apps/sudoku/` — documentation/placeholder
  folders for the built-in apps. The built-in implementations stay in
  `src/activities/`; these folders are reserved for future external app sources.
- `apps/README.md` — app folder overview and build commands.

Build one app with `python3 scripts/build_app.py apps/<name>` or all apps with
sources with `python3 scripts/build_apps.py --output-dir build/apps`. The build
uses the PlatformIO Xtensa toolchain; run `pio pkg install` or a firmware build
once if the toolchain is not installed yet. The nightly release workflow builds
the apps in `apps/` and attaches their `.bin` files alongside the firmware
images.

## Application model

- One app runs at a time; the firmware remains responsible for display
  refresh timing, input polling and storage locking.
- Apps are trusted native code. There is no sandbox, preemptive multitasking
  or app-to-app linking.
- Apps call the host only through exported `cp_*` C symbols. They do not link
  firmware-private symbols or the firmware's libc; `scripts/build_app.py`
  links a tiny freestanding memory/string runtime into the app.
- Persisted app data lives under `/.crosspoint/apps/<app-id>/` through the
  host storage API. Write handles commit atomically when closed, and every
  allocation is released when the app exits.
- The app runs on its own worker task while the main loop keeps handling global
  controls. Home exits the app to Home; the top-edge down-swipe opens the
  control center over the paused app and resumes it when closed. Input edges are
  latched by the main loop, so apps do not call the input manager update
  themselves.

## File format and loading

The `.bin` file is a standard ELF32 little-endian, `EM_XTENSA`, `ET_REL`
relocatable object. `scripts/build_app.py` compiles sources with the pinned
PlatformIO Xtensa toolchain using `-mlongcalls -ffreestanding -fno-common`
and links them with `ld -r`.

- `cp_app_entry` (`int cp_app_entry(void)`) is the entry point. Returning exits
  the app; `cp_request_exit()` asks the app loop to stop and `cp_exit_requested()`
  reports the request.
- The `.crosspoint_app` section carries a fixed-size `cp_app_metadata_t`
  (`CP_APP_METADATA(...)`): id, display name, app version and required host ABI.
  The Apps scanner reads only this metadata before a launch; invalid files stay
  listed by file name and show a clear rejection message when opened.
- Allocated sections are placed contiguously: executable sections into internal
  executable RAM (the X4 Pro does not enable XIP from PSRAM), other allocated
  sections into PSRAM when available. `.bss` is zeroed.
- The loader resolves undefined symbols by name from the firmware's
  build-generated export table (`scripts/app_exports.txt` →
  `src/activities/apps/AppHostExports.generated.h`), applies `R_XTENSA_32` and
  `R_XTENSA_SLOT0_OP` relocations (L32R, CALL, J, compare/register branches),
  skips assembler-resolved local narrow branches, and rejects unknown
  relocation types or missing symbols with a readable error.
- The firmware checks `cp_app_metadata.required_abi` against
  `cp_host_abi_version` and rejects apps built for a newer host ABI.

Because apps contain symbol names and relocations rather than firmware
addresses, rebuilding firmware with moved symbols does not break an unchanged
app file: the new export table supplies the new addresses at launch.

## ABI stability

`cp_host_abi_version` is a top-level exported data value. ABI version 1 is
covered by these rules:

1. Every API crossing the boundary uses fixed-width C types and a C ABI. Structs
   carry a size field where expanded; append-only field additions are allowed.
2. Once released, existing symbol names, signatures and meanings are never
   removed, renamed or changed. Breaking changes add a `cp_v2_*` symbol or a new
   host ABI version while older symbols remain available.
3. Firmware internal refactors are free to change as long as the exported
   symbol set and this contract do not change.
4. Apps may not depend on firmware-private symbols, firmware libc, C++ types,
   STL, exceptions or RTTI.

## API summary

All declarations and constants are in `include/crosspoint_apps/cp_app.h`.

| Area | Functions / values |
| --- | --- |
| Identity / lifecycle | `cp_host_abi_version`, `cp_request_exit`, `cp_exit_requested` |
| Display | `cp_screen_width`, `cp_screen_height`, `cp_clear_screen`, `cp_draw_pixel`, `cp_draw_rect`, `cp_fill_rect`, `cp_font_height`, `cp_measure_text`, `cp_draw_text`, `cp_draw_text_centered`, `cp_display` |
| Input / time | `cp_input_poll`, `cp_delay_ms`, `cp_millis`, `cp_uptime_us` |
| Storage | `cp_storage_open`, `cp_storage_read`, `cp_storage_write`, `cp_storage_seek`, `cp_storage_size`, `cp_storage_close`, `cp_storage_delete` |
| Memory | `cp_malloc_psram`, `cp_malloc_internal`, `cp_free` |
| Logging | `cp_log` |

`cp_input_poll` fills a caller-initialised `cp_input_snapshot_t` with pressed /
released / held button bitmasks and touch coordinates / flags for that frame.
Call it once per app loop; the host updates the input snapshot and feeds the
task watchdog. Display colour is `0` for black, non-zero for white; refresh
modes are `CP_REFRESH_FULL`, `CP_REFRESH_HALF` and `CP_REFRESH_FAST`.

## Author workflow

1. Add an app directory under `apps/<name>/` with C/C++ source using
   only `crosspoint_apps/cp_app.h` and one `CP_APP_METADATA(...)` declaration.
2. Build with `python3 scripts/build_app.py apps/<name>` (or build every app
   with `python3 scripts/build_apps.py`).
3. Copy the output `.bin` to `/Apps/<name>.bin` on the SD card. Nightly
   releases attach the built apps as release assets as well.
4. Launch from **Home → APPS**. Invalid ELF files, unsupported ABI versions,
   missing host symbols and unsupported relocations produce an error screen and
   return to the Apps menu without rebooting.

## Limits and failure behaviour

- App file size is capped at 512 KiB; executable code must fit in internal
  executable RAM, with data/rodata in PSRAM when present.
- The Linux simulator and browser preview cannot execute Xtensa app ELFs. They
  compile the bundled `apps/tally` source for the host/wasm target and run it
  when `/Apps/tally.bin` (matching app id `tally`) is opened; other SD apps show
  an unsupported-platform error screen instead of crashing.
- If a running app faults, the device resets and the firmware uses the retained
  run marker to return to a safe screen (Home/Apps or the crash report) with SD
  state intact; an interrupted run does not wedge the reader.
- The firmware export table is generated from `scripts/app_exports.txt` by
  `scripts/gen_app_exports.py`, a PlatformIO pre-build script. Add new public
  API symbols to both the header and this manifest so builds fail fast if an
  exported function is removed.
- Host tests for ELF validation, relocations and the unchanged-`tally.bin`
  symbol-shift compatibility live in `test/app_runtime/`.
