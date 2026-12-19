# CrossPoint fork — X4 Pro agent notes

CrossPoint Reader is open-source e-ink reader firmware built on the FreeInk SDK. This personal fork adds standalone SD-card apps (Calculator, Chess, Sudoku, Poker and Tally) to the upstream reader; they are not built into the firmware.

## Target and repository

- Only target: Xteink X4 Pro — ESP32-S3 (dual-core Xtensa LX7), 16 MB flash, 8 MB PSRAM, 480×800 monochrome e-ink panel, GT911 touch, dual frontlight, native 1-bit SDMMC SD card.
- Upstream device profiles (C3/X3/X4-classic/Sticky/PaperMono/Metalio/Eego/Picco/Onepage/WS397) are not maintained, built or verified in this fork.
- PlatformIO envs: `x4pro` (default/dev: `LOG_LEVEL=2`, serial test hooks) and `x4pro-gh_release` (CI/releases). Both extend `base` (prebuilt TinyUSB Arduino variant), not `firmware_tuned`.
- Branch `main` tracks upstream `crosspoint-reader/crosspoint-reader` `develop`; `origin` is the fork remote. There is no PR build workflow; `nightly.yml` is the only build/release workflow.
- `.github/workflows/nightly.yml` merges upstream `develop` into `main` (`--no-ff`, never rebases), builds `x4pro-gh_release`, builds and validates the SD-card apps, sets version `1.0.<run>`, pushes `main` and publishes `crosspoint-<version>-x4pro.bin` (SD/OTA app image), `-full.bin` (USB first install at `0x0`) and the five metadata-named app binaries.
- The SD updater accepts only the app-only image; the full image is for a first USB install.

## Fork additions

- The firmware contains no built-in Calculator, Sudoku, Chess, Poker, Tally or Toybox code. All apps are app-only under `/Apps/*.bin`; `AppsActivity` scans only `/Apps/*.bin` and launches them from **Home → APPS**.
- `apps/tally/` — standalone SD-card Tally counter example and SDK baseline; docs `apps/tally/README.md`.
- `apps/calculator/` — standalone SD-card scientific calculator, solver/CAS/grapher; docs `apps/calculator/README.md`.
- `apps/sudoku/` — standalone SD-card Sudoku app; docs `apps/sudoku/README.md`.
- `apps/chess/` — standalone SD-card Chess app (rules, engine, screens, entrypoint); docs `apps/chess/README.md`.
- `apps/poker/` — standalone SD-card Texas Hold'em Poker app (core rules, tournament/save, AI, screens, entrypoint); docs `apps/poker/README.md`.
- `apps/` holds the five SD-card native app sources, built with `scripts/build_app.py` / `scripts/build_apps.py`; docs `docs/building-apps.md`, `docs/apps-sdk.md`, `apps/README.md`. The full app-side Toybox framework lives only under `sdk/framework/toybox/` (there is no `src/components/toybox/`).
- Nightly releases attach five app binaries named from each app's `cp_app_metadata` as `<app>-abi<required_abi>-<app_version>.bin` (currently `tally-abi2-1.bin`, `calculator-abi2-1.bin`, `chess-abi2-2.bin`, `sudoku-abi2-1.bin`, `poker-abi2-1.bin`), never the firmware version. `scripts/validate_release_apps.py` guards app build size/selectivity/host symbols before publishing.
- SD state lives under `/.crosspoint/apps/<id>/`: calculator `{calc.cfg,calc.hist,calc.vars}`, sudoku `sudoku.sav`, chess `{chess.cfg,chess.sav}`, poker `{poker.cfg,poker.sav}`, tally `state`. Saves survive OTA.
- Calculator, Sudoku, Chess UI/rules and the app-side Toybox framework are ported from CrossPlay (MIT); chess piece art is the MIT celtic set (`licenses/celtic-chess.txt`). Poker art and rules are original to this fork.

## FreeInk SDK

