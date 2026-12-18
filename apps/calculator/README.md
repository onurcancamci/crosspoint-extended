# Calculator

Calculator is a standalone SD-card native app built from `apps/calculator/`
against the CrossPoint app SDK. Build it and copy the binary to
`/Apps/calculator.bin` on the device SD card; launch it from **Home → APPS →
Calculator**.

```bash
python3 scripts/build_app.py apps/calculator
# → apps/calculator/build/calculator.bin
```

Nightly releases attach this app as `calculator-abi2-1.bin` (named
`<app>-abi<required_abi>-<app_version>.bin` from its `cp_app_metadata`, never
from the firmware version). Copy either the built `.bin` or the release asset to
`/Apps/` on the SD card.

A text-first scientific calculator, solver, CAS-lite and grapher. It uses the
app SDK framebuffer over FreeInkUI's `DisplayTarget` and the generated
`calc_6_regular`, `calc_8_regular`, `calc_8_bold`, `calc_10_regular` and
`calc_10_bold` app `BitmapFont` cuts (no Toybox UI font cuts). The calculator
engine, editor, layout and storage-format code are under `apps/calculator/`;
`font-src/` holds the EpdFont generator inputs for the app-ready font cuts.

## Layout and controls

- **4-line editor** with soft wrapping, scrolling, cursor bar and a scroll
  indicator. The four boxes on the left move the cursor (up/down/left/right by
  visual rows and characters); tap inside the text to place the cursor.
- **Result/status strip** below the editor: shows `= result`, assignment results,
  solve roots/intervals, definitions or `ERR: ...` messages.
- **Top tabs:** `NUM`, `OPS`, `TRIG`, `SYM`, `FUNC`.
  - `NUM`: digits, DEL/AC, operators, parentheses, comma, `ans`, `π`, `e`,
    `sqrt`, powers, factorial and common trig/log shortcuts.
  - `OPS` inner tabs: `BASIC` (roots/logs/rounding/gcd/lcm/combinatorics),
    `CALC` (deriv, integral, sum, prod, limit, solve, CAS), `STAT`
    (statistics/regression/distributions), `MAT` (matrices/vectors), `UNITS`
    (units and physical constants), `PROG` (bases/bitwise/number theory),
    `FIN` (TVM/finance).
  - `TRIG` inner tabs: `CIRC`, `HYPER`, `ANGLE` (`DEG`/`RAD`/`GRAD` and
    conversions).
  - `SYM` inner tabs: `abc`, `ABC`, Greek lower/upper, `CONST`, `DELIM`, `REL`.
  - `FUNC` inner tabs: `ACTIONS` (SOLVE, GRAPH, HISTORY, VARS, FUNCS, HELP,
    CLEAR, BACK), `DEFS` (function templates), `FORMAT` (AUTO/FRAC/FIX/SCI/ENG,
    DEC/HEX/BIN/OCT, digits, polar complex, 32/64-bit width, DEG angle),
    `HELP` (paged syntax reference).
- **`=` inserts a literal `=`** (for assignments and equations); **`ENTER`**
  evaluates the editor buffer. `%` is on `OPS → BASIC`.
- The header shows the active angle mode and the base mode when it is not DEC.

## Notation

Expressions are plain text, not 2D typeset mathematics:

```text
2*pi*sin(pi/6) + log(100) + sqrt(16)
a = 5
rate = 0.05
θ = π/4
50%
5!
```

- Multiplication is `*` or implicit: `2x`, `2(3+4)`, `3sin(30)`, `2pi`.
- `^` is right-associative; power binds tighter than unary minus (`-2^2 = -4`).
- Single-letter and multi-letter identifiers work (`x`, `rate`, `theta`, `x1`).
  Assigned variables take priority over unit/constant names; reserved constants
  (`pi`, `e`, `tau`, `inf`, `ans`, `i`, `true`, `false`) cannot be assigned.
  Old single-letter behaviour remains available through variable names.
- Implicit multiplication is same precedence as `*`, left-associative
  (`1/2x = (1/2)*x`).
- Relations `< > <= >= !=` and logical/bitwise `and or xor not`, shifts `<< >>`
  work in expressions; comparisons yield booleans.

### Exact numbers, complex numbers and formats

- Integer and finite decimal literals use normalized 64-bit rational arithmetic
  while the result fits; overflow falls back to double.
