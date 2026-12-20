# CrossPoint App SDK — SD-card native apps

CrossPoint can load small native applications from `/Apps/*.bin` on the SD
card and launch them from **Home → APPS** without rebooting, rebuilding, or
updating the firmware. Apps are relocatable 32-bit Xtensa ELF files built
against the C ABI in `include/crosspoint_apps/cp_app.h`.

## Quick start

For the end-to-end walkthrough — cloning and toolchain setup, building and
installing Tally, creating a new app, and diagnosing build or launch failures —
see [`docs/building-apps.md`](building-apps.md). This document is the ABI, API
and file-format reference.

Copy the `.bin` to `/Apps/tally.bin` on the device SD card, then open
**Home → APPS**. SD apps (Calculator from `apps/calculator/`, Backgammon from
`apps/backgammon/`, Chess from `apps/chess/`, Sudoku from `apps/sudoku/`, Poker
from `apps/poker/` and Tally) appear in case-insensitive name order. Selecting
an SD app loads it into RAM and runs it in place; Back exits to the Apps menu.
`/Apps/` is the only app source: the firmware contains no built-in Calculator,
Backgammon, Chess, Sudoku, Poker, Tally or Toybox code, and an empty or missing
`/Apps/` directory simply shows an empty
Apps list.

See `apps/tally/README.md` for the hello-world app, its controls and
persisted state path (`/.crosspoint/apps/tally/state`).

## App folders and building

- `apps/tally/` — runnable Tally counter app (C source + README).
- `examples/apps/tally/` — same Tally source exposed at the SDK examples path.
- `examples/apps/smoke/` — C++ smoke app used by host tests: std::string/vector,
  new/delete, snprintf floats, sin/cos, an SDK framework component, the small
  font cut and FreeInkUI's `defaultThemeTokens()`.
- `examples/apps/toybox/` — Toybox framework sample: builds a Toybox
  `Frame`/`Screen` over `cp_framebuffer()` with FreeInkUI `DisplayTarget` and
  only the `toybox_20`/`toybox_30` generated `BitmapFont` cuts plus
  `ToyboxFonts.cpp`/`ToyboxSeed.cpp`; used by host tests and the
  payload-selectivity check.
- `apps/backgammon/` — runnable Backgammon SD-card app (`BackgammonCore`,
  `BackgammonAI`, `BackgammonApp`), landscape native `DisplayTarget` with the
  `toybox_10`/`toybox_20`/`toybox_30` cuts; saves under
  `/.crosspoint/apps/backgammon/`. Build it with
  `python3 scripts/build_app.py apps/backgammon` →
  `apps/backgammon/build/backgammon.bin`.
- `apps/chess/` — runnable Chess SD-card app (`ChessCore`, `ChessEngine`,
  `ChessPieces`, `ChessScreens`, `ChessApp`), saves under
  `/.crosspoint/apps/chess/`. Build it with
  `python3 scripts/build_app.py apps/chess` → `apps/chess/build/chess.bin`.
- `apps/calculator/` — runnable Calculator SD-card app (engine, editor, layout,
  screens and entrypoint), using FreeInkUI's `DisplayTarget` and the five
  generated `calc_*` app `BitmapFont` cuts; saves under
  `/.crosspoint/apps/calculator/`. Build it with
  `python3 scripts/build_app.py apps/calculator` →
  `apps/calculator/build/calculator.bin`.
- `apps/sudoku/` — runnable Sudoku SD-card app (`SudokuCore`, `SudokuGame`,
  `SudokuFlow`, `SudokuScreens`, `SudokuApp`), using the Toybox framework and
  `toybox_10`/`toybox_20`/`toybox_30` cuts; saves under
  `/.crosspoint/apps/sudoku/`. Build it with
  `python3 scripts/build_app.py apps/sudoku` → `apps/sudoku/build/sudoku.bin`.