- `freeink-sdk/` submodule (branch `main`) supplies board profiles, hardware drivers and shared UI components.
- `lib/hal/` wraps SDK hardware access for firmware; `docs/contributing/architecture.md` maps the layers.
- SDK capabilities and board contracts: inspect the pinned submodule source, `freeink-sdk/docs/README.md`, and `https://freeink.org/llms.txt`. `git submodule status` shows the local revision.

## Hardware and platform limits

- Flash: two OTA app slots of `0x640000` (6,553,600 bytes) each; the nightly build fails above 6,553,600 bytes. The fork image is ~5.44 MB, so app-slot headroom is small.
- Memory: 8 MB PSRAM plus internal DRAM. Budget separately with `HalMemory::getInternalHeap()` and `getPsramHeap()` (`freeBytes`, `minFreeBytes`, `largestBlockBytes`). `HalMemory::allocatePsram()` never falls back to internal RAM; `getDefaultHeap()` includes PSRAM. Internal RAM matters for Wi-Fi, DMA and task stacks.
- Display: single panel-sized framebuffer of 48,000 bytes (480×800÷8); four orientations (portrait, inverted, landscape CW/CCW); slow monochrome e-ink, ~1–2 s full refresh. Geometry comes from `GfxRenderer` screen width/height and `getOrientedViewableTRBL()`.
- Stack: task stack sizes are in bytes; this codebase keeps local variables under 256 bytes per frame and sizes worker stacks from measured `uxTaskGetStackHighWaterMark()`.
- Compiler/runtime: C++20, exceptions and RTTI disabled. Bare `new`/`new[]` aborts on OOM; fallible allocations use `makeUniqueNoThrow` in `lib/Memory/Memory.h`.
- Logging uses `LOG_INF` / `LOG_DBG` / `LOG_ERR` from `Logging.h`, not raw `Serial`.
- Storage: no SPIFFS. Settings, caches and app saves live on SD under `/.crosspoint/` through `HalStorage`/`HalFile`; all operations take `storageMutex`, and `HalFile` closes at scope exit. Direct `SdFat`/`SDCardManager` access lives only inside the HAL. SdFat uses the block-device API (`USE_BLOCK_DEVICE_INTERFACE=1`) with `scripts/patch_sdfat.py`.
- Build flags with behavior/security contracts: `XML_GE=0` (XML general entities disabled), `ARDUINO_USB_MODE`, `ARDUINO_USB_CDC_ON_BOOT`, `EINK_DISPLAY_SINGLE_BUFFER_MODE`, `XML_CONTEXT_BYTES`, `USE_UTF8_LONG_NAMES`, `DESTRUCTOR_CLOSES_FILE`.
- `platformio.local.ini` is ignored and holds personal overrides; a local `build_flags` replaces the env list unless `${base.build_flags}` and the env flags are re-included.

## Firmware architecture facts

