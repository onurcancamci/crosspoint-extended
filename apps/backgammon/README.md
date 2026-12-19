# Backgammon

Backgammon is a standalone SD-card native app built from `apps/backgammon/`
against the CrossPoint app SDK and Toybox framework. Build it and copy the
binary to `/Apps/backgammon.bin` on the device SD card; launch it from
**Home → APPS → Backgammon**.

```bash
python3 scripts/build_app.py apps/backgammon
# → apps/backgammon/build/backgammon.bin
```

Nightly releases attach this app as `backgammon-abi2-1.bin` (named
`<app>-abi<required_abi>-<app_version>.bin` from its `cp_app_metadata`, never
from the firmware version). Copy either the built `.bin` or the release asset to
`/Apps/` on the SD card.

- `BackgammonCore.*` — rules: board setup, points, bar entry, hitting, blocks,
  bearing off, doubles and the standard both-dice / higher-die obligation. It
  generates unique legal turn outcomes without heap allocation.
- `BackgammonAI.*` — three difficulty levels: Easy picks a random legal turn,
  Normal uses a one-ply race/block/blot evaluation, and Hard refines the static
  shortlist with the opponent's best reply expected over all 21 dice outcomes
  under a short time budget. The worker yields while thinking.
- `BackgammonApp.*` — the landscape-native (`800x480`) screen: no header, one
  bottom line with a back arrow, match score, status and a settings gear, plus
  the traditional triangular points drawn with alternating gray-fill and
  gray-border styles. Only the active player's dice sit in the board's middle
  gap on their own half (opponent left, player right). Rolls are automatic,
  and the AI replays its turn one die at a time so each change is visible on
  the board. Checkers on crowded points compress to fit along the spike.
  Selecting a checker shows dots on every legal destination, including direct
  merged multi-die moves (for example a 1 and 3 can move one checker 4 when
  both single steps are legal) and a dot in the middle bar when bearing off;
  tapping the bar bears checkers off. Settings choose difficulty and opponent
  (`VS AI` or `2 PLAYERS` for local pass-and-play, where both sides roll and
  move by hand), start a new game or reset the score.

## Data

```text
/.crosspoint/apps/backgammon/backgammon.sav   # board, turn, dice, score and game-over winner
/.crosspoint/apps/backgammon/backgammon.cfg   # saved difficulty (easy/normal/hard) and opponent (VS AI / 2 PLAYERS)
```

Both files are versioned and live under the app's scoped folder. Firmware
updates do not touch the SD card, so saves survive OTA.

## Verification

The rules and AI are freestanding and host-tested:

```bash
cmake -S test -B build/test -DCMAKE_BUILD_TYPE=Release
cmake --build build/test --target BackgammonTest
./build/test/backgammon/BackgammonTest
```

The suite covers the standard starting position, bar entry, hits, exact and
furthest-checker bear-off, both-dice / higher-die rules, doubles, merged
multi-die moves with block checks and combined bear-off, unique turn results,
evaluation symmetry, every AI difficulty returning legal moves and hard search
budget stopping.
