# SD-Card Native Applications — Implementation Plan

Status: implemented (host ABI 2, ET_REL loader, app-only distribution)
Target: Xteink X4 Pro (ESP32-S3, 16 MB flash, 8 MB PSRAM, 480×800 e-ink)
Scope note: fork-only feature. Replaces the earlier
`docs/sd-card-applications.md` investigation (VM/script app packages), which
did not match the intended model: compiled native apps loaded from SD into
memory at launch, with the firmware providing the shared UI/display framework.

---

## 1. Goal

Allow users to drop compiled applications on the SD card and launch them from
**Home → APPS**, without rebuilding or OTA-updating the firmware:

```text
SD card:
  /Apps/
    tally.bin
    calculator.bin
    chess.bin
    sudoku.bin

Device:
  Home → APPS (scan of /Apps/*.bin only)
    CALCULATOR   (from /Apps/calculator.bin)
    CHESS        (from /Apps/chess.bin)
    SUDOKU       (from /Apps/sudoku.bin)
    TALLY        (from /Apps/tally.bin)
  Select TALLY → app loads into memory and runs
  Exit app → returns to APPS menu, no reboot
```

Key requirements:

- **Native, lean apps.** Apps are compiled C/C++ binaries built against a small
  CrossPoint SDK. They call a firmware-provided host API for drawing, input,
  storage and lifecycle; they do not carry their own UI stack or firmware copy.
- **Loaded at launch, one at a time.** App code/data lives on SD and is loaded
  into PSRAM only when launched.
- **Firmware compatibility through ELF relocation.** Apps are ELF binaries whose
  references to firmware functions/data are resolved by symbol name at load
  time. Adding/removing unrelated firmware code (which shifts addresses) must
  not break existing apps.
- **Fast first proof:** a hello-world **tally counter** app builds, runs from
  `/Apps/tally.bin`, draws on e-ink, responds to input, saves state, and exits
  cleanly.

Explicit non-goals for the first pass:

- sandboxing/security against malicious native code (apps are trusted);
- preemptive multitasking inside apps;
- multiple apps resident at once;
- C++ standard library / exceptions / RTTI across the ABI boundary;
- dynamic libraries or app-to-app linking;
- keeping built-in Calculator/Sudoku/Chess/Toybox code in the firmware; all apps are distributed separately as SD-card binaries under `/Apps/`.

---

## 2. Architecture

### 2.1 Layers

```text
┌───────────────────────────────────────────────────────────┐
│ CrossPoint firmware (built-in activities, settings, ...)  │
│  ┌─────────────────────────────────────────────────────┐  │
│  │ App runtime (new, in firmware)                      │  │
│  │  - /Apps scanner + metadata reader                  │  │
│  │  - ELF loader (segments, symbols, relocations)      │  │
│  │  - host API implementation + symbol export table    │  │
│  │  - app lifecycle task + crash/timeout recovery      │  │
│  └─────────────────────────────────────────────────────┘  │
└───────────────────────────────────────────────────────────┘
        ▲ calls via resolved symbol table
┌───────────────────────────────────────────────────────────┐
│ App ELF on SD (e.g. /Apps/tally.bin, PIC/PIE Xtensa ELF)  │
│  compiled against CrossPoint App SDK (C ABI only)         │
└───────────────────────────────────────────────────────────┘
```

### 2.2 Host API and ABI

The firmware exports a small, versioned **C ABI**. No C++ types, STL,
exceptions, RTTI, `std::function`, or firmware class pointers cross the
boundary.

Initial API surface (names provisional; exact names finalized in the header):

- **display:** clear/fill, pixel, rect, text (firmware-owned fonts), present /
  refresh mode (full vs partial), screen geometry;
- **input:** poll snapshot (buttons, touch, long-press), wait-for-event;
- **storage:** open/read/write/seek/close/delete under an app-owned state path
  (`/.crosspoint/apps/<app-id>/`), with host-owned locking;
- **memory:** allocate/free PSRAM and internal RAM explicitly where needed;
  no host allocator pointers freed across boundary except through host;
- **time/system:** millis/uptime, exit request;
- **logging:** host log sink.

Rules:

1. Every API is declared with fixed-width C types and explicit struct sizes
   where structs are used (size/version fields or append-only rules).
2. Once an app is released against an ABI version, existing symbols are never
   removed, renamed or signature-changed. Breaking changes get a new symbol
   name (`cp_v2_*`) or a new ABI version while older symbols remain available.
3. The firmware exposes both a named symbol export table and a top-level
   `cp_host_abi_version` value. The loader rejects apps requiring a newer ABI
   than the firmware provides.
4. Apps link only against the SDK; they may not rely on firmware-private
   symbols or libc linked into the firmware. Any libc the app needs is
   statically linked into the app (kept tiny; freestanding-friendly SDK).

### 2.3 ELF app format