- HAL entry points: `HalDisplay` (wraps `EInkDisplay`), `HalGPIO` (wraps `InputManager`), `HalStorage`/`HalFile`, `HalMemory`, `HalPowerManager`, plus system, time, frontlight and tilt HALs.
- Shared singletons: `SETTINGS`, `APP_STATE`, `GUI`, `Storage`, `I18N`.
- Activities are owned by `ActivityManager` via `std::unique_ptr`; `onEnter()` runs after releasing `RenderLock`; replace/pop calls `onExit()` before destruction (free `onEnter()` allocations, stop/delete workers, close member `HalFile`s there). Pushed parents stay alive and count toward peak RAM.
- `ActivityManager::begin()` owns the single shared render task; workers call `vTaskDelete()` in `onExit()`. Network flows release Wi-Fi and power locks when they end.
- Input: `main.cpp` updates `MappedInputManager` once per frame before `ActivityManager::loop()`; activities read the snapshot (`wasPressed`, `wasReleased`, `isPressed`, `wasLongPressed`). Physical buttons map to `MappedInputManager::Button`; raw `HalGPIO::BTN_*` indices appear only in `ButtonRemapActivity`. Touch and shared gestures can synthesize press and release in one frame; `wasLongPressed()` already suppresses the following release.
- UI hosts: `UiListActivity`, `UiTabListActivity` (tab bar occupies list ring position 0, rows stay zero-based), `UiAppHost` (FreeInkUI layouts, interaction tables, `uiReady` handshake), plus existing popup/dialog hosts. `fui::ListNav` separates selection from scrolling; large lists use `ListProps::rowProvider` with reused bounded storage; `ButtonNavigator` owns nav press/hold callbacks.
- Framebuffer: one BW buffer. Temporary grayscale overlays pair `storeBwBuffer()` with `restoreBwBuffer()`; `restoreBwBuffer(false)` skips restoring an outdated differential baseline. `GfxRenderer::FrameBufferLoan` lends the buffer during builds (no drawing/display while loaned). Temporary scratch comes from `BuildScratch`.
- Fonts: built-ins are registered in `src/main.cpp` with `lib/EpdFont/builtinFonts/all.h` and `src/fontIds.h`. `.cpfont` SD fonts work on all boards; vector TTF/OTF/TTC needs PSRAM. `FontCacheManager::PrewarmScope` handles scan/prewarm/render; `releaseSdFontCaches()` frees rebuildable caches.
- USB Drive exports the SD card over MSC with exclusive host ownership; exit restarts the device.
- Services/plugins: browser `plugin.js` runs in the browser; firmware interprets manifests, request templates, generic endpoints, bounded jobs, catalogs and events. Contracts: `docs/sd-plugins.md`, `docs/plugin-events.md`, `docs/webserver-endpoints.md`. Protected reads live in `Epub` and the pinned SDK `ContentProtection`.

## Web preview after firmware changes

When a task changes firmware code and consequently builds a firmware image to verify it (for example `.pio/build/x4pro/firmware.bin` or `.pio/build/x4pro-gh_release/firmware.bin`), or when the task/card is explicitly marked/asked for a web preview build because of a firmware change, the task must end with a web preview built from that final verified code state and uploaded to S3. Do not build or publish a preview for docs-only or host-side changes where no firmware image was built and no preview was requested.

- **When:** before declaring the task complete, after the firmware is in its final verified state.
- **Title convention:** name the preview after the branch, optionally plus a short description, e.g. `aglio/card-name` or `aglio/card-name fixed-header-issue`.
- **Ordered commands:**
  1. `pio run -e simulator_x4_pro -t compiledb`
  2. Activate Emscripten 6.0.6: `source ~/emsdk/emsdk_env.sh` (install per `web-preview/README.md` if missing).
  3. `python3 web-preview/build/build.py` — pass `--title "aglio/card-name fixed-header-issue"` or set `WEB_PREVIEW_TITLE` when a short description is needed; otherwise the branch name is used automatically.
  4. Install/use `boto3` if needed (`python3 -m pip install -r web-preview/requirements.txt`), then `python3 web-preview/publish.py`. Credentials come from the runner environment (`AWS_BUCKET_NAME`, `AWS_USER_ID`, `AWS_USER_KEY`); never print, echo or commit them.
  5. If required S3 variables/secrets are missing, still build the preview locally and state clearly in the task summary that the S3 upload was skipped — do not silently skip it.
  6. Confirm publish succeeded and report the preview title and build id (and S3 path/URL if available) in the task summary.
- **Hygiene:** never commit generated outputs (`web-preview/emulator/` is ignored); leave the working tree clean of build artifacts.

## Build, test and tools

- Build: `pio run -e x4pro` → `.pio/build/x4pro/firmware.bin`; CI/release use `pio run -e x4pro-gh_release`. Flash: `pio run -e x4pro -t upload`.
- Host tests: `pio run -t unit-tests` (gtest suites under `test/`; standalone `cmake -S test -B build/test` + CTest works too). App suites include `ChessTest`, `CalcEngineTest`/`CalcUiTest`/`CalcFontTest`/`CalcFoundationTest`, and `test/app_sdk/` (including `AppSdkBuildTest` selective ELF checks). App release guard: `python3 scripts/validate_release_apps.py --input-dir <dir>`.
- Formatting: `./bin/clang-format-fix -g` (wrapper requires clang-format 21+).
- Static analysis: `pio check --fail-on-defect low --fail-on-defect medium --fail-on-defect high`.
- Simulator: `platformio.sim.ini`, env `simulator_x4_pro`; run `.pio/build/simulator_x4_pro/program`. Linux needs SDL2 and OpenSSL dev headers.
- Serial: `python3 scripts/debugging_monitor.py` (enhanced, plots PSRAM) or `pio device monitor`.
- Code style follows the current codebase; match surrounding code and conventions.

