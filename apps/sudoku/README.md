# Sudoku

Sudoku is a standalone SD-card native app built from `apps/sudoku/` against the
CrossPoint app SDK and Toybox framework. Build it and copy the binary to
`/Apps/sudoku.bin` on the device SD card; launch it from **Home → APPS →
Sudoku**.

```bash
python3 scripts/build_app.py apps/sudoku
# → apps/sudoku/build/sudoku.bin
```

Nightly releases attach this app as `sudoku-abi2-1.bin` (named
`<app>-abi<required_abi>-<app_version>.bin` from its `cp_app_metadata`, never
from the firmware version). Copy either the built `.bin` or the release asset to
`/Apps/` on the SD card.

- `SudokuCore.*` — rules, difficulty ladder, puzzle generator and hints.
  Freestanding, no heap and no renderer.
- `SudokuGame.h` — the player's board: entries, pencil marks, undo, armed
  digit, clock and per-level records. Also the save format.
- `SudokuFlow.h` — screen navigation and Back destinations.
- `SudokuScreens.*` — Toybox screens for the menu, how-to, board and result
  pages over plain models, using the `toybox_10`/`toybox_20`/`toybox_30`
  app bitmap fonts.
- `SudokuApp.*` — app entrypoint and input/storage/rendering adapter over the
  framebuffer, app bitmap fonts and `cp_*` host ABI.

## Controls

- Tap **NEW PUZZLE / RESUME** to carve or continue a puzzle. **DIFFICULTY**
  cycles Easy, Medium, Hard and Expert; **HOW TO PLAY** opens the five-page
  gesture guide.
- Tap a digit on the pad to arm it, then tap a cell to write it. Tapping the
  same digit in a cell clears it; tapping a clue picks up its digit. Every copy
  of the armed digit is bracketed.
- Hold a cell for 400ms to pencil the armed digit in; hold again to rub it
  out. The hold fires while the finger is down and swallows the lift so it does
  not also write the digit.
- **UNDO** reverts the last change; **HINT** names a cell and the rule that
  proves it, never the digit. A clashing digit turns black. The **SOLVED**
  capsule opens the stats page.
- Back leaves the board for the menu (cancelling an in-progress carve and
  saving the game) and leaves the app from the menu without rebooting.

## Data

```text
/.crosspoint/apps/sudoku/sudoku.sav
```

The app creates `/.crosspoint/apps/sudoku/` with `cp_storage_mkdir` and keeps
the existing version-1 save format. Legacy `/.crosspoint/sudoku.sav` files are
deliberately ignored. Firmware updates do not touch the SD card, so saves
survive OTA.

## Verification

The app builds selectively with the Toybox framework and only its three font
cuts:

```bash
python3 scripts/build_app.py apps/sudoku
cat apps/sudoku/build/sudoku.bin.sdk.json
```

`AppSdkBuild.SudokuAppLinksOnlyUsedFrameworkAndFontCuts` in `test/app_sdk/`
checks the ELF metadata, symbol allowlist, size, save path, and that no
unused framework component or font cut leaked into the binary.
