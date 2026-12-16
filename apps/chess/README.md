# Chess

> Built-in implementation: `src/activities/chess/`. This folder reserves the app name and
> documentation for a future external app source; see `apps/README.md`.

Chess is part of this fork's firmware, reachable from **APPS → CHESS** on the
Home menu. It is compiled in, so it ships through the same OTA update as every
other feature; there is no separate app or plugin to install.

- `src/activities/chess/ChessCore.*` — rules: move generation, castling, en
  passant, promotion, FEN, SAN, repetition keys. Ported from
  [CrossPlay](https://github.com/ma-r-s/crossplay).
- `src/activities/chess/ChessEngine.*` — the opponent: iterative-deepening
  alpha-beta search with quiescence, a small transposition table, MVV-LVA and
  killer-move ordering, and a tapered piece-square/pawn-structure evaluation.
  It runs without heap allocation and is bounded by a per-level node budget.
- `src/activities/chess/ChessScreens.*` — Toybox screens for the start menu,
  settings and board chrome. Local modes only: computer, pass-and-play and
  face-to-face. CrossPlay's nearby-link multiplayer is not part of this fork.
- `src/activities/chess/ChessPieces.h` — 1bpp piece art generated from the
  "celtic" set by Maurizio Monge (MIT, see `licenses/celtic-chess.txt`).

## Data

```text
/.crosspoint/chess.sav   # FEN + move sheet of the game in progress
/.crosspoint/chess.cfg   # saved preferences (level, opponent, colour, hints)
```

Both are versioned. Firmware updates do not touch the SD card, so the saves
survive OTA.

## Verification

The rules and engine are freestanding and host-tested:

```bash
cmake -S test -B build/test -DCMAKE_BUILD_TYPE=Release
cmake --build build/test --target ChessTest
./build/test/chess/ChessTest
```

The suite covers perft positions, incremental Zobrist hashing, SAN, repetition,
tactical search, node-budget behaviour and mate detection.
