# C++ SDK smoke app

Used by the SDK host tests and as a minimal reference for building C++ apps
with the freestanding runtime, std::string/vector, libm and selective SDK
framework/font-cut linking.

```bash
python3 scripts/build_app.py examples/apps/smoke
# writes examples/apps/smoke/build/smoke.bin and smoke.bin.sdk.json
```

It references `sdk/framework/src/status_panel.cpp` and the `small` font cut,
plus FreeInkUI's `defaultThemeTokens()`; unused components and the `large` cut
must stay out of the ELF.