## Generated files and persistent formats

- Web UI source is `src/network/html/` (HTML/JS/CSS/SVG); `scripts/build_html.py` runs in pre-build and generates `*.generated.h`.
- i18n source is `lib/I18n/translations/*.yaml`; regenerate with `python3 scripts/gen_i18n.py lib/I18n/translations lib/I18n/` to produce `lib/I18n/I18nKeys.h`, `I18nStrings.h`, `I18nStrings.cpp`. English is the reference/fallback; other languages fall back to English.
- User-facing strings use `tr(STR_*)` and need a key in `english.yaml`; log messages may stay hardcoded. `_bcp47` orders language enums/menus; saved preferences use `_language_code`. Details: `docs/i18n.md`.
- Generated/ignored outputs: `*.generated.h`, `lib/I18n/I18nKeys.h`, `lib/I18n/I18nStrings.*`, `.pio/`, `build/`, `compile_commands.json`, `platformio.local.ini`, `lib/EpdFont/fontsrc/`.
- Book cache: `/.crosspoint/epub_<path-hash>_<size>_<mtime>/{book.bin,progress.bin,cover.bmp,sections/*.bin}`. Renames/moves preserve progress; same-path size/mtime replacement selects a fresh cache. `Epub::makeCachePath()` computes keys; `Epub::findCachePath()` handles lookup and migration from older path-only `epub_<hash>` folders.
- Bump `BOOK_CACHE_VERSION` (`lib/Epub/Epub/BookMetadataCache.cpp`) or `SECTION_FILE_VERSION` (`lib/Epub/Epub/Section.cpp`; the partial-build version derives from it) when changing serialized structure or layout-affecting behavior, and update `docs/file-formats.md`. `/.crosspoint/library.idx` (CLX1) has its own version in `docs/file-formats.md` and `lib/LibraryIndex/`.
- Back up SD progress/state before cache checks; deleting all of `.crosspoint/` also deletes settings, credentials and app saves.

## Reference docs

Docs are not authoritative and may lag the code; current source and `platformio.ini` are the source of truth.

- `docs/contributing/` — architecture, development workflow, getting started, testing/debugging, touch and UI.
- `docs/` — `file-formats.md`, `i18n.md`, `sd-card-fonts.md`, `sd-plugins.md`, `plugin-events.md`, `webserver-endpoints.md`, `webserver.md`, `dictionary.md`, `activity-manager.md`, `controls.md`.
- `apps/calculator/README.md`, `apps/sudoku/README.md`, `apps/chess/README.md`, `apps/poker/README.md` — fork app behavior, data and verification.
- `docs/building-apps.md`, `docs/apps-sdk.md`, `apps/README.md` — SD-card native app onboarding guide, SDK reference, folder layout, build and release workflow.
- `USER_GUIDE.md` — end-user documentation.
- `SCOPE.md` — upstream scope (says no interactive apps); this fork intentionally adds them, with the fork app docs above as authority.

## Notes

- **Supported hardware:** Only PSRAM-equipped devices are supported (current target: Xteink X4 Pro). User-facing docs must not present non-PSRAM upstream boards as supported by this fork.
- **README requirement:** Keep a top section stating fork identity, app support and the PSRAM-only support boundary; upstream content below remains upstream documentation.
- **App docs ownership:** `docs/building-apps.md` is the task-oriented onboarding/how-to guide, `docs/apps-sdk.md` is the ABI/API/file-format reference, and `apps/README.md` lists folders, examples and build commands. Keep commands, paths and app examples in sync when app build scripts or the app ABI change.