Use standard 32-bit Xtensa ELF (`EM_XTENSA`, `ELFCLASS32`, little-endian),
built with the same Xtensa toolchain pinned by PlatformIO.

- Type: relocatable position-independent executable (`ET_DYN`/PIE) preferred,
  or `ET_REL` if the toolchain's PIE path is problematic; decide after the
  first toolchain spike. The loader contract is: segments + relocation records
  + symbol names.
- Entry point: `cp_app_entry` symbol (`int cp_app_entry(void)`); returning 0
  exits the app cleanly.
- Metadata: a small `.crosspoint_app` read-only section/note containing app id,
  display name, app version, required host ABI version (and optional icon
  reference later). The firmware scanner reads this without loading the app.
- Loadable segments target the PSRAM region. Loader allocates in PSRAM, copies
  `PT_LOAD` contents from SD, zeros BSS, applies relocations, syncs/flushes
  instruction/data cache, then calls entry. Code execution from PSRAM is
  verified on hardware early; if unsupported/unreliable in this build
  configuration, the fallback is copying the (lean) code segment into internal
  RAM — measured against the internal-heap budget.

### 2.4 ELF relocation loader

At launch:

1. Read and validate ELF header, machine type, class, ABI version, metadata,
   program headers and bounded sizes. Reject unsupported/invalid files with a
   user-visible message.
2. Allocate PSRAM regions for each loadable segment and the relocation/symbol
   work area (bounded; no unbounded reads from SD).
3. Read segments from SD; zero BSS.
4. Process relocation sections: for every unresolved symbol reference, look up
   the symbol name in the firmware's export table and patch the target address
   according to the Xtensa relocation type. Support the relocation types
   emitted by the pinned toolchain for calls, literal/data references and
   function/data addresses (e.g. `R_XTENSA_32`, `R_XTENSA_SLOT0_OP` and related
   slot relocations). Unknown relocation types fail the load with a clear log.
5. Resolve host data symbols to the firmware's current addresses (export table
   is generated in the firmware link step, so it always matches the running
   image). App-local symbols resolve within the loaded image.
6. Flush/invalidate caches as required for the target memory region, call
   `cp_app_entry`, and wait for it to return (with timeout/watchdog handling).
7. On exit or fault: release PSRAM, restore firmware display/input state, return
   to Apps menu. A crash must not wedge the reader: host attempts clean
   teardown/reset to the Apps/Home screen and keeps saved state intact.

Why this delivers address-shift compatibility: apps contain symbol *names* and
relocation records, not firmware addresses. Rebuilding firmware moves host
symbols, the new export table carries the new addresses, and the same unchanged
app ELF loads and patches against them. Only removed/renamed/changed symbols
require a compatibility shim or fail at load with a readable error.

### 2.5 Export table generation

- Mark exported host functions/data with an attribute or keep an explicit list.
- Generate `{name, pointer, abi_version}` (or name string table + pointer array)
  into a dedicated `.cp_exports` section during the firmware build, and link it
  with `KEEP` so `--gc-sections` cannot discard referenced host functions.
- Host API implementation lives behind this table; internal firmware refactors
  remain free to change implementation without changing the exported symbol set.
- Keep the table compact (strings + 32-bit addresses) inside the firmware's
  ~1.1 MB app-slot headroom.

### 2.6 App menu integration

- Extend `AppsActivity` to list only discovered SD apps from `/Apps/*.bin` (no built-in app list; an empty or missing directory shows an empty list).
- Scanner reads `/Apps/*.bin`, validates the ELF header + metadata, shows
  display name, and skips/reports invalid files without crashing.
- Activating an SD app pushes an `AppHostActivity` that owns the loader and
  lifecycle; on exit/pop, control returns to Apps.
- No SD app requires a reboot or OTA. The firmware contains no built-in app or Toybox code; the app-side framework lives in `sdk/framework/` and is linked selectively into each app.

---

## 3. Tally counter hello-world app

Deliverable app: `apps/tally` → built output `tally.bin`, placed at
`/Apps/tally.bin` on the SD card.

Behavior:

- Full-screen 480×800 tally UI: large count value centered, app title.
- Touch or button input increments count; secondary control decrements/resets
  (exact mapping documented in the example README). E-ink refresh handled via
  host API; only redraw what changed where practical.
- Count persisted to `/.crosspoint/apps/tally/state` via host storage API so it
  survives exit and reboot.
- Back/exit returns to Apps menu cleanly.
- Uses only the public SDK/host API and no firmware internals.

Acceptance tests:

1. With firmware flashed and `tally.bin` copied to `/Apps/`, Home → APPS lists
   TALLY among the discovered `/Apps/*.bin` apps.
2. Launching TALLY runs without reboot; increment/decrement draws correctly;
   exit returns to APPS.
3. Count persists after exiting and after a device restart.
4. Rebuild the firmware after adding a dummy function/translation unit that
   shifts firmware symbol addresses; the **unchanged** `tally.bin` still loads
   and runs.
