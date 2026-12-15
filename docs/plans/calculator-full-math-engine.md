# Full-Scale Calculator Math Engine & Keypad Plan

Status: Phases 0–8 implemented; host tests and X4 Pro build verified, human hardware checks pending
Branch: `feat/full-calculator`

Progress:
- `6895beab` — inner-tab keypad shell and dynamic layout
- Value/rational/complex tagged types, fixed value workspace arenas, and number-format settings scaffolding added (see `CalcValue.*`, `CalcArena.*`, `CalcFoundationTest`)
- Phases 1–7: exact rationals, complex numbers, formatting, expanded solver
  and calculus, named variables/user functions and `calc.vars` persistence,
  lists/stats/finance, matrices/linear algebra, units/constants, bases/bitwise/
  number theory, expanded graph plots/analysis/table/trace, bounded CAS
  (simplify/expand/factor/diff/integrate)
- Phase 8: inner-tab key pages, Funcs/Vars/Format/Help/Table screens, font
  symbol additions, `CALCULATOR.md` documentation, host tests and
  `pio run -e x4pro-gh_release` build
- Follow-up code-gaps pass: depth-4 nested user functions with 4 AST frames,
  workspace compaction, per-item Vars/Funcs delete, typed `calc.vars` tags,
  formatted `hex/bin/oct/dec` text values, A–F/bit-width keys, sequence plots
  (`seq(expr,n,a,b)`), active-curve trace/table/analyze + intersections,
  graph settings (independent X/Y zoom, grid toggle, presets), Poisson/geometric
  distributions + amortization helpers, CAS rational cancellation/more
  derivative and integral forms/symbolic L’Hôpital limits
- Memory reduction: 32-byte AST nodes, 96-node/256-byte ASTs, 4 list/matrix
  slots, 256 CAS nodes (EvalContext ~50 KB; ValueWorkspace ~28 KB)
- TI-84 capacity pass: 240-node ASTs, degree-30 polynomial solver, 10 linear
  unknowns, 10 graph curves, 512 CAS nodes, 999-entry lists (16 slots), 99×99
  matrices (10 slots), full-length 50-entry history; list/matrix buffers and
  matrix scratch allocate on demand from PSRAM when available.
Builds on: `docs/plans/scientific-calculator.md` and the shipped calculator commit
`c027548a` / graph follow-up `8762a8d3`.

## 1. Goal

Turn the current text-first scientific calculator into a full-scale pocket
calculator by completing the **math engine**, solver, statistics, matrices,
units, number systems, calculus, CAS and graph feature set, with a hierarchical
**inner-tab keypad** so every operation remains reachable without sacrificing the
existing 4-line editor.

Explicitly **not** in scope for this plan:

- pretty 2D mathematical typesetting / natural-display template editor;
- LaTeX/MathJax/KaTeX rendering;
- 3D graphing;
- a symbolic-CAS implementation matching Mathematica/SymPy;
- natural language input.

All math remains **textual notation** in the existing editor.

## 2. Current baseline (already shipped)

- Real `double` evaluation, 12-sig-digit formatting.
- Operators `+ - * / ^ ! %`, implicit multiplication.
- Single-letter Latin/Greek variables, `ans`, assignments.
- Constants `π`, `τ`, `e`, `∞`.
- Functions: roots/logs, trig/hyperbolic + inverses, rounding/min/max,
  `mod`, `gcd/lcm`, `nCr/nPr`, `hypot`, `rand/randint`, angle conversions.
- Angle modes `DEG/RAD/GRAD`.
- Numeric single-variable `solve(expr, x[, lo, hi])`.
- Linear systems `solve(eq1; eq2; ...)` up to 6 unknowns.
- Graph: bare `y=f(x)`, explicit `y=f(x)`, `x=g(y)`/vertical lines, up to 3
  curves, pan/zoom/window, dotted grid/axes/ticks.
- Persistent history and config (`/.crosspoint/calc.hist`, `calc.cfg`).
- Host tests: engine/parser/eval/solver/graph/storage + editor/layout + font
  coverage/label fit.

## 3. Complete feature inventory

### 3.1 Value model and exact numbers

Types required:

- **Real**: finite double (current core), with exact/rational where possible.
- **Exact rational**: normalized `p/q` with signed 64-bit integers where
  representable; fallback to double on overflow with a warning/format choice.
- **Complex**: `a + bi` with real double components; exact complex optional later.
- **List**: ordered numeric/complex/rational values, fixed max length.
- **Matrix**: fixed maximum dimensions, rectangular, scalar/complex/rational
  elements.
- **Unit quantity**: scalar (or value) plus dimension vector and unit metadata.
- **Boolean** (for comparisons/inequality solving if needed).
- **Symbolic expression** (CAS values) separate from numeric values.

