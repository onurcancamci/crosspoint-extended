# Scientific Calculator — Implementation Plan

Status: planning / pre-implementation
Branch: `feat/scientific-calculator`
Target: X4 Pro (480×800, touch, ESP32-S3) first
Scope note: fork-only feature. It is listed as out of scope for upstream CrossPoint
in `SCOPE.md`; this fork already carries Sudoku and Chess under the Apps menu.

Mockups used to settle the UX live in `.artifacts/calculator-mockups/` (gitignored).
Regenerate them with `python3 .artifacts/calculator-mockups/generate.py`.

---

## 1. Product goal

Build a complete-as-feasible engineering/scientific calculator that:

- edits and evaluates **textual notation**, not 2D typeset mathematics;
- has a compact 4-line scrollable display with a dedicated arrow strip;
- exposes common operations on the `NUM` page and deeper functions in mode pages;
- evaluates expressions with a double-based math engine;
- supports variables, assignments, history, angle modes, single-variable solving,
  and full-screen graphing of real functions of `x`;
- is a normal firmware app inside **APPS**, so it ships over OTA like every other
  fork feature.

Explicitly **not** in this phase:

- matrices and matrix UI (deferred; too complex for the first pass);
- complex numbers;
- symbolic algebra/CAS (simplification, symbolic integration, exact algebra);
- 2D natural typesetting (fraction stacks, superscript boxes, matrix grids);
- implicit 2D plotting, 3D graphs, statistics lists, unit conversion, programming.

These can be considered later once the text engine and UI are stable.

---

## 2. Solidified decisions

1. **Textual notation only.** Expressions are ordinary editable text:
   `2*pi*sin(pi/6) + log(100)`, `sqrt(x^2 + 1)`, `solve(x^2 - 4 = 0, x)`.
2. **Double-based numeric engine.** Values are `double`, with real-number domain
   checks and a 12-significant-digit result formatter. Exact decimal arithmetic
   (decNumber) is not part of this plan.
3. **Limits accepted:**
   - expression buffer: 512 characters typical/max (final constant to tune with font);
   - variables: up to 30 named session variables;
   - history: up to 50 entries, persisted on SD;
   - graph: up to 3 real expressions in `x` (proposed; see open questions);
   - no dynamic allocation in the math/parser/solver/graph sampler.
4. **No matrices now.** Matrix literal syntax, determinant/inverse/RREF and a
   matrix screen are removed from the first implementation.
5. **Graph controls are buttons**, not drag gestures:
   pan arrows, zoom in/out, window editor, back.
6. **Mode tabs:** `NUM | OPS | TRIG | SYM | FUNC`.
7. **Keypad:** 5 columns × 7 rows = 35 keys per page, with keys shrunk vertically
   to make room for the 4-line editor. `FUNC` is a 2×4 action-button page.
8. **Display:** 4 visible lines, internally larger, soft-wrapped, scrolled with the
   four-arrow box strip on the left.
9. **Result display:** fixed single-line result/status strip below the editor and
   above the mode tabs.
10. **Apps integration:** add `CALCULATOR` to the Apps list. `Back` from the
    calculator main screen pops back to Apps; the Home gesture returns to Home
    with `APPS` selected.

### One required mockup correction

The current mockups show a `%` key on `NUM` and an inverted `=` key. Engineering
equations need a literal `=` in text (`solve(x^2 - 4 = 0, x)`), while evaluation
needs a separate **ENTER/EVAL** action.

Proposed resolution to adopt before implementation:

- `NUM` key `=` inserts a literal `=` character into the editor.
- Replace the `NUM` page `%` key with **ENTER** (inverted/primary action).
- `%` remains available on `OPS`.

This is the one deviation from the latest mockups; the mockups should be updated
to match once confirmed.

---

## 3. UX specification

### 3.1 Main screen geometry (480×800 panel)

Final mockup geometry:

| Region | Rect / height | Notes |
| --- | --- | --- |
| Header band | `y = 0..52` | black band, title `CALC` left, angle mode (`DEG`/`RAD`/`GRAD`) right |
| Editor | `x = 64..470`, `y = 60..316` | 4 text lines, 22px mono mockup type, line pitch 60px |
| Arrow strip | `x = 10..58`, 4 boxes, `y = 60..316` | Up, Down, Left, Right; each 48×61 px |
| Result/status strip | `x = 10..470`, `y = 324..364` | single-line result, error, or status; 22px bold |
| Mode tabs | `x = 10..470`, `y = 372..416` | 5 tabs, 88.8×44 px each, 4px gaps |
| Keypad area | `x = 10..470`, `y = 424..790` | 35 keys: 5×7, each ~88.8×48.9 px, 4px gaps |
| Bottom margin | `y = 790..800` | 10px |

The exact pixel numbers should be recomputed from the real generated font metrics
before coding, but the proportions and minimum touch target (44px) are fixed.

