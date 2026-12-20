# Poker

Poker is a standalone SD-card native app built from `apps/poker/` against the
CrossPoint app SDK and Toybox framework. Build it and copy the binary to
`/Apps/poker.bin` on the device SD card; launch it from **Home → APPS → Poker**.

```bash
python3 scripts/build_app.py apps/poker
# → apps/poker/build/poker.bin
```

Nightly releases attach this app as `poker-abi2-1.bin` (named
`<app>-abi<required_abi>-<app_version>.bin` from its `cp_app_metadata`, never
from the firmware version). Copy either the built `.bin` or the release asset to
`/Apps/` on the SD card.

A local, touch-first, single-player 4-handed No-Limit Texas Hold'em freezeout
tournament: you plus three AI opponents, starting with 1,500 chips each (6,000
total). Blinds start at **10/20** and double every **8 completed hands**
(20/40, 40/80, …). Busted seats are skipped, the table shrinks to heads-up when
two remain, and the tournament ends when one player holds all chips.

- `PokerCore.*` — cards, deck/shuffle, 7-card hand evaluator, pot/side-pot math
  and the full hand state machine (blinds/button, heads-up rules, min-raise and
  short-all-in reopening, all-in runouts, showdown, uncalled bets, odd-chip
  splits). Freestanding, fixed-size, no heap, renderer or exceptions.
- `PokerTournament.*` — tournament state, blind schedule, elimination/button
  advancement and versioned save/settings serialization with validation.
- `PokerAi.*` — deterministic, seeded, bounded legal-action AI over public state
  plus its own hole cards only. Three persistent difficulty levels: **Easy**,
  **Normal** (default) and **Hard**.
- `PokerScreens.*` — freestanding Toybox builders for the menu, new-tournament
  confirmation, settings, help, table, raise panel, hand result and
  tournament-end screens over plain models. Card faces/backs, suit shapes and
  chip/button markers are original 1bpp art drawn in this file.
- `PokerApp.*` — SDK adapter over the framebuffer, input and storage ABI,
  including revealed-interaction gating and simulator entry-point renaming.

## Rules and AI

Full No-Limit Hold'em: standard 52-card deck, two private cards each, flop/turn/
river, all nine hand categories with the ace-low wheel, exact ties (suits never
break ties), best five of seven, layered side pots, folded chips staying in the
pot, uncalled bet returns and odd chips to the first eligible seat left of the
button. AI decisions are deterministic from public state, own cards, difficulty
and RNG seed; they respect stack/call/min-raise limits, never read hidden cards
and yield periodically so the worker watchdog is never starved.

## Controls

- Start menu: **Continue** (only with a valid resumable save, with level/blinds/
  stack summary), **New Tournament** (confirms before replacing an existing
  save), **How to Play**, **Settings** (AI difficulty). Back exits the app.
- Table: on your turn tap **FOLD**, **CHECK** / **CALL <amount>** (all-in call
  when short), **BET/RAISE** or **ALL-IN**. The raise panel offers **MIN**,
  **1/2 POT**, **POT**, **ALL-IN**, ± stepping and **CONFIRM/CANCEL**, with
  **RAISE TO <amount>** clamped to legal limits. Illegal controls are disabled
  and not tappable.
- AI turns advance one visible action at a time with a short pause and append to
  the action log. After a hand ends the result stays on screen — with revealed
  non-folded hole cards, winning hand name, highlighted winning five cards and
  each pot winner's payout — until **NEXT HAND** (or **NEW TOURNAMENT / MENU**
  when the tournament ends). Fold wins never reveal mucked cards.
- Back on the table (or the header **MENU** button) returns to the start menu;
  a hand in progress is abandoned back to the pre-hand checkpoint. Back on the
  raise panel returns to the table without discarding the hand.

## Data

```text
/.crosspoint/apps/poker/poker.sav   # versioned tournament checkpoint/save
/.crosspoint/apps/poker/poker.cfg   # versioned settings (AI difficulty)
```

The app creates `/.crosspoint/apps/poker/` with `cp_storage_mkdir()` and uses
atomic SDK path writes. Saves happen before each hand and after settlement;
exiting mid-hand restores the pre-hand checkpoint and deals a fresh hand, while
exiting after settlement preserves the completed hand's stacks so Continue
starts the next hand. Truncated, wrong-version, corrupted, duplicate-card,
chip-total-invalid or status-inconsistent files are rejected and fall back to a
fresh safe state. Legacy paths outside `/.crosspoint/apps/poker/` are never
touched. Firmware updates do not touch the SD card, so saves survive OTA.

## Verification

```bash
python3 scripts/build_app.py apps/poker
cat apps/poker/build/poker.bin.sdk.json

cmake -S test -B build/test -DCMAKE_BUILD_TYPE=Release
cmake --build build/test --target PokerTest PokerAiTest PokerPersistenceTest PokerUiTest AppSdkBuildTest -j4
./build/test/poker/PokerTest
./build/test/poker/PokerAiTest
./build/test/poker/PokerPersistenceTest
./build/test/poker/PokerUiTest
ctest --test-dir build/test --output-on-failure -R '^(Poker|AppSdkBuild\\.Poker)'

python3 scripts/build_apps.py --output-dir build/apps
python3 scripts/validate_release_apps.py --input-dir build/apps --output-dir build/app-assets
```

`AppSdkBuild.PokerAppLinksOnlyUsedFrameworkAndFontCuts` checks the ELF metadata,
loading through the firmware loader, the 4 MiB cap, selective Toybox/font
linkage (only `toybox_10`, `toybox_20`, `toybox_30`), the host symbol allowlist,
and the `poker.sav` / `poker.cfg` paths without any legacy path strings. The app
also builds into the Linux/browser simulator through `scripts/sim_apps.py`.
