# Calculator fonts

These EpdFont headers are generator inputs for the app-ready BitmapFont cuts in
`sdk/framework/toybox/fonts/` (not compiled into the app). They are generated
1-bit monospaced cuts from NotoSansMono (SIL OFL
1.1; notice in `licenses/fonts.txt`), subset to ASCII, Greek, and the math/unit
symbols the calculator uses (degree, micro sign, plus-minus, multiplication/
division, prime, ohm sign, arrows, radical, infinity, logical and/or/not,
relations). Sizes: 6 regular, 8 regular/bold, 10 regular/bold.

Regenerate with:

```bash
python3 -m pip install -r lib/EpdFont/scripts/requirements.txt
python3 scripts/gen_calc_fonts.py
```

The script applies the calculator interval list to `lib/EpdFont/scripts/fontconvert.py`
and runs it with `--force-autohint`. Host tests in `test/calculator` check glyph
coverage and key-label fit against the app-ready `BitmapFont` cuts in
`sdk/framework/toybox/fonts/`.