Visual language:

- black/white, square corners (no rounded rectangles);
- 2px borders on boxes/keys;
- inverted black-on-white or white-on-black for active tab / primary action;
- no cursor blinking (e-ink);
- no animations;
- redraw only when state changes, using normal fast refresh for interactive screens.

### 3.2 Editor model

A single logical expression buffer:

- `char buffer[kMaxExprChars]` (length + cursor byte index; ASCII/UTF-8 aware token
  insertion).
- Soft-wrapped into visual rows from monospaced advance width; `kEditorRows = 4`.
- Viewport has a starting visual row; cursor movement keeps cursor visible.
- Cursor is a visible vertical bar; no selection initially.
- Left/Right move by one character; Up/Down move by visual row preserving column
  (clamped to row length).
- Soft-wrap is the only scrolling model; no explicit newline key in the first
  phase. Long expressions wrap; systems use `{ ... }` syntax rather than lines.
- Tapping inside the text area maps row/column to the nearest buffer index.
- `DEL` deletes the character before the cursor.
- `AC` clears the buffer and result/status error.
- `ENTER` evaluates the current buffer.

Suggested constants:

- `kMaxExprChars = 512`
- max parser nesting: 32
- max AST nodes: 128
- max variables: 30
- history entries: 50

### 3.3 Keypad pages

All key labels insert text at the cursor unless marked **action**. Function keys
insert `name(` so the user completes the call. The mockup tables below are the
starting point.

#### NUM (default)

```text
7    8    9    DEL   AC
4    5    6    ×     ÷
1    2    3    +     −
0    .    x    ^     =
(    )    ,    ans   %           <- proposed: ENTER replaces %
π    e    sqrt ^2    !
sin  cos  tan  ln    log
```

- `×`, `÷`, `−`, `^2`, `π`, `!`, `%` normalize to canonical tokens/operations.
- `=` inserts literal `=` (for assignments/equations).
- Proposed `ENTER` evaluates.
- `x` inserts variable `x`; `ans` inserts previous answer.

#### OPS

```text
sqrt   cbrt   root   log    log2
ln     logb   exp    abs    sign
floor  ceil   round  mod    gcd
lcm    nCr    nPr    !      %
10^    e^     ^2     ^3     1/x
hypot  dms    toDeg  toRad  rand
randint ans   x      π      e
```

#### TRIG

```text
sin   cos   tan   asin  acos
atan  atan2 sec   csc   cot
sinh  cosh  tanh  asinh acosh
atanh sech  csch  coth  asech
acsch acoth DEG   RAD   GRAD
toDeg toRad dms   hypot 1/sin
1/cos 1/tan rad(  deg(  ans
```

- `DEG`, `RAD`, `GRAD` switch the global angle mode and are inverted when active.
- `1/sin`, `1/cos`, `1/tan` insert `(1/sin(` etc. or equivalent `csc(` alias.

#### SYM

```text
π    α    β    γ    δ
ε    θ    λ    μ    σ
φ    ω    Δ    Ω    τ
e    ∞    x    y    n
{    }    [    ]    (
;    ,    ≤    ≥    ≠
<    >    =    +    −
```

- Greek letters are variable insertions except reserved constants `π`, `τ`, `∞`.
- `{ }` are used for solve systems; `[ ]` are reserved for future list/matrix
  syntax (parse error until implemented, or insertable only when unused).
- `≤ ≥ ≠ < >` are comparison tokens (reserved for solve conditions/future).

#### FUNC (2×4 action buttons)

```text
SOLVE     GRAPH
HISTORY   VARS
ANGLE: DEG HELP
CLEAR     BACK
```

- `SOLVE`: inserts `solve(` at the cursor.
- `GRAPH`: opens the full-screen graph state using the current expression (or last
  graph expression if empty; see graph spec).
- `HISTORY`: opens history screen.
- `VARS`: opens variable list screen.
- `ANGLE: <mode>`: cycles `DEG → RAD → GRAD`; updates header immediately.
- `HELP`: opens multi-page textual help.
- `CLEAR`: clears editor/result (same effect as AC); label can stay CLEAR.
- `BACK`: returns to Apps (pop activity) after saving.

### 3.4 Main screen interaction states

1. **Editing:** taps on keypad insert/action; taps on arrows move cursor; taps in
   editor place cursor.
2. **Result/status strip:** shows:
   - `= 41.28064875` after numeric evaluation;
   - `θ = 0.7853981634` / `x = -2, 2` for assignments/solves;
   - `ERR: ...` on parse/eval errors (buffer preserved).
3. No modal keyboard popup; all input is from the fixed keypad and mode tabs.

### 3.5 Screen state machine

Single `CalculatorActivity` with internal screens, matching the Sudoku/Chess style
of keeping related screens in one activity where practical:

