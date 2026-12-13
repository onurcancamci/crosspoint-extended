# CrossPoint + Sudoku

This fork is upstream [CrossPoint](https://github.com/crosspoint-reader/crosspoint-reader)
with one addition: the Sudoku game from [CrossPlay](https://github.com/ma-r-s/crossplay),
reachable from the Home menu.

- `src/activities/sudoku/` — the game, rules, save format and screens.
- `src/components/toybox/` — the small Toybox/FreeInkUI subset the screens use.
- `SUDOKU` is appended to the Home menu in `HomeActivity`.

The reader, library, settings and all other upstream features are unchanged.

## Build

```bash
git submodule update --init --recursive
pio run -e x4pro
```

The X4 Pro app image is `.pio/build/x4pro/firmware.bin`.

## Install once

From stock CrossPoint on an X4 Pro, use **Settings → System → SD Card Firmware
Update** with this fork's app-only `crosspoint-<version>-x4pro.bin`. It is about
5.45 MB and fits CrossPoint's 6.25 MB app slot.

Do not use a `-full.bin` in the SD updater. For a USB first install, use
`crosspoint-<version>-x4pro-full.bin` at offset `0x0`:

```bash
esptool.py --chip esp32s3 --baud 921600 write_flash 0x0 crosspoint-<version>-x4pro-full.bin
```

CrossPlay and CrossPoint can both be installed with the same SD updater. The
board tag and chip check prevent installing the wrong image.

## OTA

After this fork is installed, **Settings → Check for updates** points at this
repository, not upstream CrossPoint. The nightly workflow publishes:

- `crosspoint-<version>-x4pro.bin` — OTA / SD update
- `crosspoint-<version>-x4pro-full.bin` — USB first install

Versions are `1.0.<GitHub run number>`, which is below upstream's `2.x` line.
That means if you later flash stock CrossPoint, stock's own updater still sees
its `2.x` release as newer.

## Nightly workflow

Run it by hand, including when only this fork's code changed:

```bash
gh workflow run nightly.yml --repo onurcancamci/crosspoint-sudoku -f force=true
```

`.github/workflows/nightly.yml` runs daily and can be started manually. It:

1. fetches `crosspoint-reader/crosspoint-reader` `develop`;
2. merges it into `main` with `--no-ff` (never rebases);
3. builds `x4pro-gh_release`;
4. stops without changing `main` on a conflict or build failure;
5. pushes the successful merge and publishes a normal GitHub release with the
   app-only and full X4 Pro images.

The upstream release workflow is intentionally not present: it expects a
release tag to match `platformio.ini` and builds every device. This fork has
its own release step.

## Simulator

The desktop simulator is a separate project:
[crosspoint-reader/crosspoint-simulator](https://github.com/crosspoint-reader/crosspoint-simulator).

```bash
pio run -e simulator_x4_pro
./.pio/build/simulator_x4_pro/program
```

`platformio.sim.ini` pins the simulator, and `scripts/sim_patch.py` applies the
small HAL updates the simulator package has not caught up with yet. On Linux
you need SDL2 and OpenSSL development headers (`libsdl2-dev libssl-dev`).

The simulator opens the same Home screen. Choose **SUDOKU** to play. The
firmware's own OTA files are excluded from the simulator build.

## Data

Sudoku stores one file on the SD card:

```text
/.crosspoint/sudoku.sav
```

It does not write CrossPoint settings. Firmware updates do not touch the SD
card, so the save survives OTA and switching between CrossPoint and CrossPlay.

Sudoku and the Toybox subset are ported from CrossPlay, which is MIT-licensed.