- `i` is the imaginary unit. Complex arithmetic, `abs`, `re`, `im`, `conj`,
  `arg`, `polar`, and principal branches of `sqrt`, `exp`, `ln`, `log`, trig,
  inverse trig and hyperbolic functions are supported. `polar(z)` returns
  `{magnitude, angle}`.
- Result formats: `AUTO` (decimal), `FRAC` (`p/q`), `FIX`, `SCI`, `ENG`, plus
  `DEC`/`HEX`/`BIN`/`OCT` base display and optional polar complex display.
- List literals `{1, 2, 3}` support indexing (1-based), inclusive slicing
  (`list[2:4]`), concatenation with `+`, element-wise subtraction/multiply, and
  scalar arithmetic. Matrices use `[1, 2; 3, 4]` (row vector `[1, 2, 3]`).

### Units and physical constants

- Unit literals: `5 m`, `100 km/h`, `25 degC`; conversion with `to` or
  `convert(5, m, ft)`: `5 m to ft`, `100 km/h to m/s`, `25 degC to degF`.
- SI base dimensions with prefixes and derived units (length, mass, time,
  current, temperature, amount, luminous intensity; N, J, W, Pa, Hz, V, A, ohm,
  F, H, T, Wb, S, L, eV, mph, ...). Affine temperatures are converted through
  kelvin.
- Physical constants include `c`, `G`, `gravity`/`g0`, `hbar`, `h_P`/`planck`,
  `k_B`, `N_A`, `R`, `eV`, `epsilon0`, `mu0`, `alpha`, `m_e`, `m_p`.
  `h` and `g` resolve as units (hour, gram) when no variable overrides them.
- Dimension mismatch reports `ERR: UNIT MISMATCH`.

### Bases, programmer and number theory

- Literals `0x...`, `0b...`, `0o...`; bitwise functions `and(...)`,
  `or(...)`, `xor(...)`, `not(...)` and infix `and or xor not`, shifts
  `<< >>` / `shl`/`shr`, rotations `rotl`/`rotr`.
- `hex(x)`, `bin(x)`, `oct(x)`, `dec(x)` return formatted text values
  (`"0xFF"`, `"0b1010"`, ...); `PROG` includes `A–F` digit keys and
  `FORMAT` toggles 32/64-bit display width (`BIT`).
- Number theory: `isprime`, `primefactors`, `divisors`, `totient`, `primepi`,
  `nextprime`, `prevprime`, `modinv`, `modpow`, `fib`, `lucas`; special
  functions `gamma`, `lgamma`, `erf`, `erfc`, `beta`.

## Solving

```text
solve(x^2 - 4 = 0, x)          -> x = -2, 2
solve(x^2 - 4, x)              -> same (expression = 0)
solve(sin(x) = 0, x, 0, 2*pi)  -> roots in interval (RAD mode)
solve(x^3 - 6x^2 + 11x - 6 = 0, x) -> roots 1, 2, 3
solve(x^2 + 1 = 0, x)          -> complex roots 0 ± i
solve(x^3 - 8 = 0, x, 2.1)     -> guess/Newton mode
solve(x^2 - 4 < 0, x)          -> interval (-2, 2)
```

### Linear and nonlinear systems

Use semicolons inside `solve(...)` for a square system. Unknown variables are
detected and sorted by name:

```text
solve(a + 5b = 10; 10a + b = 51)    -> a = 5, b = 1
solve(x + y + z = 6; x - y = 0; z = 2) -> x = 2, y = 2, z = 2
solve(x*y = 6; x + y = 5)           -> Newton solution
solve(A*X = B, X)                   -> matrix/vector linear solve
```

Linear systems use Gaussian elimination up to 10 unknowns; singular systems
report `NO UNIQUE SOLUTION`, nonlinear systems use bounded multi-start Newton
and report `NO CONVERGENCE` if no root is found.

### Single-variable solver

- Polynomial extraction solves linear/quadratic equations in closed form and
  uses rational root search + Durand-Kerner for higher-degree/complex roots up
  to degree 30.
- Real roots are found by dense sampling, bisection, tangent/even-multiplicity
  local-minimum detection and optional guess Newton mode (`solve(expr, x,
  guess)` or interval `solve(expr, x, lo, hi)`).
- Inequality solving supports polynomial/rational forms and returns intervals.

## Calculus

Numeric functions available in the editor and `OPS → CALC`:

```text
deriv(sin(x), x, 0)            # central difference + Richardson
nderiv(x^3, x, 2)
integral(x^2, x, 0, 3)        # adaptive Simpson
sum(k^2, k, 1, 10)
prod(k, k, 1, 5)
limit(sin(x)/x, x, 0)         # two-sided numeric limit; optional side arg
```