```text
Main (editor/keypad)
 ├── Graph ── WINDOW → WindowEdit → Graph
 ├── History
 ├── Vars
 ├── Help
 └── WindowEdit (opened from Graph)
```

Back behavior:

- `Main`: Back saves and calls `finish()` → returns to Apps.
- `Graph`: Back returns to Main, preserving expression and graph window.
- `History`: Back returns to Main; tapping an entry inserts its expression at the
  cursor (or replaces an empty buffer) and returns to Main.
- `Vars`: Back returns to Main; tapping a variable inserts its name at the cursor
  and returns to Main.
- `Help`: Back returns to Main.
- `WindowEdit`: Back cancels and returns to Graph; ENTER applies and returns to
  Graph.
- Home gesture from any state: save state/history, `ActivityManager.goHome()`
  mapping `Calculator` to `APPS`.

### 3.6 Graph screen

Layout from mockup:

| Region | Rect | Notes |
| --- | --- | --- |
| Header | `y = 0..52` | `GRAPH` left, curve count right |
| Plot box | `x = 10..470`, `y = 60..620` | 1-bit plot area, axes, dotted grid, ticks |
| Legend | overlay at top-left inside plot | `y = sin(x)`, `y = 0.15x^2 - 2` |
| Window strip | `x = 10..470`, `y = 628..668` | `X: -6 .. 6    Y: -4 .. 4` |
| Controls | `x = 10..470`, `y = 676..790` | 4×2 buttons |

Controls (4 columns × 2 rows):

```text
◀ pan   ▶ pan   ▲ pan   ▼ pan
ZOOM −   ZOOM +  WINDOW  BACK
```

- `◀ ▶ ▲ ▼`: pan by 10% of the current x/y span in the chosen direction.
- `ZOOM +` / `ZOOM −`: zoom by 1.25× around the window center.
- `WINDOW`: enter `WindowEdit`.
- `BACK`: return to Main.
- Redraw only on button release (or throttled hold); no continuous drag loop.

Expression input:

- `GRAPH` from Main opens graph for the current buffer.
- Multiple curves may be separated by `;` (proposed max 3):
  `sin(x); 0.15x^2 - 2`.
- A single expression is plotted as `y = <expr>`.
- If the buffer is empty, reuse the last graph expressions/window.
- Graph evaluates real `y` values only; domain/NaN gaps break the polyline;
  large jumps are clipped/avoided by segment clipping.

Window editing:

- `WindowEdit` reuses the main 4-line text renderer and keypad.
- The buffer contains four comma-separated values, initially
  `-6, 6, -4, 4` (xmin, xmax, ymin, ymax).
- ENTER validates: all finite, `xmin < xmax`, `ymin < ymax`; applies and returns
  to Graph; errors stay in WindowEdit with a message.
- `BACK` cancels edits.

Graph rendering:

- Sample one value per logical pixel column (or 2× supersample for detection),
  draw line segments clipped to the plot rect.
- Dotted grid every 2 units inside the window; solid axes and tick labels.
- Curves: solid for first, dashed for second/third so they remain distinguishable
  in 1-bit.
- Sampling is stateless/per-column: no full-screen point buffer required.
- Potential fast refresh cost is measured on device; redraw only on control action.

### 3.7 History screen

- Header `HISTORY` with item count.
- Up to 50 entries, newest first.
- Each row: expression text (small/wrapped as needed) and result line (bold).
- Tap entry: inserts expression at cursor in Main and returns to Main.
- `CLEAR`: clears history (confirmation optional; initial plan: direct clear with
  result-strip notice on return).
- `BACK`: returns to Main.
- Persisted to SD; entries survive OTA and sleep.
- Only successful evaluations are stored in history (errors show in result strip
  but do not pollute history).

### 3.8 Vars screen

- Header `VARS`.
- Lists assigned session variables (`name = formatted value`), sorted by name or
  insertion order (use insertion order for predictability).
- Tap variable: inserts its name at cursor in Main and returns.
- If none: centered textual `NO VARIABLES`.
- `BACK`: returns to Main.
- Variables are session-only (not persisted across app exit), unlike history.

### 3.9 Help screen

- Multi-page textual help, similar to Sudoku/Chess how-to screens.
- Pages (proposed):
  1. Basic editing and result strip.
  2. Operators, precedence, implicit multiplication, percent/factorial.
  3. Functions and angle modes.
  4. Variables, `ans`, `solve(...)`, and graph syntax (`;`, window values).
- `Back`/`Next` page controls; final page returns to Main.

---

## 4. Math engine specification

### 4.1 Value model and formatting

- Value type: `double`.
- Errors are explicit result codes; no exceptions (`-fno-exceptions` build).
- Domain errors (division by zero, `sqrt(-1)`, `log(<=0)`, `asin` out of
  `[-1,1]`, invalid factorial/combinatorics, domain invalid) produce a short
  error message and do not crash or produce silent NaN display.
