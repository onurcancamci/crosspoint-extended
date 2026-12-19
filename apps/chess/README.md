# Chess

Chess is a standalone SD-card native app built from `apps/chess/` against the
CrossPoint app SDK and Toybox framework. Build it and copy the binary to
`/Apps/chess.bin` on the device SD card; launch it from **Home → APPS →
Chess**.

```bash
python3 scripts/build_app.py apps/chess
# → apps/chess/build/chess.bin
```

Nightly releases attach this app as `chess-abi2-2.bin` (named
`<app>-abi<required_abi>-<app_version>.bin` from its `cp_app_metadata`, never
from the firmware version). Copy either the built `.bin` or the release asset to
`/Apps/` on the SD card.

- `ChessCore.*` — rules: move generation, castling, en passant, promotion,
  FEN, SAN, repetition keys. Ported from
  [CrossPlay](https://github.com/ma-r-s/crossplay).
- `ChessEngine.*` — the opponent: iterative-deepening alpha-beta search with
  quiescence, a small transposition table, MVV-LVA and killer-move ordering,
  and a tapered piece-square/pawn-structure evaluation. It runs without heap
  allocation and is bounded by a per-level node budget.
- `ChessScreens.*` — Toybox screens for the start menu, settings and board
  chrome. Local modes only: computer, pass-and-play and face-to-face.
  CrossPlay's nearby-link multiplayer is not part of this fork.
- `ChessPieces.h` — 1bpp piece art generated from the "celtic" set by Maurizio
  Monge (MIT, see `licenses/celtic-chess.txt`).
- `ChessApp.*` — app entrypoint and input/storage/rendering adapter over the
  framebuffer, app bitmap fonts and `cp_*` host ABI.

## Data

```text
/.crosspoint/apps/chess/chess.sav   # FEN + move sheet of the game in progress
/.crosspoint/apps/chess/chess.cfg   # saved preferences (level, opponent, colour, hints)
```

Both are versioned and keep the same formats as the former built-in app. The
app creates `/.crosspoint/apps/chess/` at startup and ignores legacy
`/.crosspoint/chess.sav` / `chess.cfg` files. Firmware updates do not touch the
SD card, so saves survive OTA.

## Verification

The rules and engine are freestanding and host-tested:

```bash
cmake -S test -B build/test -DCMAKE_BUILD_TYPE=Release
cmake --build build/test --target ChessTest
./build/test/chess/ChessTest
```

The suite covers perft positions, incremental Zobrist hashing, SAN, repetition,
tactical search, node-budget behaviour and mate detection.