The limits report `NO LIMIT` when sides disagree or no finite limit exists.

## Lists, statistics and finance

```text
mean({1,2,3,4})  median  mode  stdev  stdevp  variance  varp  sort
linreg({1,2,3},{2,4,6})     -> {slope, intercept}
quadreg({1,2,3},{1,4,9})    -> {a, b, c} for ax^2 + bx + c
expreg / logreg / corr / covar
normalpdf(x[,mu,sigma])  normalcdf(...)  invnorm(p[,mu,sigma])
binompdf(k,n,p)  binomcdf(k,n,p)
pv fv pmt nper rate npv irr
poissonpdf(k,lambda)  poissoncdf(k,lambda)
geompdf(k,p)  geomcdf(k,p)
amort(rate,nper,pv) -> {payment, totalInterest, totalPaid}
amortrow(rate,nper,pv,period) -> {payment, interest, principal, balance}
```

`normalcdf` accepts 1–4 arguments (`x`; `lo,hi`; `x,mu,sigma`; or
`lo,hi,mu,sigma`). Finance functions use standard TVM sign conventions; `rate`
and `irr` use bounded Newton/bisection.

## Matrices and vectors

```text
det([1,2;3,4])  inv  transpose  trace  rank  rref  identity(n[,m])
dim  rows  cols  dot  cross  norm  mat power (integer exponents)
A = [1,2;3,4]
B = [5;6]
solve(A*X = B, X)
```

Matrix/list operations accept rational/complex elements and enforce dimension
checks; singular inverses report `NOT INVERTIBLE`. Caps: 99×99 matrices,
999-entry lists, 16 live list slots and 10 live matrix slots in the workspace.

## CAS-lite (symbolic)

The same editor exposes a bounded symbolic layer over exact rationals:

```text
simplify(x + 0)          -> x
simplify(2*x + 3*x)      -> 5*x
simplify((x^2 - 1)/(x - 1)) -> x + 1
expand((x + 1)^2)        -> x^2 + 2*x + 1
factor(x^2 - 1)          -> (x - 1)*(x + 1)
diff(x^3 + 2*x, x)       -> 3*x^2 + 2
diff(sin(x), x)          -> cos(x)
diff(log(x), x)          -> 1/(x*ln(10))
diff(sec(x), x)          -> sec(x)*tan(x)
integrate(x^2, x)        -> 1/3*x^3
integrate(sin(2*x), x)   -> -1/2*cos(2*x)
integrate(ln(x), x)      -> x*ln(x) - x
integrate(1/(x^2+1), x)  -> atan(x)
integrate(1/sqrt(1-x^2), x) -> asin(x)
```

Symbolic limits use substitution, rational cancellation and bounded L’Hôpital
steps before falling back to the numeric limiter, e.g.
`limit((1 - cos(x))/x^2, x, 0) -> 1/2`.

Supported integration covers polynomial, linear-inner-function and simple
power forms; unsupported integrals report `ERR: UNSUPPORTED` rather than a
wrong result. Limits: fixed CAS tree budget (512 nodes) and no arbitrary
precision.

## User functions and persistence

- Named variables (`rate`, `x1`, `theta`) and user functions:
  `f(x) = x^2 + 1`, `g(x,y) = x*y + 2`. `f(x)` inserts a call; variables are
  restored after calls (shadowing parameters only inside the call). Nested
  user-function calls work up to 4 active frames; deeper recursion reports
  `TOO COMPLEX`.
- `FUNC → VARS`: shows names and typed values; tap inserts a name; each row has
  a `DEL` cell for per-item delete; `CLEAR` clears all variables.
- `FUNC → FUNCS`: lists defined functions; tap inserts `name(`; each row has
  `DEL`; `CLEAR` removes all definitions.
- `FUNC → FORMAT`: number format, base display, digits and complex polar mode;
  angle mode is on `TRIG → ANGLE`. Header shows base mode when active.

Persistent files on SD (versioned text, safe-fail on corrupt/truncated input):

```text
/.crosspoint/apps/calculator/calc.cfg    # angle mode, graph window, format/base/bit/polar/grid
/.crosspoint/apps/calculator/calc.hist   # last 50 expression/result entries
/.crosspoint/apps/calculator/calc.vars   # typed variables and user functions
```