- `∞` token parses to positive infinity; operations producing NaN/undefined
  infinity report an error.
- Formatting:
  - 12 significant digits maximum (`%.12g` equivalent, trimmed);
  - normalize `-0` to `0`;
  - use `e` exponent notation for very small/large values;
  - scientific/fixed thresholds tuned so ordinary results like `41.28064875`
    read naturally;
  - result strip auto-fits font size down to a minimum if a result/solve list is
    wider than the strip; if still too wide, compact/truncate with `…` in strip
    while history keeps the full text.
- `ans`:
  - initialized to `0`;
  - updated by successful top-level numeric results/assignments;
  - for `solve`, update to first root if any (documented in Help).

### 4.2 Lexical rules

- Whitespace ignored.
- Numbers: decimal (`12`, `0.5`, `.5`, `12.`), scientific notation (`2e-3`,
  `1.5E+4`).
- Identifiers:
  - reserved function/constant names matched longest-first;
  - single Latin/Greek letters are variables unless reserved (`x`, `y`, `θ`, …);
  - multi-letter non-reserved alphabetic runs split into single-letter variables
    for implicit multiplication (`xy` → `x*y`); unknown multi-letter identifiers
    that are not known functions/constants are not silently accepted as names;
  - `ans` is a reserved variable.
- Constants: `pi`/`π`, `e`, `tau`/`τ` (2π), `∞`/`inf`.
- Operators/relations: `+ - * / ^ ! % ( ) , ; { } = < > <= >= !=` and Unicode
  `× ÷ − ≤ ≥ ≠`.
- Normalization: display-friendly glyphs (`×`, `÷`, `−`, `π`, `θ`, `≤`, …) are
  converted to canonical ASCII/token forms inside the lexer, so the engine has
  one representation.
- `%` is postfix percent (`x% = x/100`); modulo is `mod(a,b)`.

### 4.3 Grammar and precedence (highest to lowest)

1. Primary: number, constant, variable, `( expr )`, function call `name(args...)`
2. Postfix: `!` factorial, `%` percent
3. Power: `^` (right-associative)
4. Unary `+` / `-`
5. Implicit multiplication and explicit `*`, `/` (left-associative)
6. `+`, `-` (left-associative)
7. Relations/equations: `=`, `<`, `>`, `<=`, `>=`, `!=` (only syntactically
   valid in solve/system arguments; top-level assignment is handled as a
   statement)

Rules to test carefully:

- `-2^2 = -4` (power binds tighter than unary minus);
- `2^-3 = 0.125`;
- `2^3^2 = 512` (right-associative);
- `2x`, `2(3+4)`, `(x+1)(x-1)`, `3sin(x)`, `2pi` work via implicit multiplication;
- `1/2x` is defined as `(1/2)*x` because implicit multiplication shares explicit
  multiplication's precedence and is left-associative;
- function calls require parentheses: `sin(x)`, not `sin x`;
- parentheses must balance; errors report an approximate character position.

### 4.4 Statements

Top-level evaluation supports:

1. Numeric expression: `2*pi*sin(pi/6) + log(100)`
2. Assignment: `θ = π/4` (LHS must be a single variable; `ans` cannot be assigned)
3. Solve: `solve(...)` (see below)

Assignments and solves produce a textual result for the result strip and history:

- assignment result: `θ = 0.7853981634`
- solve result: `x = -2, 2` (or `x = -2` for one root)
- no solution: clear status message, e.g. `NO ROOTS IN [-10, 10]`.

### 4.5 Function catalog and semantics

All functions take a fixed argument count unless noted; count errors are reported.

**Basic/complexity:**

- `abs(x)`, `sign(x)`, `min(a,b,...)`, `max(a,b,...)`
- `floor(x)`, `ceil(x)`, `round(x)` (half away from zero)
- `sqrt(x)`, `cbrt(x)`, `root(x, n)` (nth root of x; `x^(1/n)`)
- `exp(x)`, `ln(x)`, `log(x)` (base 10), `log2(x)`, `logb(b, x)` (base b)
- `mod(a, b)` = `a - b*floor(a/b)` (documented; floating point caveats apply)
- `gcd(a,b)`, `lcm(a,b)` (integer inputs only; start with two args, support
  variadic if straightforward)
- `nCr(n,r)`, `nPr(n,r)` (non-negative integers, `0 <= r <= n`, overflow protected)
- `hypot(a,b)`, `rand()` (uniform `[0,1)`), `randint(a,b)` (inclusive integers;
  error if non-integer or `a > b`)
- `dms(x)` (decimal degrees → packed `dd.mmss` numeric representation; documented as
  a convenience, not used for core math)
- `toDeg(x)` (radians → degrees), `toRad(x)` (degrees → radians), `rad(x)` alias
  of `toRad`, `deg(x)` alias of `toDeg`

