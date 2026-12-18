# Toybox SDK sample app

Minimal reference for building a Toybox screen through the app SDK framework
without any firmware, Activity, GfxRenderer or EpdFont include path.

```bash
python3 scripts/build_app.py examples/apps/toybox
# writes examples/apps/toybox/build/toybox.bin + .sdk.json
```

It uses FreeInkUI's `DisplayTarget` over `cp_framebuffer()`, binds the generated
`toybox_20` and `toybox_30` BitmapFont cuts, builds a Toybox header/body/button
screen with `toybox::Frame`/`toybox::Screen`, and calls `cpapp::present()`.
The SDK report lists the exact framework sources and font cuts linked; the
unrelated components and the other 17 font cuts stay out of the ELF.