- `apps/poker/` — runnable Texas Hold'em Poker SD-card app (`PokerCore`,
  `PokerTournament`, `PokerAi`, `PokerScreens`, `PokerApp`), using the Toybox
  framework and `toybox_10`/`toybox_20`/`toybox_30` cuts; saves under
  `/.crosspoint/apps/poker/`. Build it with
  `python3 scripts/build_app.py apps/poker` → `apps/poker/build/poker.bin`.
- `apps/README.md` — app folder overview and build commands.

Build one app with `python3 scripts/build_app.py apps/<name>` or all apps with
sources with `python3 scripts/build_apps.py --output-dir build/apps`. The build
uses the PlatformIO Xtensa toolchain; run `pio pkg install` or a firmware build
once if the toolchain is not installed yet. The nightly release workflow builds
all six apps in `apps/` (`tally`, `calculator`, `backgammon`, `chess`,
`sudoku`, `poker`), validates
them, and attaches metadata-named `.bin` assets alongside the firmware images;
see [Release assets and app-only distribution](#release-assets-and-app-only-distribution).

### Build and runtime rules

- App sources are compiled as C11 or C++20 with `-ffreestanding`, `-fno-builtin`,
  `-fno-exceptions`, `-fno-rtti`, `-fno-threadsafe-statics`, `-fno-common`,
  `-fno-jump-tables`, `-fno-stack-protector` and `-mlongcalls`. The final ELF
  is linked with `ld -r`; only compiler support helpers from the toolchain's
  `libgcc` archive (soft-float and 64-bit division) are pulled in, and
  non-loadable debug/unwind/vendor sections from archive members are stripped
  after the link. No firmware libc, libm, libstdc++ or firmware-private symbol
  is linked.
- Default SDK include roots are `include/`, `sdk/runtime/include/`,
  `sdk/framework/include/`, `sdk/framework/toybox/`,
  `freeink-sdk/libs/ui/FreeInkUI/include/` and
  `freeink-sdk/libs/assets/Icons/include/` (for `Icon.h` used by
  `FreeInkUIIcon.h`/`ToyboxIcons.h`). Add more with repeatable
  `--sdk-include DIR` and `--sdk-source DIR` options.
  A source root containing `sdk_sources.json` participates in selective
  framework/font-cut linking; a plain source root is compiled in full.
- `sdk/runtime/` is always included and provides:
  - `operator new`/`delete` (including nothrow and aligned forms) backed by
    `cp_malloc_psram` and `cp_free` only; internal DRAM is never used as a
    fallback, and nothrow allocation returns null on failure.
  - minimal in-tree C++ headers (`string`, `vector`, `algorithm`, `limits`,
    `memory`, `utility`, `atomic`, `new`, `type_traits`, `initializer_list`)
    and C wrappers (`cstring`, `cstdio`, `cstdlib`, `cmath`, `cstdint`,
    `cstddef`, `cctype`, `climits`, `cfloat`, `cstdarg`).
  - freestanding C string/memory helpers, `strtol`/`strtoul`/`strtoll`/
    `strtoull`/`strtod`, `sscanf`, `snprintf` (integer and exact binary-double
    decimal formatting) and double math used by the calculator/framework.
  - app-side helper shims in `include/crosspoint_apps/cp_app_support.h`
    (`cpapp::log*` → `cp_log`, `cpapp::millis/uptimeUs` → `cp_millis`/
    `cp_uptime_us`, `cpapp::convertInput`/`pollInput` snapshot conversion and
    `cpapp::present*` → `cp_display` with an app-side paint clock timestamped
    from `cp_millis()`).
- Optional SDK framework sources and font cuts are declared in
  `sdk/framework/sdk_sources.json` (name, kind `framework`/`font_cut`, source
  path, and the symbols or C++ symbol prefix it provides). `scripts/build_app.py`
  compiles the app and runtime first, scans undefined symbols, and compiles only
  matching components, repeating transitively. It never links an
  all-fonts/all-framework registry object: an app that references only one
  framework component and one font cut pulls in exactly those plus their
  transitive dependencies. A final symbol check fails the build if an
  unselected manifest component leaked symbols into the ELF.
- Each build writes `<output>.sdk.json` and prints the exact list of runtime
  sources, SDK framework sources and font cuts linked into that app (plus the
  host symbols it references). The app's undefined symbols are checked against
  `scripts/app_exports.txt`; any reference outside the app and the export list
  fails the build instead of producing an unloadable ELF.
- Host runtime tests live in `test/app_sdk/`: formatting/math are compared
  against the host libc/libm on representative cases, the C++ headers/runtime
  are exercised under the freestanding flags, helper shims are tested with a
  fake host, and the build test verifies tally/smoke ET_REL output, SDK report
  selectivity and rejection of private firmware symbol references.

## Application model

- One app runs at a time; the firmware remains responsible for display
  refresh timing, input polling and storage locking.
- Apps are trusted native code. There is no sandbox, preemptive multitasking
  or app-to-app linking.
- Apps call the host only through exported `cp_*` C symbols. They do not link
  firmware-private symbols or the firmware's libc; `scripts/build_app.py`
  links the freestanding SDK runtime (C string/stdio/math plus C++ allocation
  and header support) into the app.
- Persisted app data can live under `/.crosspoint/apps/<app-id>/` through the
  scoped storage API, or anywhere on the SD card through the ABI v2 absolute
  path APIs. Write handles commit atomically when closed, and every allocation
  is released when the app exits.
- The app runs on its own worker task while the main loop keeps handling global
  controls. Home exits the app to Home; the top-edge down-swipe opens the
  control center over the paused app and resumes it when closed. Input edges are
  latched by the main loop, so apps do not call the input manager update
  themselves.

## File format and loading

The `.bin` file is a standard ELF32 little-endian, `EM_XTENSA`, `ET_REL`
relocatable object. `scripts/build_app.py` compiles sources with the pinned
PlatformIO Xtensa toolchain using the freestanding C++20/C11 flags above and
links them with `ld -r`; the metadata section and undefined-symbol checks are
validated before the build succeeds.

- `cp_app_entry` (`int cp_app_entry(void)`) is the entry point. Returning exits
  the app; `cp_request_exit()` asks the app loop to stop and `cp_exit_requested()`
  reports the request.
- The `.crosspoint_app` section carries a fixed-size `cp_app_metadata_t`
  (`CP_APP_METADATA(...)`): id, display name, app version and required host ABI.
  The Apps scanner reads only the ELF header, section table, section-name table
  and this metadata through bounded random-access reads, without loading the
  whole file; invalid files stay listed by file name and show a clear rejection
  message when opened.
- All allocated sections are placed contiguously in PSRAM. Executable sections
  use a page-aligned PSRAM block mapped on the ESP32-S3 instruction bus through
  the cache MMU; data, read-only and metadata sections use the PSRAM data
  mapping. `.bss` is zeroed. `.init_array` constructors emitted by C++ app code
  are relocated and run in order before `cp_app_entry`.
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

`cp_host_abi_version` is a top-level exported data value. ABI version 2 keeps
every ABI v1 symbol and layout intact and adds only new symbols and appended
struct fields. ABI v1 apps continue to load on an ABI v2 host. These rules
apply:

1. Every API crossing the boundary uses fixed-width C types and a C ABI. Structs
   carry a size field where expanded; append-only field additions are allowed.
2. Once released, existing symbol names, signatures and meanings are never
   removed, renamed or changed. Breaking changes add a `cp_v2_*` symbol or a new
   host ABI version while older symbols remain available.
3. Firmware internal refactors are free to change as long as the exported
   symbol set and this contract do not change.
4. Apps may not depend on firmware-private symbols or firmware libc, and no
   C++ types, STL objects, exceptions or RTTI may cross the host ABI boundary.
   App-internal C++20/STL-style code is supported through the in-tree
   `sdk/runtime/` headers and runtime described above.

## API summary

All declarations and constants are in `include/crosspoint_apps/cp_app.h`.

| Area | Functions / values |
| --- | --- |
| Identity / lifecycle | `cp_host_abi_version`, `cp_request_exit`, `cp_exit_requested` |
| Display | `cp_screen_width`, `cp_screen_height`, `cp_clear_screen`, `cp_draw_pixel`, `cp_draw_rect`, `cp_fill_rect`, `cp_font_height`, `cp_measure_text`, `cp_draw_text`, `cp_draw_text_centered`, `cp_display` |
| Framebuffer (v2) | `cp_framebuffer`, `cp_framebuffer_width`, `cp_framebuffer_height`, `cp_framebuffer_stride` |
| Input / time | `cp_input_poll`, `cp_input_swallow_touch` (v2), `cp_delay_ms`, `cp_millis`, `cp_uptime_us` |
| Scoped storage | `cp_storage_open`, `cp_storage_read`, `cp_storage_write`, `cp_storage_seek`, `cp_storage_size`, `cp_storage_close`, `cp_storage_delete` |
| Unscoped storage (v2) | `cp_storage_open_path`, `cp_storage_delete_path`, `cp_storage_mkdir` |
| Memory | `cp_malloc_psram`, `cp_malloc_internal`, `cp_free` |
| Logging | `cp_log` |

`cp_input_poll` fills a caller-initialised `cp_input_snapshot_t` with pressed /
released / held button bitmasks, touch coordinates / flags and, in ABI v2,
`touch_held`, `swipe_dir` (`CP_SWIPE_*`) and swipe start coordinates for that
frame. Set `snapshot.struct_size` to `sizeof(cp_input_snapshot_t)`; ABI v1
callers passing the 32-byte v1 size still receive only the v1 prefix, because
the host clamps every copy to `struct_size`. Call it once per app loop; the
host updates the input snapshot and feeds the task watchdog.
`cp_input_swallow_touch()` suppresses the rest of the current touch contact
(hold and release) so the finger lift cannot also become a tap. Display colour
is `0` for black, non-zero for white; refresh modes are `CP_REFRESH_FULL`,
`CP_REFRESH_HALF` and `CP_REFRESH_FAST`.

### Framebuffer contract (ABI v2)

`cp_framebuffer()` returns the panel-native 1-bit framebuffer, valid for the
whole app run and never moved while the app is active. It is the panel's native
portrait geometry (`cp_framebuffer_width()` × `cp_framebuffer_height()`, 480 ×
800 on the X4 Pro), packed MSB-first within each byte with
`cp_framebuffer_stride()` bytes per row (60 on the X4 Pro). A set bit is white;
a clear bit is black. Apps may edit these bytes directly, but must not draw via
`cp_*` helpers or call `cp_display()` at the same time as editing. Refresh is
still host-controlled: call `cp_display()` after writing the framebuffer, and
do not assume DMA/panel timing beyond that call.

### Storage contract (ABI v1 scoped and ABI v2 unscoped)

- The original `cp_storage_*` calls keep their ABI v1 behavior: `name` is a
  single file name under `/.crosspoint/apps/<app-id>/`. Write handles commit
  atomically via a temporary file + replace when closed.
- `cp_storage_open_path(path, mode)` accepts any absolute SD path beginning with
  `/` (no empty, `.` or `..` segments, no trailing slash, under 200 bytes
  including the NUL). No app-id prefix is enforced. Read handles open directly;
  write handles create missing parent directories and write to `<path>.tmp`,
  committing atomically via temp + replace on `cp_storage_close()`.
- `cp_storage_delete_path(path)` removes the file and any stale `<path>.tmp`.
- `cp_storage_mkdir(path)` creates the directory and any missing parents.
- An app exit closes all handles; unclosed writes are discarded rather than
  committed. All allocations are freed by the host on exit even if the app
  forgot to call `cp_free()`.

## Toybox app SDK framework

`sdk/framework/toybox/` vendors the full CrossPlay Toybox framework as app SDK
source only (MIT; font license notices in `sdk/framework/toybox/licenses/`). It
is compiled into apps, never into the firmware, and exports no host ABI symbols.

- The framework target is FreeInkUI's `DisplayTarget` over the app's native 1-bit
  framebuffer (`cp_framebuffer()`, `cp_framebuffer_width()/height()/stride()`),
  with generated FreeInkUI `BitmapFont` cuts instead of `GfxRenderer`/
  `GfxRendererTarget`/`EpdFont`/`UITheme`.
  `toybox::Frame`/`toybox::Screen`, `themeTokens()`, `headerBand()`,
  `absoluteChrome()`, hit-testing via `toybox::Interactions`, and the
  screen-builder API match the framework used by Sudoku/Chess. Screen builders
  remain freestanding and host-testable against a fake `DrawTarget`.
- `PaintClock.h` and `RevealedInteractions.h` are vendored and adapted for apps;
  `cpapp::present()` calls `paintclock::notePainted()` after each successful
  `cp_display()` (`sdk/runtime/cp_app_support.cpp`), so taps route only after the
  panel has revealed the table they were built with.
- Font cuts are separate headers/sources under `sdk/framework/toybox/fonts/` and
  separate `sdk_sources.json` entries: Toybox UI cuts (`toybox_10/14/20/30/44/64`,
  `instrument_10/13/24`, `reading_serif_11/14`, `reading_serif_bold_12/16/18`)
  and the five fork calculator cuts (`calc_6_regular`, `calc_8_regular`,
  `calc_8_bold`, `calc_10_regular`, `calc_10_bold`). Each header exposes an
  app-ready BitmapFont (`toybox::fonts::kToybox30`, etc.) and the matching
  `.cpp` defines it. Referencing a cut links only that cut; there is no
  all-fonts registry object. Headers are generated offline by
  `scripts/gen_toybox_fonts.py` from the committed 1-bit cuts, so app builds need
  no TTF/font tools; CrossPlay's separate `calc_jersey_*` cuts are excluded.
- Bind only the font slots a screen uses, e.g.
  `target.setFont(fui::FONT_SLOT_TITLE, toybox::fonts::kToybox30);` or
  `toybox::applyFaces(target, toybox::Faces{&kToybox20, &kToybox20, &kToybox30})`.
  Optional components are also per-source manifest entries (`ToyboxFonts.cpp`,
  `ToyboxKeyboard.cpp`, `ToyboxSeed.cpp`); headers such as `ToyboxIcons.h`,
  `ToyboxInk.h`, `ToyboxWrappedText.h` and `Toybox.h` are include-driven.
- `<output>.sdk.json` records the exact `framework_sources` and `font_cuts`
  linked into each app. The build fails if an unselected manifest component or
  cut leaks symbols into the ELF; host tests in `test/app_sdk/` cover both the
  Toybox screen builders/font cuts against a fake `DrawTarget` and the sample
  app's selective ELF contents.

## Author workflow

Follow [`docs/building-apps.md`](building-apps.md) for onboarding, creating,
building and installing an app, and troubleshooting build or launch errors.
Nightly releases attach metadata-named app assets as described in
[Release assets and app-only distribution](#release-assets-and-app-only-distribution).
Keep this file as the reference for metadata, APIs, file format, ABI rules and
limits.

When adding a new optional framework component or font cut, add a separate
source file and symbol list to `sdk/framework/sdk_sources.json` instead of a
monolithic registry object, so apps only link what they reference.

## Release assets and app-only distribution

The X4 Pro firmware image contains the app loader/runtime but no built-in
Calculator, Backgammon, Chess, Sudoku, Poker or Tally activities and no built-in Toybox
framework.
App code and UI live only in the SD-card binaries under `/Apps/*.bin`; the
app-side framework source is under `sdk/framework/toybox/` and is compiled per
app with selective linking from `sdk/framework/sdk_sources.json`. App saves stay
on the SD card under `/.crosspoint/apps/<id>/`, independent of firmware updates.

Nightly releases attach six app assets in addition to
`crosspoint-<firmware-version>-x4pro.bin` and `-full.bin`:

- `tally-abi<required_abi>-<app_version>.bin`
- `calculator-abi<required_abi>-<app_version>.bin`
- `backgammon-abi<required_abi>-<app_version>.bin`
- `chess-abi<required_abi>-<app_version>.bin`
- `sudoku-abi<required_abi>-<app_version>.bin`
- `poker-abi<required_abi>-<app_version>.bin`

`<app>` is the app metadata id (also its build folder and state folder name),
`<required_abi>` comes from `cp_app_metadata.required_abi` (currently `2`), and
`<app_version>` comes from `cp_app_metadata.app_version` (currently `1` for the
other apps and `2` for Chess). With the current metadata the assets are
`tally-abi2-1.bin`, `calculator-abi2-1.bin`, `backgammon-abi2-1.bin`,
`chess-abi2-2.bin`, `sudoku-abi2-1.bin` and `poker-abi2-1.bin`. The firmware version (`1.0.<run>`) is never part of an app asset name: app versions
advance independently when an app is changed, and the ABI number tells the
loader which host ABI the binary requires. Bump the app's `CP_APP_METADATA`
version when releasing an app change; a breaking host API change bumps the host
ABI and the apps' required ABI together.

The nightly workflow runs `python3 scripts/validate_release_apps.py
--input-dir release-apps --output-dir release-app-assets` before pushing or
publishing. The guard fails the release unless all six expected apps exist and
each binary:

- is a valid Xtensa ET_REL file with app metadata whose id matches its build
  folder and whose required ABI is supported by the firmware;
- is non-empty and within the 4 MiB app file cap (`kMaxAppFileBytes`);
- has a `.sdk.json` report whose selected framework sources and font cuts match
  `sdk/framework/sdk_sources.json`, with no unselected component or font cut
  symbols present in the ELF;
- references only symbols allowlisted in `scripts/app_exports.txt` (no firmware
  private symbols and no unexpected host references).

Only after validation does the workflow copy each binary to its metadata-derived
asset name and attach it to the GitHub release. Users copy those `.bin` files
into `/Apps/` on the SD card (the filename does not need to match the app id) and
launch them from **Home → APPS**. The built-in **App Store** (Home → APPS →
App Store) can install and update these release assets from the attached
`apps.json` catalog; see [`docs/app-store.md`](app-store.md). The host tests in
`test/app_sdk/` cover the same selective-linking and allowlist rules for the
sample and app binaries.

## Limits and failure behaviour

- App file size is capped at 4 MiB. The ELF image, executable code (mapped on
  the instruction bus through the cache MMU), data/rodata and automatic runtime
  allocations all live in PSRAM; internal DRAM is never used as a fallback.
  Devices without PSRAM are not supported. The Apps scanner reads only bounded
  ELF/metadata regions, and the loader reports allocation failures and loaded
  code/data sizes.
- The Linux simulator and browser preview cannot execute Xtensa app ELFs. They
  compile the bundled `apps/tally`, `apps/calculator`, `apps/backgammon`,
  `apps/chess`, `apps/sudoku` and `apps/poker` sources for the host/wasm target
  and run each one when its matching app id is opened from `/Apps/`; other SD apps show an
  unsupported-platform error screen instead of crashing.
- If a running app faults, the device resets and the firmware uses the retained
  run marker to return to a safe screen (Home/Apps or the crash report) with SD
  state intact; an interrupted run does not wedge the reader.
- The firmware export table is generated from `scripts/app_exports.txt` by
  `scripts/gen_app_exports.py`, a PlatformIO pre-build script. Add new public
  API symbols to both the header and this manifest so builds fail fast if an
  exported function is removed.
- Host tests for ELF validation, relocations, bounded large-file metadata
  scanning, `.init_array` discovery/order, ABI v1/v2 input snapshots and
  unscoped path validation/atomic writes live in `test/app_runtime/`.
- Host tests for the freestanding runtime (formatting/math vs system libc/libm,
  C++ headers, allocations, helper shims) and selective SDK/font-cut builds live
  in `test/app_sdk/`.