Requirements:

- Exact arithmetic for `+ - * / ^` when operands are rational and result fits.
- Mixed exact/approximate coercion rules are explicit and tested.
- Fraction/decimal display mode: `AUTO`, `DEC`, `FRAC`, `FIX`, `SCI`, `ENG`.
- Significant-digit setting, `-0` normalization, concise complex/unit/list/matrix
  formatting.
- Division by zero, domain, overflow, dimension mismatch, unit mismatch and
  non-linear/non-square system errors remain explicit and never crash.

### 3.2 Complex numbers

- `i` constant and `a + bi` parsing/display (rectangular; optional polar mode).
- Arithmetic: `+ - * / ^`, conjugates, absolute value, argument.
- Functions: `sqrt`, `exp`, `ln`, `log`, trig and inverse trig, hyperbolic and
  inverse hyperbolic; `re`, `im`, `conj`, `arg`, `polar`.
- Complex roots in solvers/polynomials; graph can show real/imaginary parts or
  reject non-real values with a clear message.
- Domain behavior: principal branches documented and tested.

### 3.3 Matrices and vectors

- Text literals: `[1, 2; 3, 4]` matrices, `[1, 2, 3]` row vectors (decide vs
  list syntax; see grammar).
- Operations: `+`, `-`, scalar `*`, matrix `*`, division by scalar, powers for
  square matrices (optional).
- Functions: `det`, `inv`, `transpose`, `trace`, `rank`, `rref`, `identity`,
  `dim`, `rows`, `cols`, `dot`, `cross`, `norm`.
- Matrix variables, matrix expressions and linear-system solve `A*X = B`.
- Fixed dimension caps (proposed 8×8), dimension checks, singularity errors.
- Matrix/list literals editable as text; no matrix grid editor.

### 3.4 Lists, statistics, distributions and finance

Lists:

- Literals and variables, indexing, slicing, concatenation, map/filter later,
  sum/product/min/max/mean/median/mode.
- Sample/population variance and standard deviation.
- Sorting, counting, frequency tables.

Statistics:

- Linear/quadratic/exponential/logarithmic regression.
- Correlation coefficient, covariance.
- Normal, binomial and related PDF/CDF/inverse-CDF functions (bounded numeric
  implementations with documented accuracy).

Finance:

- TVM functions: `pv`, `fv`, `pmt`, `nper`, `rate` (numeric root), `npv`, `irr`.
- Amortization helpers if feasible without a dedicated screen.

### 3.5 Calculus

Numeric (must be available early):

- `deriv(expr, x, a)` / `nderiv` finite-difference derivative.
- `integral(expr, x, a, b)` adaptive Simpson/Gauss-Kronrod with error/limit.
- `sum(expr, x, a, b)`, `prod(expr, x, a, b)` with integer bounds.
- `limit(expr, x, a)` numerical two-sided/side-specific limit, with
  undefined/one-sided reporting.

Symbolic (CAS phase):

- symbolic differentiation for polynomials, rational functions, powers, exp/log,
  trig/hyperbolic, chain/product/quotient rules;
- simplification and canonicalization (rational coefficients, basic identities);
- expansion and factoring of polynomials (univariate and limited multivariate);
- symbolic equation solving for linear/quadratic/factorable equations;
- symbolic integration for a documented table of forms (polynomials, basic
  elementary functions, simple substitutions/parts); unsupported integrals return
  the original expression with an error/status;
- limits for common algebraic/rational/trig forms where rule-based evaluation
  is practical.

### 3.6 Solver breadth

- Exact/closed-form solving for linear and quadratic equations; polynomial root
  finding up to a documented degree (rational root search + numeric complex
  roots, e.g. Durand-Kerner/Aberth with convergence checks).
- Numeric single-variable solver improvements:
  - explicit guess/interval modes;
  - tangent/even-multiplicity roots via sampling + minimization checks;
  - complex roots when complex values enabled;
  - report all roots with count/format limits.
- Linear systems: current semicolon syntax extended to matrix form and up to the
  matrix unknown cap; inconsistent/singular classification.
- Nonlinear systems: Newton/multi-start or interval-assisted solver with clear
  convergence failure messages; bounded work budget.
- Inequalities: linear/quadratic polynomial inequality solving and interval
  output; general inequality solving only for supported classes.
- Systems with lists/matrices? Solve `A*X=B` directly through matrix functions.

### 3.7 Units and physical constants

- Unit registry with SI base dimensions (length, mass, time, current,
  temperature, amount, luminous intensity), derived dimensions and prefixes.
- Literal quantities and arithmetic with dimensional checking; affine
  temperature conversions handled separately.
