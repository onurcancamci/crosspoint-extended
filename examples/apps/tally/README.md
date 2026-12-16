# Tally — CrossPoint SD-card native app example

A minimal app built only against the public CrossPoint App SDK
(`include/crosspoint_apps/cp_app.h`). It draws a full-screen counter, responds
to buttons and touch, persists the count under
`/.crosspoint/apps/tally/state`, and exits back to **Home → APPS**.

## Build

From the repository root:

```bash
python3 scripts/build_app.py examples/apps/tally
# writes examples/apps/tally/build/tally.bin
```

Pass `--output /path/to/tally.bin` to choose the output. The script locates the
pinned PlatformIO Xtensa toolchain (`xtensa-esp32s3-elf-gcc`), or honours
`CROSSPOINT_XTENSA_GCC`. The output is a relocatable Xtensa ELF wrapped in the
`.bin` name the device expects; it contains symbol names and relocations, not
firmware addresses.

## Install and run

1. Copy the built `tally.bin` to `/Apps/tally.bin` on the SD card.
2. On the device open **Home → APPS**; **Tally** appears after Calculator,
   Sudoku and Chess.
3. Select **Tally**. It loads into RAM and runs without rebooting.

## Controls

| Input | Action |
| --- | --- |
| Confirm / tap upper half | Increment |
| Up / tap lower half | Decrement (stops at 0) |
| Down | Reset to 0 |
| Back | Save and return to APPS |

The count is written after every change and survives exit and restart.