**Trigonometric (angle mode-aware):**

- `sin`, `cos`, `tan`, `sec`, `csc`, `cot`
- `asin`, `acos`, `atan`, `atan2(y,x)`
- `sinh`, `cosh`, `tanh`, `sech`, `csch`, `coth`
- `asinh`, `acosh`, `atanh`, `asech`, `acsch`, `acoth`

Angle rules:

- In `DEG` mode, forward trig expects degrees; inverse trig returns degrees.
- In `RAD` mode, radians in/out.
- In `GRAD` mode, grads in/out (`1 grad = 0.9°`).
- Hyperbolic functions always use real arguments/radians; inverse hyperbolic
  results follow the active angle mode only where documented (or always radians
  for hyperbolic; freeze in tests before implementation).
- Explicit `toDeg`/`toRad`/`rad`/`deg` are unit conversions independent of mode.

**Random:**

- `rand()` / `randint(a,b)` use a small deterministic PRNG owned by the
  evaluation context. The Activity seeds it from `millis()` once at entry; host
  tests inject a fixed seed so results are reproducible.

### 4.6 Solver specification

First milestone: single-variable real equations.

Syntax:

```text
solve(expr)                    # expr = 0 for x
solve(expr, x)                 # expr = 0 for variable x
solve(lhs = rhs, x)
solve(lhs = rhs, x, lo, hi)
```

Example from mockup:

```text
solve(x^2 - 4 = 0, x)   ->  x = -2, 2
```

Algorithm (bounded, allocation-free):

1. Parse expression/relation, require exactly one free variable (default `x`).
2. Define `f(x) = lhs(x) - rhs(x)`.
3. Default interval `[-10, 10]` if `lo/hi` omitted; validate finite and `lo < hi`.
4. Sample the interval at a fixed number of points (e.g., 512):
   - record exact/near-zero samples (`|f| <= tolerance`);
   - detect sign changes between adjacent samples;
   - refine each sign-change bracket with bisection (60 iterations or tolerance
     `1e-10`) plus optional Newton polish.
5. Deduplicate roots within `1e-6`, sort ascending, cap result list (e.g., 8 roots
   in result strip; history stores full printed list up to formatting cap).
6. Report `NO ROOTS IN [lo, hi]` when none found; report expression/domain errors
   distinctly.
7. Document limitation: tangent/even-multiplicity roots between samples can be
   missed unless a sample lands near zero; symbolic solving is not provided.

Deferred solver extensions (after core and graph):

- linear systems `solve({eq1, eq2, ...}, {x, y, ...})` solved internally via
  basis-coefficient extraction + Gaussian elimination (no matrix UI);
- nonlinear systems via Newton iteration only if needed later.

`solve` is a statement form; using it as a nested numeric value inside another
expression is an error in the first phase.

---

## 5. Architecture and files

### 5.1 Module layout

All math and UI-geometry logic must be host-testable and freestanding
(no Arduino/GfxRenderer/HAL dependencies).

```text
src/activities/calculator/
  CalcValue.h/.cpp       value/error/result types + number formatting
  CalcLexer.h/.cpp       tokenizer + display-symbol normalization
  CalcParser.h/.cpp      Pratt/recursive-descent parser, AST pool, statements
  CalcBuiltins.h/.cpp    function/constant tables and implementations
  CalcSolver.h/.cpp      single-variable root finder (+ future linear system)
  CalcGraph.h/.cpp       window transforms, sampling, clipping/segments
  CalcLayout.h/.cpp      screen geometry, key pages, hit-testing (pure)
  CalcEditor.h/.cpp      buffer editing, soft wrap, cursor/scroll (pure)
  CalcStorage.h/.cpp     history/config persistence helpers
  CalcKeys.h             key labels/tokens/pages definitions (pure)
  CalcFonts.h/.cpp       generated calculator font registration/metrics
  fonts/                 generated 1-bit font headers (regular/bold cuts)
  CalculatorActivity.h/.cpp  Activity lifecycle, input state machine, drawing
  CalculatorDraw.h/.cpp  (optional) GfxRenderer drawing helpers for boxes/keys
```

Shared integration:

- `src/activities/apps/AppsActivity.*`: add a `CALCULATOR` row.
- `src/activities/ActivityManager.cpp`: `goHome` maps `Calculator` activity name
  to `HomeMenuItem::APPS` (games and calculator return to Apps on home gesture).
- `docs/plans/scientific-calculator.md`: this plan.
- `CHESS.md` / `SUDOKU.md` / maybe `CALCULATOR.md`: update user-facing docs once
  feature ships; document save files and limitations.
