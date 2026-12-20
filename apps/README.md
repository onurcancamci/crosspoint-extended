# CrossPoint apps

This folder holds SD-card native app sources.
External apps are compiled against the public SDK in `include/crosspoint_apps/`
and copied to `/Apps/<name>.bin` on the device SD card. See
[`docs/building-apps.md`](../docs/building-apps.md) for the end-to-end guide
(clone and toolchain setup, building and running an app, creating a new app and
troubleshooting), and [`docs/apps-sdk.md`](../docs/apps-sdk.md) for the ABI, API
and file format.

## Prebuilt cache for app work

Before building/testing app changes in a fresh container, restore the trusted
prebuilt firmware/simulator/web-preview objects instead of rebuilding
firmware:

```bash
python3 scripts/prebuilt_cache.py download --profile all
```

A valid cache compiles only the changed app plus link/packaging. If `latest`
is missing/stale/corrupt or the branch changed firmware inputs, the script
prints fallback commands; run a full simulator/web-preview build instead
(`pio run -e simulator_x4_pro`, then
`pio run -e simulator_x4_pro -t compiledb`,
`source ~/emsdk/emsdk_env.sh`,
`python3 web-preview/build/build.py`). See
[`docs/building-apps.md`](../docs/building-apps.md) and
[`docs/build-cache.md`](../docs/build-cache.md).

## Building

```bash
# Build one app
python3 scripts/build_app.py apps/tally
# → apps/tally/build/tally.bin
python3 scripts/build_app.py apps/backgammon
# → apps/backgammon/build/backgammon.bin
python3 scripts/build_app.py apps/chess
# → apps/chess/build/chess.bin
python3 scripts/build_app.py apps/calculator
# → apps/calculator/build/calculator.bin
python3 scripts/build_app.py apps/sudoku
# → apps/sudoku/build/sudoku.bin
python3 scripts/build_app.py apps/poker
# → apps/poker/build/poker.bin
python3 scripts/build_app.py apps/reading-stats
# → apps/reading-stats/build/reading-stats.bin

# Build every app folder that has C/C++ sources
python3 scripts/build_apps.py --output-dir build/apps
# → build/apps/tally.bin
```

Each build also writes `<output>.sdk.json`, recording the runtime sources,
framework sources, font cuts and host symbols linked into that app.

The build script uses the PlatformIO-managed Xtensa toolchain. If it is not
found, install PlatformIO packages with `pio pkg install` or set
`CROSSPOINT_XTENSA_GCC` to `xtensa-esp32s3-elf-gcc`.

## Folders

| Folder | Contents |
| --- | --- |
| `apps/tally/` | Runnable Tally counter example: source, README and persisted state at `/.crosspoint/apps/tally/state`. |
| `apps/calculator/` | Runnable Calculator SD-card app: source, README and persisted state under `/.crosspoint/apps/calculator/`. |
| `apps/backgammon/` | Runnable Backgammon SD-card app: source, README and persisted state under `/.crosspoint/apps/backgammon/`. |
| `apps/chess/` | Runnable Chess SD-card app: source, README and persisted state under `/.crosspoint/apps/chess/`. |
| `apps/sudoku/` | Runnable Sudoku SD-card app: source, README and persisted state under `/.crosspoint/apps/sudoku/`. |
| `apps/poker/` | Runnable Texas Hold'em Poker SD-card app: source, README and persisted state under `/.crosspoint/apps/poker/`. |
| `apps/reading-stats/` | Runnable Reading Stats SD-card app: read-only summary, per-book and per-day view of `/.crosspoint/reading_sessions.jsonl`. |

Web preview builds package all seven app `.bin` files under
`emulator/apps/` and expose an **Import apps** panel that copies them into
`/Apps/` on the browser preview's virtual SD card. The simulator compiles all
seven bundled app sources for the host/wasm target, so imported bundled apps run
in the browser preview; external Xtensa apps still require an X4 Pro device.

Nightly releases build all seven apps and attach them alongside the firmware
images, named from each app's `cp_app_metadata` as
`<app>-abi<required_abi>-<app_version>.bin` (currently `tally-abi2-1.bin`,
`calculator-abi2-1.bin`, `backgammon-abi2-1.bin`, `chess-abi2-2.bin`,
`sudoku-abi2-1.bin`, `poker-abi2-1.bin`, `reading-stats-abi2-1.bin`). The firmware
itself contains no built-in apps or Toybox code. Copy an app `.bin` to `/Apps/`
on the SD card, then launch it from **Home → APPS**; app saves live under
`/.crosspoint/apps/<id>/`. The release workflow validates every binary with
`scripts/validate_release_apps.py` before publishing (4 MiB cap, selective
framework/font cuts and host symbol allowlist). It also attaches an
`apps.json` catalog for the firmware's built-in **App Store** (Home → APPS →
App Store); see [`docs/app-store.md`](../docs/app-store.md).
