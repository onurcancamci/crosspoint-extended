# Tally — CrossPoint SD-card native app example

A minimal app built only against the public CrossPoint App SDK
(`include/crosspoint_apps/cp_app.h`). It draws a full-screen counter, responds
to buttons and touch, persists the count under
`/.crosspoint/apps/tally/state`, and exits back to **Home → APPS**.

## Build

From the repository root:

```bash
python3 scripts/build_app.py apps/tally
# writes apps/tally/build/tally.bin
```

Build every app with `python3 scripts/build_apps.py` (writes `build/apps/tally.bin`).
Pass `--output /path/to/tally.bin` to choose the output. The script locates the
pinned PlatformIO Xtensa toolchain (`xtensa-esp32s3-elf-gcc`), or honours
`CROSSPOINT_XTENSA_GCC`. The output is a relocatable Xtensa ELF wrapped in the
`.bin` name the device expects; it contains symbol names and relocations, not
firmware addresses.

## Install and run

1. Copy the built `tally.bin` (or the release asset, e.g.
   `tally-abi2-1.bin`, named from the app metadata ABI/version) to `/Apps/` on
   the SD card.
2. On the device open **Home → APPS**; installed apps appear in alphabetical
   order by display name.
3. Select **Tally**. It loads into RAM and runs without rebooting.

In the Linux simulator and browser preview, the simulator builds the same
`apps/tally/tally.c` source for the host target and runs it when the SD card
contains a matching `/Apps/tally.bin`. The other bundled apps (Calculator, Backgammon, Chess
and Sudoku) are compiled the same way. External Xtensa native apps show an
unsupported-platform message in the simulator instead of running.

## Controls

| Input | Action |
| --- | --- |
| Confirm / tap upper half | Increment |
| Up / tap lower half | Decrement (stops at 0) |
| Down | Reset to 0 |
| Back (left-edge swipe / header back) | Save and return to APPS |

Home (capacitive Home key or bottom-edge swipe) exits to the Home screen, and a
top-edge down-swipe opens the control center with the frontlight sliders while
the app stays open. The framework pauses the app while the control center is up
and resumes it on close.

The count is written after every change and survives exit and restart.