The app creates `/.crosspoint/apps/calculator/` through `cp_storage_mkdir` and
ignores legacy files at `/.crosspoint/calc.*`. Six-field `calc.cfg` files remain
readable inside the app folder; optional trailing format and grid fields are
validated and invalid values ignored. Variable lines carry a
type tag (`#d/#r/#c/#b/#l/#m/#u/#s`); untagged older lines still load. Symbolic
values reload through the CAS simplifier; text values are transient and are not
persisted. Variable definition lines are capped at 192 bytes and each value is
formatted into a 128-byte buffer, so larger list/matrix values are dropped on
save. Variables/functions load on entry and save on exit and Back. Firmware
updates do not touch the SD card, so saves survive OTA.

## Graph

`FUNC → GRAPH` opens a full-screen plot of curves separated by `;` (up to 10).
Supported plot forms:

```text
sin(x); 0.15x^2 - 2        # y = f(x)
y = sin(x)                 # explicit y = f(x)
x = 3                      # x = g(y) / vertical line
(sin(t), cos(t))           # parametric using t, 0..2π
r = 1 + cos(theta)         # polar using theta
x^2 + y^2 = 25             # implicit contour
x^2 - 4 < 0                # inequality shading
seq(n^2, n, 1, 12)         # sequence points (n, a_n)
```

- Controls (16 cells, minimum 44px): pan arrows, `ZOOM -`, `ZOOM +`, `WINDOW`
  (4 comma-separated values), `FIT`, `TABLE`, `TRACE`, `ANALYZE`, `CURVE`
  (cycle active curve), `SETTINGS`, `BACK`.
- `SETTINGS` provides independent X/Y zoom in/out, grid on/off, trig window
  preset (`-2π..2π`, `-2..2`), and fit/reset.
- Tapping the plot sets a trace for the active curve (function or sequence) and
  shows values in the status strip.
- `TABLE` shows sampled rows for the active curve (`y=f(x)`, `x=g(y)` or
  sequence) with swipe/`NEXT`; `ANALYZE` computes real roots, intersections
  with another `y=f(x)` curve, sampled extrema and the definite integral over
  the x window for the active `y = f(x)` curve.
- Graphs use a dotted grid, solid axes, tick labels, solid first curve and
  dashed subsequent curves. Only real numeric values are plotted; complex,
  unit and undefined results are skipped clearly.

## Deliberate limits

- Expression buffer is 512 bytes; history keeps 50 entries with full 512-byte
  expressions and 95-character results (96-byte buffer).
- Workspace caps: 64 variables, 16 user functions (4 params, 160-byte body),
  512 CAS nodes, 99×99 matrices, 999-entry lists, 16 live list slots, 10 live
  matrix slots, 12 unit quantities. List/matrix value buffers, large matrix
  scratch, history entries and user-function AST frames allocate on demand
  (PSRAM on PSRAM boards, internal RAM otherwise) and fail with `TOO COMPLEX`;
  if history cannot allocate it is unavailable for the session. No per-AST-node
  heap allocation; list/matrix buffers and solver/statistics scratch allocate per
  produced value or operation.
- No pretty 2D typesetting, LaTeX, 3D graphs, natural-language input,
  arbitrary-precision rationals, full Risch integration or general symbolic CAS.
- Expression ASTs hold up to 240 nodes; evaluation nesting remains capped at 96
  levels, so very long flat operator chains report `TOO COMPLEX`.
- Workspace slots are compacted at statement boundaries; live slot caps remain
  fixed (16 list, 10 matrix, 12 unit, 4 text slots).
- Graph analysis/trace/table use the active curve; intersections are reported
  between `y=f(x)` curves. Implicit/inequality analysis is not symbolically
  solved.
- Number-theory factorization/prime-pi are bounded to keep device loops short.
- Touch-first, targeting X4 Pro like Chess; strings are English for now.

## Tests

```bash
cmake -S test -B build/test -DCMAKE_BUILD_TYPE=Release
cmake --build build/test --target CalcEngineTest CalcUiTest CalcFontTest CalcFoundationTest
ctest --test-dir build/test --output-on-failure -R Calc
```

Covers exact/complex numbers, formats, parser/evaluator, calculus, solver
(polynomial/nonlinear/inequality), variables/user functions/persistence format,
lists/stats/finance/number theory, matrices/linear algebra, units/bases/bitwise,
graph classification/analysis, CAS, editor/layout geometry, and glyph
coverage/key-label fit against the generated fonts.