- `licenses/`: add font license notice (proposed NotoSansMono OFL source
  (IBMPlexMono's Google Fonts file lacks most Greek glyphs)).

### 5.2 Editor/keypad geometry rules

- One geometry source used for both drawing and hit-testing, like
  `SudokuScreens` / `ChessActivity`.
- Key tables are data (`KeyDef { label, insertText/action, inverted? }`) with
  explicit per-mode layout; all pages except FUNC use 5×7, FUNC 2×4.
- Hit-test every visible key/tab/arrow from the same `Rect` functions used to
  draw. Tests probe centers and boundaries; no gaps should route to a neighbor.
- Use `MappedInputManager` touch APIs (`wasScreenTapped`,
  `isScreenTouchHeld`, `swallowCurrentTouch`, etc.) consistent with Sudoku/Chess.
- Long-press/held repeat on arrow boxes (initial delay then repeat, throttled);
  no continuous repaint when state does not change.

### 5.3 Fonts and text rendering

Mockups use a clean monospaced metric with math/Greek coverage. Device uses
generated 1-bit cuts from **NotoSansMono** (SIL OFL; IBMPlexMono's Google Fonts
file lacks most Greek glyphs) covering:

- ASCII;
- Greek letters used by `SYM`;
- `× ÷ − ≤ ≥ ≠ ∞ π τ Ω Δ`;
- optionally arrow glyphs if not drawn procedurally (arrow strip is likely drawn
  as primitive triangles; tabs/buttons text only).

Plan:

- generate regular and bold cuts at the sizes the layout needs (e.g., ~14, 18,
  22 px or derive from real metrics);
- register once in `onEnter()` / `CalcFonts::ensureFonts()`;
- save the font generation script/config and license notices;
- add a host gate/test or build-time sanity check that every key label fits its
  key cell (CrossPlay's calculator `label_fit` lesson: a missing glyph renders as
  nothing, not a box).

### 5.4 Drawing and refresh

- Use `GfxRenderer` direct drawing like Sudoku/Chess custom surfaces.
- `renderer.clearScreen()` + draw + `displayBuffer(HalDisplay::FAST_REFRESH)`
  (confirm existing helper/default behavior in implementation).
- No expensive full-screen repeated draws for cursor blink or hold repeats;
  schedule redraws only after a state change.
- Graph redraw is the heaviest operation (~480 samples × curves + segments);
  measure on device and keep pan/zoom redraws button-driven.

### 5.5 Storage

Keep app state out of CrossPoint settings. Use SD files next to the other games:

```text
/.crosspoint/calc.hist   # versioned history; up to 50 entries
/.crosspoint/calc.cfg    # versioned angle mode + graph window (and last graph expr)
```

- Versioned text format; parse defensively; truncated/corrupt files fall back to
  defaults without crashing (same rule as Sudoku/Chess saves).
- History line escaping/field rules must reject malformed entries; load line by
  line via `HalFile` to avoid a large temporary heap buffer where possible.
- Persist on `onExit()` / sleep / home gesture and after history/clear/angle/window
  changes; OTA does not touch SD data.
- Variables are session-only; no save file needed.

### 5.6 Activity lifecycle

- `CalculatorActivity` created via `makeUniqueNoThrow`, owned by ActivityManager.
- No network, no background tasks, no timers beyond input hold repeat.
- `onEnter`: register fonts, load history/config, initialize angle mode and
  keypad page, reset screen to Main; seed PRNG.
- `onExit`: save dirty history/config (including sleep).
- `handleHomeGesture`: save state and cancel nothing (no long-running work); return
  false so Home navigation proceeds.
- Back key handled per state machine above.
- `preventAutoSleep()` not needed (no long operations; graph redraw short).

---

## 6. Memory / flash / performance budgets

Baseline at plan time: X4 Pro firmware ~5.45 MB of 6.55 MB app slot (~1.1 MB
headroom), internal RAM ~115 KB used of 327 KB statically.

Calculator estimates (to verify after implementation):

- Math engine/parser/solver/graph: no heap, fixed workspace; AST pool ~2–4 KB,
  buffer ~0.5–1 KB, evaluator context ~1–2 KB (Activity-owned or stack-bounded).
- Activity state + history fixed array: target < 16 KB heap while open; freed on
  exit. History max 50 entries with bounded expr/result strings.
- Font cuts: likely tens of KB flash total; measure and record in firmware size
  history; keep only cuts actually used.
- Graph rendering uses existing framebuffer; avoid per-curve point buffers; draw
  segments incrementally or fixed small sample scratch.
- No new FreeRTOS tasks; no network/wifi; e-ink refresh dominates input latency.
- Add build size measurement to verification and record actual numbers.

---

## 7. Testing and verification

Add `test/calculator/` to `test/CMakeLists.txt` (gtest, same pattern as
`test/chess`).

### 7.1 Engine tests

- Lexer: numbers/scientific notation, constants, Unicode normalization, unknown
  identifiers, single-letter variable splitting, `ans`.
- Parser: every precedence rule, right-assoc `^`, unary minus vs power, implicit
  multiplication, function argument counts, nested parens, assignment, relation,
  max-depth/max-node failures, error positions.
- Evaluator: arithmetic, domain errors, `%`, `!`, trig in DEG/RAD/GRAD,
  hyperbolic, logs/roots, combinatorics, gcd/lcm, mod, random determinism,
  `∞`, `ans`, variables/assignment.
- Formatting: 12-significant-digit output, scientific notation thresholds, `-0`,
  NaN/infinity rejection, result fitting constraints.
- Solver: known roots (`x^2 - 4`, linear, trig in interval), no-root case,
  endpoint roots, invalid interval, domain errors, root dedupe/sort/cap.
- Graph sampler: coordinate transform, clipping, out-of-domain gaps, multiple
  curves, discontinuity behavior.
- Editor: insert/delete/cursor left/right/up/down, soft wrap, scroll invariants,
  max length, tap-to-index.
- Layout: key/page geometry inverse, key label fit for every key in every mode,
  arrow/tab hit rects.
- Storage: roundtrip history/config, version rejection, corrupt/truncated input.

### 7.2 Build and device checks

- `pio run -e x4pro-gh_release` succeeds; record app/firmware size.
- Host tests via `ctest --test-dir build/test -R "Calc"` (and full existing
  chess/sudoku checks unaffected).
- Manual device checks (human):
  - typing long expressions, wrapping, 4-line scroll, arrow hold;
  - keypad target hits at edges/gaps;
  - evaluation errors and result strip readability;
  - angle mode behavior;
  - history persistence across sleep/reboot/OTA;
  - graph pan/zoom/window readability and refresh latency;
  - Home/Back navigation via Apps;
  - no ghosting/flicker regressions in existing reader/games.

---

## 8. Milestones

### M0 — Plan and mockup alignment (current)

- [x] Branch `feat/scientific-calculator` created.
- [x] Plan document (this file).
- [ ] Resolve mockup correction: `=` insert + `ENTER` evaluate key.
- [ ] Confirm open questions in section 10.

### M1 — Math engine core

- [x] Value/error/formatting, lexer, parser/AST, evaluator, builtins, variables.
- [x] Host tests for lexer/parser/eval/format/errors.
- [x] No UI changes yet.
- Acceptance: all core unit tests pass; engine freestanding and allocation-free.

Implemented in `src/activities/calculator/Calc{Value,Lexer,Builtins,Parser,Engine}.*`,
with `test/calculator/CalcEngineTest.cpp` (10 test cases). `solve(...)` parses as
`StatementKind::Solve` and reports `Unsupported` until M3.

### M2 — Calculator app and editor

- Create activity/files, calculator font cuts, layout/geometry, editor buffer,
  main UI (4-line editor, arrow strip, result strip, tabs, 5×7 keypad, FUNC page).
- Basic evaluation flow, AC/DEL/ENTER, mode tabs, keypad insert/action behavior.
- History storage/screen, angle mode, Vars/Help basic screens.
- Add `CALCULATOR` to AppsActivity.
- Acceptance: builds; can enter/evaluate/assign expressions, scroll 4-line editor,
  use all tabs; manual device sanity check.

### M3 — Solver

- Single-variable numeric solver + `solve(...)` statement/result formatting.
- History integration; tests for roots/no-root/domain/limits.
- Acceptance: mockup solve example works; interval/error behavior pinned by tests.

### M4 — Graph

- `CalcGraph` sampler/window transforms/clipping.
- Graph screen, button controls, legend, dotted grid/axes/ticks.
- WindowEdit reuse of editor/keypad; multi-curve `;` support.
- Acceptance: graph examples plot correctly, buttons pan/zoom/window/back work on
  device; performance measured.

### M5 — Polish and handoff

- Linear system solve (optional/deferred if scope permits), Help pages, Vars polish,
  result overflow handling, persistence edge cases, docs (`CALCULATOR.md`, update
  Apps docs), license/font notices.
- Full firmware build/tests, size check, manual hardware verification by human,
  firmware-handoff checks.

---

## 9. Risks and mitigations

1. **Font glyph/width failures** — missing glyphs draw as nothing; every key label
   and expression character must be covered. Mitigate with generated cuts and a
   host label/glyph coverage test.
2. **E-ink input latency / repaint cost** — holding arrows or panning graphs can
   flood refreshes. Mitigate with throttling, redraw-on-change, device timing.
3. **Numeric solver expectations** — users may expect exact/symbolic solving or
   all roots of transcendental equations. Mitigate with documented numeric
   interval semantics and clear no-root/unsupported messages.
4. **Double formatting artifacts** — `0.1+0.2-0.3` shows binary residue. Accepted
   trade-off; formatter trims/scientific notation; documented.
5. **Result strip overflow** — root lists/large numbers exceed single line.
   Mitigate with 12 significant digits, font fitting, compact/truncate strip while
   history stores full entry.
6. **Firmware slot/RAM pressure** — current ~1.1MB flash headroom but fonts and
   code still need budgeting; measure build and Activity heap; avoid extra tasks
   and dynamic allocations.
7. **Text editing complexity** — soft wrap/cursor/tap mapping interplay. Mitigate
   with pure `CalcEditor` module and host invariants tests.
8. **Recursion/stack on ESP32** — parser/evaluator recursion must be depth-capped
   and avoid large stack locals; fixed workspace in Activity.
9. **Touch-only device** — X4 Pro has no full physical keypad; this app is
   touch-first like Chess. Other button-only boards may compile but not provide a
   usable keypad unless mapped later.

---

## 10. Open questions to settle before coding

1. **ENTER key**: approve replacing `NUM` `%` with `ENTER` (with `=` inserting
   literal `=` and `%` remaining on `OPS`), or choose another key placement.
2. **Apps row order**: proposed `CALCULATOR`, `SUDOKU`, `CHESS`; confirm order.
3. **Graph multi-curve syntax**: proposed `;` separator, max 3 curves.
4. **Solve defaults**: proposed default interval `[-10, 10]`, optional `lo, hi`,
   max 8 displayed roots, sorted/deduped.
5. **Window edit format**: proposed four comma-separated values `-6, 6, -4, 4`.
6. **`dms(x)` semantics**: keep as displayed/packed convenience
   (`dd.mmss` numeric) or drop the key from the first implementation.
7. **History path/caps**: proposed `/.crosspoint/calc.hist` 50 entries; variables
   session-only; `calc.cfg` stores angle mode + graph window/last graph expr.
8. **Font source/licensing**: proposed IBMPlexMono cuts from existing OFL source
   config; confirm it is acceptable to add generated font headers + notice.
9. **Angle default**: `DEG` (mockup/plan default); confirm.
10. **Result strip behavior**: confirm `=` / `ENTER` split and result formatting
    for root lists (fit/truncate with full history).

---

## 11. Implementation progress

- **M1 complete:** engine core, formatting, parser/evaluator, builtins, variables, errors; host suite `CalcEngineTest`.
- **M2 complete:** `CalcFonts` (IBMPlexMono 6/8/10 cuts), `CalcKeys`, `CalcLayout`, `CalcEditor`, `CalcStorage`, `CalculatorActivity` with 4-line editor, arrow strip, result strip, mode tabs, 5x7 keypad pages, FUNC actions, history/Vars/Help screens, angle mode and SD persistence; `CALCULATOR` added to APPS.
- **M3 complete:** `CalcSolver` single-variable root finder (`solve(...)`) with interval/default behavior, root list formatting and tests.
- **M4 complete:** `CalcGraph` window/pan/zoom/grid/sampling helpers, full-screen graph screen with button controls, legend, dotted grid/axes/ticks, multi-curve `;` support, textual window edit, and explicit `y = f(x)` / `x = g(y)` curve modes (vertical lines such as `x = 3`).
- **Adopted defaults:** `=` inserts literal `=` and `ENTER` evaluates (NUM `%` replaced, `%` stays on OPS); Apps order `CALCULATOR, SUDOKU, CHESS`; graph `;` up to 3 curves; solve default `[-10, 10]` and max 8 roots; window text `-6, 6, -4, 4`; config `/.crosspoint/calc.cfg`, history `/.crosspoint/calc.hist`; variables session-only; IBMPlexMono cuts (existing `licenses/fonts.txt` notice); DEG default.
- **M5 tooling/docs/tests complete:** `CalcStorageFormat` extraction + storage roundtrip/corruption tests, `CalcFontTest` glyph-coverage/key-label-fit gate, `CALCULATOR.md`, `SUDOKU.md` updates, NotoSansMono font notice and regeneration script/README (`scripts/gen_calc_fonts.py`).
- **Deferred:** matrix domain/UI, complex numbers, statistics/calculus. Linear equation systems are supported inside `solve(...)` with semicolon-separated equations (up to 6 unknowns, linearity checked).
- **Pending human/handoff:** manual X4 Pro device verification and the mandatory independent review/firmware-handoff round (reviewers/hardware not available in this agent session).

## 11. Definition of done

- All engine/UI/layout/storage host tests pass; no heap in math modules.
- Firmware builds for X4 Pro under the existing app slot limit and recorded size.
- Main screen matches agreed mockup (4-line editor, arrow strip, result strip,
  tabs, 35-key pages, FUNC actions) after the ENTER-key correction.
- `APPS → CALCULATOR` works; Back/Home navigation behaves as specified.
- Expressions, functions, variables, assignments, angle modes, history, solver,
  and graph work on device.
- Persistence survives sleep/reboot/OTA; corrupt files fail safe.
- Manual hardware testing completed by the human before PR; docs/licenses updated.
