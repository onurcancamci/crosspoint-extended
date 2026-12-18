# SDK framework components and font cuts

`sdk_sources.json` lists every optional SDK framework source and font cut that
`scripts/build_app.py` may compile into an app. Components are selected by
scanning the app's undefined symbols: the build compiles only sources that
provide a referenced symbol (and repeats transitively), so an app never links
an all-components/all-fonts registry object. Each build writes
`<output>.sdk.json` with the exact framework sources and font cuts used.

## Toybox

`sdk/framework/toybox/` carries the CrossPlay Toybox app UI framework as app SDK
source (MIT; font notices in `toybox/licenses/`). It is never part of the
firmware build. The framework seam targets FreeInkUI's `DisplayTarget` over
`cp_framebuffer()` and generated `BitmapFont` cuts instead of the firmware's
`GfxRenderer`/`EpdFont`.

- Headers: `Toybox.h`, `ToyboxScreen.h` (same `toybox::Frame`/`Screen` screen
  builder API), `ToyboxTokens.h`, `ToyboxTheme.h`, `ToyboxText.h`,
  `ToyboxInk.h`, `ToyboxIcons.h`, `ToyboxMetrics.h`, `ToyboxFormat.h`,
  `ToyboxWrappedText.h`, `ToyboxKeyboard.h`, `ToyboxSeed.h`, `PaintClock.h`,
  and `RevealedInteractions.h`.
- Optional source components in `sdk_sources.json`: `ToyboxFonts.cpp`
  (`toybox::verifyCutMetrics`), `ToyboxKeyboard.cpp`, `ToyboxSeed.cpp`.
  Calling `cpapp::present()` updates `paintclock::notePainted()` after
  `cp_display()`, so `RevealedInteractions` waits for the panel reveal.
- Font cuts live in `toybox/fonts/<cut>.{h,cpp}`: Toybox UI cuts from CrossPlay
  (`toybox_10/14/20/30/44/64`, `instrument_10/13/24`,
  `reading_serif_11/14`, `reading_serif_bold_12/16/18`) and the five fork
  calculator cuts (`calc_6_regular`, `calc_8_regular`, `calc_8_bold`,
  `calc_10_regular`, `calc_10_bold`). Each header is an app-ready FreeInkUI
  `BitmapFont` generated offline from the committed 1-bit cuts; each `.cpp` is
  a separate manifest entry so only referenced cuts are linked. There is no
  registry object naming every cut. Regenerate with
  `python3 scripts/gen_toybox_fonts.py --toybox-fonts <crossplay/ui/fonts>`
  (CrossPlay's separate `calc_jersey_*` cuts are not included).

The sample app `examples/apps/toybox` builds a Toybox screen with
`toybox_20` and `toybox_30`; its `.sdk.json` reports only those cuts,
`ToyboxSeed.cpp` and FreeInkUI.