5. Missing-symbol app and corrupt ELF are rejected with a clear message; system
   remains usable.
6. Firmware image size remains under the 6,553,600-byte app-slot limit;
   heap/PSRAM measurements before/during/after launch show full release on
   exit.

---

## 4. Implementation layout

Implemented files/areas:

- `lib/AppRuntime/` — ELF parser, loader, relocator, export table and metadata
  parser; `src/activities/apps/` — host API, app host activity and `/Apps/*.bin`
  scanner.
- `include/crosspoint_apps/` — public C SDK header(s) included by apps and
  implemented by firmware.
- `apps/tally/`, `apps/calculator/`, `apps/backgammon/`, `apps/chess/`, `apps/sudoku/` — app sources
  and READMEs; the full app-side Toybox framework lives under
  `sdk/framework/toybox/` and is compiled only into apps.
- `scripts/build_app.py` / `scripts/build_apps.py` — build app ELFs with the
  pinned Xtensa toolchain and emit `.sdk.json` linkage reports;
  `scripts/validate_release_apps.py` validates size/selectivity/ABI/host symbols
  and stages metadata-named release assets.
- `docs/apps-sdk.md` — app author guide (ABI, API reference, format,
  compatibility policy, release asset naming).
- Host test(s) for ELF header/metadata validation and relocation lookup logic
  under `test/`; hardware verification checklist in this plan/README.

Firmware build stays `pio run -e x4pro` (or `x4pro-gh_release` for CI); releases
attach the app-only firmware image, the `-full.bin` USB image, and the four
metadata-named SD-card app `.bin` assets.

---

## 5. Phased delivery

**Phase 0 — Toolchain/execution spike (highest risk first)**
- Prove an Xtensa PIC/PIE app ELF can be built against a stub SDK header and
  loaded from PSRAM on the X4 Pro; confirm relocation records emit as expected.
- Confirm executable-from-PSRAM behavior and cache maintenance; fallback plan
  to internal-RAM code copy if needed.

**Phase 1 — Loader MVP**
- Firmware export table + ELF header/segment loader + symbol resolution +
  required Xtensa relocations.
- Minimal host API: allocate/free, draw text/rect, present, input snapshot,
  exit, log.
- AppHostActivity lifecycle attached to Apps menu; `/Apps` scan + metadata.

**Phase 2 — Tally counter + SDK**
- Public SDK header, build script, tally example; SD state persistence; input
  and display integration; exit flow.
- Build firmware (app-only) and `tally.bin`; attach both to card for testing.

**Phase 3 — Hardening/compatibility**
- Version negotiation, missing-symbol/corrupt-file handling, crash recovery,
  bounds checks on all SD reads, memory accounting.
- Compatibility test across firmware rebuild with shifted addresses.
- Write `docs/apps-sdk.md` and an app author workflow (compile once, drop in
  `/Apps`).

---

## 6. Risks and mitigations

| Risk | Impact | Mitigation |
|---|---|---|
| Xtensa instruction-slot relocations are tricky | Loader bugs / crashes | Spike early; support exactly the relocation types emitted by pinned toolchain; test with small apps and readelf inspection; fail loudly on unknown types |
| Executing code from PSRAM unsupported/slow on this config | App won't run or slow | Validate in Phase 0; fallback copy lean code into internal RAM; budget internal heap and measure |
| Firmware symbol address shifts | Apps break | Resolve by symbol name at load via build-generated export table; compatibility test with dummy shift |
| ABI/signature/struct drift | Silent crashes | Frozen C ABI, additive changes only, versioned symbols, ABI version gate |
| No MMU / buggy app crashes reader | Data loss / reboot | Trusted-app policy; watchdog/timeout; host cleanup; save state atomically; crash returns to safe screen |
| Internal RAM pressure (stacks, DMA, caches) | Instability / OOM | Run app task stack sized by measurement; keep SDK lean; allocate app image/state in PSRAM; verify heap metrics |
| Firmware flash headroom (~1.1 MB) | Build exceeds slot | Keep loader/export table small; CI size gate; no per-app firmware growth |
| Toolchain coupling | App build breakage | Pin SDK/toolchain to firmware's; document compiler flags; build script uses PlatformIO toolchain |
| GC dropping exported symbols | Missing symbol at runtime | Explicit `KEEP`/linker section for export table; automated export presence test |

---

## 7. Open decisions to settle in Phase 0

- `ET_DYN`/PIE vs `ET_REL` for the app container, based on toolchain output.
- Exact relocation type set required for the pinned Xtensa GCC/binutils.
- PSRAM execution vs internal-RAM copy for code (and resulting size ceiling).
- Final file extension/naming: plan uses `.bin` for the user-visible
  `/Apps/NAME.bin` (ELF inside) to match the requested UX.
- Touch/button input semantics exposed to apps, and refresh policy ownership
  (host-managed full/partial refresh).