- Conversion syntax proposal: `5 m to ft`, `100 km/h to m/s`,
  `convert(5, m, ft)`.
- Physical constants library (`c`, `g`, `G`, `h`, `hbar`, `k_B`, `N_A`, `R`,
  `eV`, `epsilon0`, `mu0`, etc.) with unit values.
- Unit display formatting and mismatch errors.
- Graph: allow dimensionless results only (or explicit unit-stripping rule).

### 3.8 Number bases, programmer and bitwise operations

- Literals: `0x...`, `0b...`, `0o...`, decimal.
- Formatting modes: DEC/HEX/BIN/OCT; signed/unsigned 32/64-bit view settings.
- Bitwise operators/functions: `and`, `or`, `xor`, `not`, shifts `<<`, `>>`,
  rotation optional; integer/truncation rules documented.
- Base conversion functions and a keypad base-entry page (hex digits A–F).
- Programmer mode can restrict non-integer operations with clear errors.

### 3.9 Named variables, user functions and persistence

- Multi-letter identifiers (e.g. `rate`, `x1`, `theta`) with reserved-word
  collision rules and lexer longest-match behavior.
- Assignments to variables and lists/matrices/units/complex values.
- User function definitions: `f(x) = x^2 + 1`, multiple parameters
  `g(x,y) = ...`, call resolution and shadowing rules.
- Function/variable persistence on SD (new versioned `calc.vars` or extended
  `calc.cfg`), delete/clear UI, and safety against corrupt files.
- Definitions editable via Vars/Funcs screens; history remains expression/result.

### 3.10 Number theory and advanced functions

- Prime test/factorization, divisors, Euler phi, prime counting, next/previous
  prime, modular inverse/exponentiation, integer roots/GCD/LCM extensions.
- Special functions: `gamma`, `lgamma`, `erf`, `erfc`, beta, Bessel/optional
  later; Fibonacci/Lucas, permutations/combinations (`nCr/nPr` already).
- Numeric integration/summation helper functions and probability distributions
  share the numeric engine.

### 3.11 Symbolic CAS

A dedicated symbolic subsystem, not just double functions:

- Symbolic expression representation with exact rational coefficients and
  named symbols/functions.
- Canonicalization/simplification rules (associative/commutative ordering,
  identities, rational normalization, power rules with assumptions).
- Polynomial arithmetic (add/mul/div/gcd/factor/expand) over rationals.
- Symbolic differentiation.
- Rule-based simplification and equation rearrangement.
- Symbolic solving for supported classes (linear/quadratic/factorable/polynomial
  rational roots).
- Symbolic integration for documented elementary forms; unsupported forms return
  a clear "not integrated" result rather than a wrong one.
- CAS limits: expression tree/node budget, rewrite step budget, no arbitrary
  precision or full Risch algorithm.

### 3.12 Graph expansion and analysis tools

(If included in this full-scale pass; see open decisions.)

- Plot types: `y=f(x)`, `x=g(y)`, parametric `(x(t), y(t))`, polar `r(θ)`,
  implicit equations (marching squares/contour), inequality shading.
- Sequence plots / value tables.
- Trace cursor, table view, roots, intersections, extrema, derivatives,
  numeric integrals over a selected interval.
- Window presets, fit/reset, independent x/y scaling, grid options.
- All graph controls remain explicit buttons (plus touch where safe); no
  continuous drag refresh.

### 3.13 Number formatting and settings (not pretty display)

- Format mode: AUTO / FIX / SCI / ENG / FRAC.
- Digits/significant digits.
- Complex rectangular/polar display.
- Base display mode and bit width.
- Angle mode (`DEG/RAD/GRAD`) persisted.
- Unit system display preferences.
- Color/pretty typesetting explicitly excluded.

## 4. Keypad and UI plan (inner tabs)

### 4.1 Layout with inner tabs

The current 5×7 keypad and 4-line editor stay. Add an **inner tab strip** when the
top-level page has more than one subgroup.

Proposed 480×800 geometry:

| Region | Geometry |
| --- | --- |
| Header | `y = 0..52` |
| Editor (4 lines) | `x = 64..470`, `y = 60..284` (224px, 4 lines × 54px pitch) |
| Arrow strip | `x = 10..58`, `y = 60..284` (4 boxes) |
| Result/status | `x = 10..470`, `y = 292..328` (36px) |
| Top tabs | `x = 10..470`, `y = 336..380` (44px) |
| Inner tabs | `x = 10..470`, `y = 384..428` (44px) |
| Keypad | `x = 10..470`, `y = 436..790` (354px; 5×7 keys ~47px tall) |

- For a page with no inner tabs (`NUM`), the inner strip is hidden and the
  keypad expands upward (`y = 384..790`, keys ~54px).
