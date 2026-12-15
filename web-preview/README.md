# Browser preview (internal testing)

A minimal local page that runs this firmware (X4 Pro profile) in the browser,
like crossplay.ma-r-s.com. It is a WebAssembly build of the same sources, not a
separate implementation.

## Run

```bash
# once per machine: Emscripten 6.0.6
git clone --depth 1 https://github.com/emscripten-core/emsdk.git ~/emsdk
~/emsdk/emsdk install 6.0.6 && ~/emsdk/emsdk activate 6.0.6

# after any firmware change
~/.platformio/penv/bin/platformio run -e simulator_x4_pro -t compiledb
source ~/emsdk/emsdk_env.sh
python3 web-preview/build/build.py

# serve (COOP/COEP headers are required for SharedArrayBuffer)
python3 web-preview/serve.py 8099
```

Open <http://127.0.0.1:8099/>.

## Controls

- Tap / drag the panel: touch input.
- Up / Down buttons (or arrow keys): the X4 Pro side keys.
- Back (swipe) or the device's header-back tap: go back.

## What is in here

- `build/` — the wasm build script, browser SDL/network stubs and the seeded SD
  card (`build/sdcard`). Network requests fail on purpose.
- `emulator/` — generated `firmware.{js,wasm,data}` (not part of the device build).
- `index.html`, `emulator.js`, `serve.py` — the page itself.

The device state lives in the browser's in-memory filesystem, so reloading the
page starts from a clean card. To seed files (books, saves), add them under
`build/sdcard/` and rebuild.
