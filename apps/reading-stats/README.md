# Reading Stats

Reading Stats is a standalone SD-card native app built from
`apps/reading-stats/` against the CrossPoint App SDK ABI v2 and Toybox
framework. Build it and copy the binary to `/Apps/reading-stats.bin` on the
device SD card; launch it from **Home → APPS → Reading Stats**.

```bash
python3 scripts/build_app.py apps/reading-stats
# → apps/reading-stats/build/reading-stats.bin
```

Nightly releases attach this app as `reading-stats-abi2-1.bin` (named
`<app>-abi<required_abi>-<app_version>.bin` from its `cp_app_metadata`, never
from the firmware version).

## Data source

The app reads the existing append-only session log
`/.crosspoint/reading_sessions.jsonl` **read-only**. It adds no firmware
hooks, host APIs, shared-format changes or writes, and it never modifies
`recent.json`, `library.idx`, `progress.bin` or any other shared file. The log
is written by the firmware after active reading; the app itself performs no
tracking.

The parser streams the file in fixed chunks and keeps bounded aggregate tables
in PSRAM (256 books and the 1024 most recent distinct local dates). Unknown JSON
fields, malformed lines, overlong lines and an unfinished trailing line are
tolerated. Each session's stored UTC offset (`tz`) is used to compute its local
calendar date, so timezone changes do not reshuffle old sessions.

## Screens and controls

- **Summary**: total reading time, sessions, active days, books, latest
  streak, last read date/title and a 14-day activity chart anchored at the
  latest recorded local date. If the tables overflow, an "aggregated" note is
  shown and counts/streaks may carry `+`.
- **Books**: scrollable list sorted by total time, with duration and session
  count; opening a book shows wrapped title, total time, sessions, first/last
  read dates, last progress percent and a **Reached 100%** badge when a
  retained session reached the end. The final non-selectable row, when present,
  aggregates `Other books`.
- **Days**: retained local dates newest first, with duration and session count.
  The final non-selectable row, when present, aggregates `Older days`.

Controls: **Left/Right** (or tab taps, or horizontal swipe) switch tabs;
**Up/Down** move the selection; **PageBack/PageForward** move by a page;
**Confirm** opens the selected book; **Back** closes a detail or exits the app
from the root screen. On the Summary screen there is no selection to move.

## Limitations

- There is no wall clock or calendar API in ABI v2, so the app cannot show
  "today"/"yesterday" or a clock-based current streak. It labels the streak
  ending at the latest recorded reading day as **Latest streak**.
- The session log contains no page or word counts, reading speed, or explicit
  finished status. Reading Stats therefore does not claim pages read, words
  read, speed or "Finished"; progress comes from the stored basis points and
  completion is shown as **Reached 100%**.
- The browser preview seeds a small synthetic fixture (fictional titles and
  paths, plus a malformed line and a trailing partial line) from
  `web-preview/build/sdcard/.crosspoint/reading_sessions.jsonl`.
- Missing or empty history shows the empty state. Memory allocation failure
  shows a clear out-of-memory screen. The ABI cannot distinguish a missing log
  from an unreadable open, so a missing file is treated as empty; a read error
  while streaming shows "Could not read reading history".

## Implementation and verification

- `ReadingStatsCore.*`: portable, host-testable JSONL parser, streaming loader,
  bounded aggregation, overflow handling and date/duration/progress formatting.
  No `cp_*` host calls.
- `ReadingStatsApp.*`: SDK framebuffer/input/storage adapter, loading screen,
  screens, pagination, revealed-interaction routing and simulator entry-point
  renaming.

```bash
cmake -S test -B build/test -DCMAKE_BUILD_TYPE=Release
cmake --build build/test --target ReadingStatsTest -j4
./build/test/reading_stats/ReadingStatsTest

python3 scripts/build_app.py apps/reading-stats
python3 scripts/validate_release_apps.py --input-dir build/apps --output-dir build/app-assets
```
