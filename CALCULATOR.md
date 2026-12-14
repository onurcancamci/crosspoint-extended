# Calculator

A text-first scientific calculator and grapher in the firmware, reachable from
**APPS → CALCULATOR**. It is compiled in, so it ships over OTA with the rest of
the fork.

## Layout and controls

- **4-line editor** with soft wrapping, scrolling, cursor bar and a scroll
  indicator. The four boxes on the left move the cursor (up/down/left/right by
  visual rows and characters); tap inside the text to place the cursor.
- **Result/status strip** below the editor: shows `= result`, assignment results,
  solve roots, or `ERR: ...` messages.
- **Mode tabs:** `NUM`, `OPS`, `TRIG`, `SYM`, `FUNC`.
  - `NUM`: digits, DEL/AC, operators, parentheses, comma, `ans`, `π`, `e`,
    `sqrt`, powers, factorial and common trig/log shortcuts.
  - `OPS`: roots, logs, rounding, gcd/lcm, combinatorics, modular arithmetic,
    angle conversions, random and constants.
  - `TRIG`: trig/hyperbolic functions and inverses, plus `DEG`/`RAD`/`GRAD`.
  - `SYM`: Greek variables, `π`/`τ`/`e`/`∞`, brackets, separators and relations.
  - `FUNC`: `SOLVE`, `GRAPH`, `HISTORY`, `VARS`, `ANGLE`, `HELP`, `CLEAR`, `BACK`.
- **`=` inserts a literal `=`** (for assignments and equations); **`ENTER`**
  evaluates the editor buffer. `%` is on the `OPS` page.

## Notation

Expressions are plain text, not 2D typeset mathematics:

```text
2*pi*sin(pi/6) + log(100) + sqrt(16)
a = 5
θ = π/4
50%
5!
```

- Multiplication is `*` or implicit: `2x`, `2(3+4)`, `3sin(30)`, `2pi`.
- `^` is right-associative; power binds tighter than unary minus (`-2^2 = -4`).
- Variables are single Latin/Greek letters plus `ans`; `xy` means `x*y`.
- `log(x)` is base 10; `ln(x)` natural; `log2(x)` base 2; `logb(base, x)` any
  base. `root(x, n)` is the nth root.
- Angle mode (`DEG`, `RAD`, `GRAD`) affects forward/inverse trig; hyperbolic
  functions use real arguments and radians.
- Errors (syntax, unknown variable, division by zero, domain, overflow) preserve
  the expression and appear in the result strip.

## Solving

```text
solve(x^2 - 4 = 0, x)          -> x = -2, 2
solve(x^2 - 4, x)              -> same (expression = 0)
solve(sin(x) = 0, x, 0, 2*pi)  -> roots in interval (RAD mode)
solve(y^2 - 9, y)              -> y = -3, 3
```

### Linear equation systems

Use semicolons inside `solve(...)` for a square linear system. Unknown variables
are detected from the equations and sorted by name:

```text
solve(a + 5b = 10; 10a + b = 51)    -> a = 5, b = 1
solve(x + y + z = 6; x - y = 0; z = 2) -> x = 2, y = 2, z = 2
```

The engine checks that the system is linear (nonlinear systems report
`SYSTEM NOT LINEAR`), supports up to 6 unknowns, and reports
`NO UNIQUE SOLUTION` for singular systems. Every equation needs an `=`.

For a single variable, the solver is numeric: it scans the interval (default
`[-10, 10]`, up to 8 displayed roots), finds sign changes and refines them by
bisection. Tangent or even-multiplicity roots between samples can be missed;
symbolic solving and nonlinear equation systems are not implemented.

## Graph

`FUNC → GRAPH` opens a full-screen graph of the current expression. Multiple
curves can be separated by `;` (up to 3), e.g.:

```text
sin(x); 0.15x^2 - 2
```

Bare expressions are plotted as `y = f(x)`. An explicit `y = f(x)` also works,
and `x = g(y)` draws a sideways curve — `x = 3` is the vertical line at x = 3:

```text
y = sin(x); x = 3
```

General implicit equations such as `x^2 + y^2 = 25` are not supported.

- Buttons: pan arrows, `ZOOM −`, `ZOOM +`, `WINDOW`, `BACK`.
- `WINDOW` opens a text editor for four comma-separated values:
  `xmin, xmax, ymin, ymax` (initial `-6, 6, -4, 4`). `ENTER` applies, `BACK`
  cancels.
- Graphs use a dotted grid, solid axes, tick labels, solid first curve and
  dashed subsequent curves. Only real `y` values are plotted.

## History, Vars, Help

- **History:** newest first, up to 50 entries; tap an entry to insert its
  expression back into the editor; `CLEAR` empties history; `BACK` returns.
- **Vars:** current session variables; tap one to insert its name.
- **Help:** four-page textual reference.

## Persistence

```text
/.crosspoint/calc.cfg    # angle mode and graph window
/.crosspoint/calc.hist   # last 50 expression/result entries
```

Versioned text files; corrupt/truncated files are ignored safely. Firmware OTA
does not touch the SD card, so both survive updates. Variables are session-only
and are not persisted.

## Deliberate limits

- No matrices/matrix UI in this version.
- No complex numbers, symbolic CAS, implicit 2D plots, statistics lists, or
  numeric calculus yet.
- Expression buffer is limited to 512 bytes; history expression/result text is
  bounded for display.
- Touch-first, targeting X4 Pro like Chess.

## Tests

```bash
cmake -S test -B build/test -DCMAKE_BUILD_TYPE=Release
cmake --build build/test --target CalcEngineTest CalcUiTest CalcFontTest
ctest --test-dir build/test --output-on-failure -R Calc
```

Covers parser/evaluator/functions/solver/graph math/storage format, editor and
layout geometry, and glyph coverage/key-label fit against the generated fonts.