- Inner tab labels are smaller (8pt bold); every label is checked against its
  tab cell by the existing font-fit test.
- Touch targets and hit-testing use the same geometry functions for drawing and
  tapping (`CalcLayout`).

### 4.2 Top-level pages and inner tabs

Top tabs remain `NUM | OPS | TRIG | SYM | FUNC` (5 tabs fit the 460px width).

**NUM** — single page (no inner tabs):

- Existing digits/operators/DEL/AC/ENTER/`ans`/`x`/parentheses/comma/`=` etc.
- Keep the current main numeric layout; optional extra keys only if space is
  gained elsewhere.

**OPS** — inner tabs:

| Inner tab | Contents |
| --- | --- |
| `BASIC` | sqrt, cbrt, root, log, log2, logb, ln, exp, abs, sign, floor, ceil, round, mod, gcd, lcm, nCr/nPr, min/max, hypot, rand/randint |
| `CALC` | `deriv(`, `integral(`, `sum(`, `prod(`, `limit(`, `solve(` |
| `STAT` | mean, median, mode, stdev, variance, sum, prod, linreg, quadreg, normalpdf/cdf, binompdf/cdf |
| `MAT` | `mat(`, det, inv, transpose, trace, rank, rref, identity, dim, dot, cross, norm |
| `UNITS` | unit conversion/inserts and physical constants (common units/constants pages) |
| `PROG` | hex/bin/oct/dec, bitwise and/or/xor/not, shifts, integer helpers |
| `FIN` | pv, fv, pmt, nper, rate, npv, irr |

**TRIG** — inner tabs:

| Inner tab | Contents |
| --- | --- |
| `CIRC` | sin, cos, tan, asin, acos, atan, atan2, sec, csc, cot |
| `HYPER` | sinh, cosh, tanh, asinh, acosh, atanh, sech, csch, coth, asech, acsch, acoth |
| `ANGLE` | DEG, RAD, GRAD, toDeg, toRad, rad(, deg(, dms(` |

**SYM** — inner tabs:

| Inner tab | Contents |
| --- | --- |
| `abc` | lowercase Latin variables `a..z`, `ans`, common `x/y/n` |
| `ABC` | uppercase Latin variables `A..Z` |
| `αβγ` | lowercase Greek variables |
| `ΑΒΓ` | uppercase Greek variables |
| `CONST` | π, τ, e, ∞, i, physical constants (plus unit-aware constants via OPS/UNITS) |
| `DELIM` | `( ) [ ] { } ; , : |` and list/matrix separators |
| `REL` | `= < > ≤ ≥ ≠`, logical `and/or/not/xor` |

*Exact Greek tab split:* if 24 lowercase + options exceed 35 slots, split into
`GREEK` (selected scientific letters) and `GREEK2` (remaining); layout must keep
every page 5×7 or specify its own grid in `CalcKeys`.

**FUNC** — inner tabs (action grid may be 2×4 or 5×7 per page):

| Inner tab | Contents |
| --- | --- |
| `ACTIONS` | SOLVE, GRAPH, HISTORY, VARS, FUNCS, HELP, CLEAR, BACK |
| `DEFS` | `f(x)=`, `g(x)=`, `h(x)=`, insert definitions, open Vars/Funcs list |
| `FORMAT` | number format (AUTO/FIX/SCI/ENG/FRAC), digits, complex format, base mode, angle mode |
| `HELP` | help pages / syntax reference |

New screens:

- **Funcs**: list user-defined functions; tap inserts signature/name; delete/clear.
- **Vars**: extended to show type/value (`5`, `3+4i`, `[1,2;3,4]`, list, unit);
  multi-letter names and pagination.
- **Settings/Format** may be an overlay/state inside FUNC or a pushed screen.
- **Table/Trace** screens for graph analysis.
- **Base mode** indicator in header when DEC/HEX/BIN/OCT is active.

### 4.3 Input behavior

- All keys still insert text at the cursor unless an action (ENTER, GRAPH,
  HISTORY, CLEAR, angle, format, etc.).
- Long expressions remain 4-line soft-wrapped text.
- `ENTER` evaluates; `=` inserts literal equals.
- New inner-tab switches only change the keypad page; they never modify the
  expression.
- Function keys insert `name(`; definitions insert `name(` templates as text
  (`define`/assignment editing remains text).

## 5. Grammar and syntax additions

### 5.1 Identifiers and reserved words

- Longest-match identifier lexing with a reserved table of functions,
  constants, units and keywords.
- Multi-letter variables allowed; reserved names cannot be assigned.
- Unicode Greek/codepoints continue to work; `ans` reserved.
- Exact-rational literals: integer, decimal, `a/b`, optional `frac(a,b)` or
  exact mode conversion; exactness flags preserved through evaluation.

### 5.2 Operators and precedence (proposed)

From highest to lowest:

1. `!`, `%`, postfix
2. `^` (right-associative)
3. unary `+ -`, complex `i`
4. implicit multiplication, `*`, `/`, `quoted unit` literal (`5 m`)
5. `+`, `-`
6. shifts `<< >>` (programmer)
7. comparisons `= < > <= >= !=`
8. logical `and`, `or`, `xor`, `not` (lowest)

Explicit parentheses override; implicit multiplication remains same precedence
as `*` and left-associative (`1/2x = (1/2)*x`), documented.

### 5.3 Literals

- Real/decimal/scientific numbers.
- Complex: `3+4i`, `2i`, `i^2`; `i` reserved constant.
- Exact rational: exact mode or `p/q` when exact operands; decimal values can be
  converted with `frac(x)` / `exact(x)` metadata.
- Lists: `{1, 2, 3}`.
- Matrices: `[1, 2; 3, 4]`; row vector `[1, 2, 3]`.
- Units: number followed by unit symbol (`5 m`, `100 km/h`) and conversion
  `to`.
- Bases: `0x1F`, `0b1010`, `0o17`; optional suffix syntax if needed.

### 5.4 Statements and functions

Examples of new statement/function forms:

```text
f(x) = x^2 + 1
g(x, y) = x*y + 1

solve(x^2 - 4 = 0, x)
solve(x^2 - 4 = 0, x, -10, 10)
solve(x^2 - 4 = 0, x, guess)
solve(a + 5b = 10; 10a + b = 51)
solve({x + y = 3, 2x - y = 0}, {x, y})
solve(A*X = B, X)

deriv(sin(x), x, 0)
integral(x^2, x, 0, 3)
sum(k^2, k, 1, 10)
limit((sin(x))/x, x, 0)

det([1, 2; 3, 4])
mean({1, 2, 3, 4})
linreg({1,2,3}, {2,4,6})
normalcdf(0, 1, 0, 1)

5 m to ft
100 km/h to m/s
convert(5, m, ft)
c                 # physical constant with units
0xFF              # base literal
0b1010 and 0b0110
```

The final grammar freezes exact signatures and reserved names before coding.

## 6. Engine architecture

### 6.1 Modules

Extend `src/activities/calculator/` with host-testable freestanding modules:

```text
CalcValue.*          tagged Value, type conversion, formatting
CalcArena.*          fixed arenas for lists/matrices/symbolic nodes
CalcRational.*       exact p/q arithmetic + overflow fallback
CalcComplex.*        complex arithmetic/functions
CalcUnit.*           dimension vectors, unit registry, conversion
CalcNumberFormat.*   AUTO/DEC/FRAC/FIX/SCI/ENG and complex/base formats
CalcLexer.*          extended tokens, multi-letter names, base literals
CalcParser.*         extended AST: list/matrix/unit/relations/definitions
CalcEval.*           typed dispatch, coercion, variable/function scope
CalcBuiltins.*       numeric + complex + list/matrix/unit builtins
CalcSolver.*         single/linear/polynomial/nonlinear/inequality solvers
CalcStats.*          regression/distributions/finance
CalcGraph.*          plot models, parametric/polar/implicit/table/trace
CalcCAS.*            symbolic canonical tree, rewrite rules, polynomial engine
CalcCASCalc.*        symbolic differentiation/integration/solve/limit
CalcStorage.*        versioned calc.cfg/calc.hist/calc.vars
CalcKeys/Layout/...  inner-tab key pages and geometry
CalculatorActivity.* state machine, screens, drawing
```

`CalcValue` and arena ownership stay explicit; no exceptions; no per-node heap;
caller-owned workspaces keep large buffers off stack.

### 6.2 Value and arena design

Proposed compact representation:

```text
Value = { kind: Real | Rational | Complex | List | Matrix | Unit | Bool | Symbolic,
          payload: union { double, rational handle, complex pair, arena handle, unit handle } }
```

Large payloads (lists/matrices/unit quantities/symbolic expressions) live in
caller-owned arenas in the evaluation workspace, not inside every Value.
This keeps scalar stack frames small and makes memory caps visible. Current
caps after the TI-84 capacity pass:

- `kMaxMatrixDim = 99` (99×99), 10 live matrix slots
- `kMaxListLength = 999`, 16 live list slots
- `kMaxVariables = 64`, `kMaxUserFunctions = 16`
- `kMaxCasNodes = 512` per active expression/workspace
- `kMaxGraphCurves = 10`, `kMaxSolveRoots = 30`, `kMaxLinearUnknowns = 10`
- `kMaxRewriteSteps`, `kMaxSolverNodes` fixed budgets to prevent freezes.

Live list/matrix value buffers and large matrix scratch allocate on demand from
PSRAM when the board has it, otherwise from internal RAM with reserved headroom;
allocation failure reports `TOO COMPLEX` (history allocation failure leaves
history unavailable for the session). History entries and user-function AST
frames also allocate on demand so the idle Activity stays small. Measured on
x4pro: Activity 49,880 B, EvalContext 27,320 B, ValueWorkspace 17,960 B. C3
compatibility remains a goal; hardware heap and stack high-water measurements are
still needed.

### 6.3 Type coercion rules

Define and test a matrix:

- Real + Real -> Real; Rational + Rational -> Rational if fits else Real.
- Rational/Real + Complex -> Complex.
- Matrix/list operations element-wise/scalar/matrix rules with dimension checks.
- Unit quantities add/sub only matching dimensions; multiplication/division
  combine dimensions; conversion requires compatible dimensions.
- Comparisons require compatible scalar kinds; boolean results used by
  inequality/solver contexts.
- Exactness is preserved when operands are exact; approximate functions (trig,
  sqrt irrational, numeric calculus) produce real/complex results.

### 6.4 Parser/AST extensions

- Base literal tokens.
- Named identifiers and function definitions `name(params) = expr`.
- Statement kinds: Expression, Assignment, FunctionDefinition, Solve/SolveSystem,
  UserCall? Keep AST nodes for List, Matrix, Unit, Relation, Range?
- Reserved words and arity table shared with lexer/builtins.
- Error positions for all new forms; max depth/node caps enforced.
- Text serialization/deserialization is canonical; stored history remains text.

### 6.5 Solver architecture

- **Single variable numeric**: current bisection + improvements (derivative-free
  local-min/abs-min check for tangent roots, optional Newton polish, guess
  handling, complex root path).
- **Polynomial**: coefficients extraction + rational root theorem (exact small
  degree) + numeric complex root finder (Durand-Kerner/Aberth) with convergence
  and multiplicity checks; cap degree (e.g. 16/32 after benchmarks).
- **Linear systems**: current basis-extraction + Gaussian elimination, extended
  to matrix `A*X=B`, up to cap; pivot tolerances; singular/inconsistent errors.
- **Nonlinear systems**: Newton with numeric Jacobian and deterministic
  multi-start/interval seeds; convergence/node limits; report failure clearly.
- **Inequalities**: interval/root-sign analysis for polynomial/rational forms;
  textual interval output.
- All solvers allocation-free within fixed workspaces and bounded by node/step
  budgets.

### 6.6 CAS architecture

Separate symbolic engine:

- Symbolic tree nodes: Number(Rational), Symbol, Add, Mul, Pow, Func, Relation.
- Canonical form: flatten/sort commutative terms, combine rational coefficients,
  normalize powers, expand when requested, factor over rationals.
- Polynomial layer over rationals: degree, coefficients, division, GCD,
  square-free factorization, rational roots.
- Differentiation rules table.
- Simplification ruleset with step/node budget and deterministic ordering.
- Integration: lookup + polynomial + simple substitution/linearity/parts,
  returning unsupported rather than guessing.
- Limits: substitution/direct simplification + L'Hopital for 0/0 forms where
  possible, otherwise numeric fallback.
- Symbolic solve only for supported equation classes; other equations fall back
  to numeric solver.
- Keep numeric Value path separate from CAS internal representation; conversion
  only at API boundaries.

### 6.7 Units/constants registry

- Static flash table of units/prefixes/constants with dimensions, scale,
  offset; no runtime allocation.
- Dimension vector as small exponents (SI base 7 dims, int8 each).
- Temperature affine conversion special-cased; multiplicative units standard.
- Unit-aware formatting prints units as text (`5 m/s`, `32 °F`) with round-trip
  textual parse.
- Unknown-unit errors point at token position.

### 6.8 Graph expansion architecture

- Plot model per curve type: Function(y=f(x)), Function(x=g(y)), Parametric,
  Polar, Implicit (contour), Inequality (sampled/shaded), Sequence.
- Shared sampling/clipping pipeline; no point-buffer heap growth; per-column/row
  streaming.
- Analysis tools operate on the same parsed AST/window: trace, root/intersection
  via solver, extrema via sampling + derivative, integral via numeric calculus.
- Table view shows sampled x/y values (bounded rows/columns, scrollable).
- All controls button-driven; e-ink refresh thresholds measured.

## 7. Storage and persistence

- `calc.hist` remains expression/result history, versioned; extend result/format
  fields without breaking old reads.
- `calc.cfg` extended: angle mode, graph window/last expressions, number format
  mode, digits, complex format, base mode, unit display, graph options. Version
  increment + ignore invalid values.
- New `calc.vars` (or same config sections) for persistent variables and user
  functions; versioned, line-oriented, bounded sizes; corrupt/truncated files
  safe-fail.
- Variables/functions cleared through Vars/Funcs UI and persisted on exit/sleep/
  home gesture; SD writes throttled.
- No CrossPoint global settings are modified.

## 8. Keypad / Activity state additions

- `CalculatorActivity` gains inner-tab state (`topPage`, `innerIndex`), new
  screens: `Funcs`, `FormatSettings`, `Table`, `Trace`, possibly `SolverResult`
  (optional).
- `CalcKeys` data model extended with `KeyPage` groups and per-page grid specs;
  `CalcLayout` computes dynamic inner-tab/keypad geometry for both modes.
- Geometry/hit-testing tests cover both inner-tab-shown and hidden layouts.
- Help screen expands to multiple pages covering syntax, units, matrices,
  statistics, CAS limitations and graph tools.
- Fonts: current NotoSansMono cuts cover ASCII/Greek/math symbols; add symbols
  needed for units/base/complex/bitwise (`°`, `′`, `Ω`, `µ`, `√`, arrows/logical
  symbols if missing) and regenerate via `scripts/gen_calc_fonts.py`; extend
  `CalcFontTest` label/glyph coverage.

## 9. Memory, flash and performance budget

Current baseline (measure at implementation start):

- Firmware app image ~5.53 MB of 6.55 MB slot.
- Static RAM ~115 KB used of 327 KB; calculator activity allocated on heap.
- Existing calculator host tests and keyboard UI fit comfortably.

Planned caps (measure and tune):

- Engine/value arenas: target < 32 KB active workspace (lists/matrices/CAS/
  solver scratch) on X4 Pro; keep C3 baseline viable by compile-time caps and
  gating if needed.
- Activity heap: target < 64 KB total while open; release on exit. Measured
  49,880 B on x4pro (history 30,450 B and function frames 32,800 B are on-demand;
  C3/X4 measurement pending).
- Flash: new code/functions/unit/CAS/help strings/fonts likely hundreds of KB;
  measure after each milestone against the 6.55 MB slot; drop/trim least valuable
  features or make tables compact; no new tasks.
- Graph/CAS/solver loops bounded by node/step budgets; e-ink redraw only on
  action; no continuous background work.
- All persistent writes bounded and throttled.

## 10. Testing and verification strategy

### Host tests (per module, added to `test/calculator`)

- Value/coercion/exact arithmetic overflow/formatting matrix.
- Lexer/parser: multi-letter identifiers, base literals, lists/matrices, units,
  function definitions, operator precedence, error positions/depth caps.
- Complex arithmetic/functions/domain/branch cuts.
- Matrix/list dimension/type errors, determinant/inverse/rank/solve.
- Statistics/regression/distribution reference values.
- Numeric calculus convergence/error budgets/edge cases.
- Solver: linear, polynomial, tangent roots, complex roots, nonlinear, systems,
  inequalities, budget limits.
- Units: dimension algebra, conversions, temperature, corrupt/unknown units.
- Bases/bitwise: signed/unsigned boundaries, shifts, formatting.
- User functions/scoping/shadowing/persistence roundtrip/corruption.
- CAS: canonicalization, simplification, polynomial ops, derivative,
  integrate supported forms, unsupported returns, step limits.
- Graph model: new plot types, sampling/clipping, trace/table/analysis.
- Layout/keypad: inner-tab hit testing, dynamic geometry, every label fit.
- Storage: config/vars/history versions, truncated/malformed/migration.

### Reference corpus

- Parser/eval expression corpus with expected values/types/errors.
- Perft-like numeric regression corpus for solver/CAS.
- Property tests for rational normalization, complex identities, matrix
  identities, unit round-trips where feasible.
- Fuzz parser and evaluator with bounded inputs (host-only).

### Build/device checks

- `pio run -e x4pro-gh_release` each milestone; record firmware size and RAM.
- Simulator/WASM preview build when useful.
- Manual X4 Pro checks per feature: all inner tabs, touch targets, e-ink refresh,
  persistence across sleep/OTA, graph rendering, long solver/CAS budget paths.
- Orientation checks for changed layouts when applicable.

## 11. Milestones (dependency order)

### Phase 0 — Foundation and UI shell
- New branch and architecture scaffolding (`Value`, arenas, format settings,
  extended parser skeleton, inner-tab `CalcKeys`/`CalcLayout` system).
- Dynamic keypad geometry + host geometry/label tests.
- Acceptance: existing calculator behavior unchanged; new tab navigation works;
  all tests pass.

### Phase 1 — Exact numbers, complex numbers, formatting
- Rational/exact layer with overflow fallback; `i`/complex arithmetic and
  functions; number-format settings (AUTO/FIX/SCI/ENG/FRAC, digits, complex
  format).
- Acceptance: exact fraction cases, complex identities, formatting golden
  tests; old expressions still work.

### Phase 2 — Solver expansion and calculus (numeric + user functions)
- Polynomial/closed-form solver, tangent/guess/interval improvements, complex
  roots, nonlinear systems/inequalities design; numeric derivative/integral/
  sum/product/limit; named variables/user functions + persistence.
- Acceptance: solver corpus + calculus convergence tests; user functions survive
  restart.

### Phase 3 — Lists/statistics/finance
- List arena/ops, stats/regression/distributions, TVM/finance functions.
- Acceptance: statistics/finance reference tests; list errors and limits.

### Phase 4 — Matrices/vectors and linear algebra
- Matrix literals/ops/functions, matrix variables, `A*X=B` solve.
- Acceptance: matrix identity/dimension/singularity tests; caps enforced.

### Phase 5 — Units/constants and number bases/programmer
- Unit registry/arithmetic/conversion/constants; base literals/formatting/bitwise/
  programmer behavior and key pages.
- Acceptance: unit dimension/roundtrip tests, base/bitwise edge cases.

### Phase 6 — Graph expansion and analysis tools
- Parametric/polar/implicit/inequality/sequence plots, trace/table/root/
  intersection/extrema/integral tools, presets/fit/scaling.
- Acceptance: graph sampler/reference tests; device refresh/performance measured.

### Phase 7 — Symbolic CAS
- Symbolic tree/arenas, rational polynomial engine, simplify/expand/factor,
  symbolic differentiation, supported integration, limits, symbolic solve.
- Acceptance: CAS corpus and step-budget/unsupported behavior; no wrong-result
  cases in tested classes.

### Phase 8 — Polish and handoff
- Help pages, docs (`CALCULATOR.md`/new feature docs), font/license updates,
  translations decision, full test/build/device checks, firmware-handoff review.

## 12. Risks and notable limits

- **Scope explosion**: “all features” is several projects; phase gates and
  feature flags/caps keep firmware shippable.
- **Value/arena complexity**: reference/aliasing bugs in list/matrix/CAS values;
  use immutable/value semantics and arena reset tests.
- **CAS correctness**: symbolic bugs are worse than numeric failures; restrict
  integration/solve domains, test heavily, return unsupported instead of wrong.
- **Exact rational overflow**: 64-bit rationals overflow; document fallback;
  arbitrary precision is not planned.
- **Numerical accuracy**: derivatives/integrals/distributions need documented
  tolerances and error budgets.
- **Units**: full dimensional analysis and affine temperature units are subtle;
  test conversions and mismatch paths.
- **Memory/flash**: new features can consume the remaining ~1 MB slot; measure
  every milestone; keep tables compact and workspaces fixed.
- **E-ink performance**: graph analysis/CAS can be slow; budgets/redraw policy
  required; no background tasks.
- **Input ergonomics**: inner tabs add one more tap layer; keep frequently used
  keys on NUM/BASIC and make tab labels obvious.
- **Localization**: currently calculator strings are English; revisit before
  release if other UI languages are expected.

## 13. Open decisions before implementation

1. Exact rational width/fallback behavior (64-bit p/q vs wider).
2. Matrix/list caps (proposed 8×8 / 128 elements) and whether elements can be
   complex/units or numeric only.
3. Unit syntax: `5 m to ft` vs `convert(...)`; unit symbol set and constants
   names.
4. Base/bitwise semantics: signed/unsigned width, integer conversion rules.
5. CAS supported integration/solve classes and whether CAS is a separate screen
   or same editor namespace.
6. Graph expansion inclusion in this pass vs later (parametric/polar/implicit/
   inequality/trace/table).
7. Persistence file split (`calc.vars` vs config sections) and variable/function
   caps.
8. New help/settings localization and user-facing naming.

## 14. Definition of done

- All phases implemented behind bounded caps and tested on host.
- Existing calculator behavior, history/config compatibility and graph features
  remain intact.
- Every inner-tab page reachable by touch with 44px minimum targets and verified
  label fit.
- Firmware builds for X4 Pro under the app slot limit with recorded size/RAM.
- Numeric/complex/matrix/list/unit/CAS/solver tests pass; unsupported inputs
  give clear errors rather than wrong answers.
- Manual hardware testing completed by the human; docs and firmware-handoff
  completed before any PR/publication.
