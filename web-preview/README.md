# Browser preview

A local page that runs the X4 Pro firmware simulator in the browser as
WebAssembly, built from the same firmware sources. Generated preview artifacts
are never committed; every build records its own git provenance and published
builds live under `firmwares/web-preview/` in S3 for the version switcher.

## Prerequisites

- PlatformIO (pioarduino 6.1.19 as used by CI).
- Host packages needed by the PlatformIO simulator environment:
  `sudo apt install libsdl2-dev libssl-dev` (or the equivalent for your OS).
- Emscripten **6.0.6** (pinned):

```bash
git clone --depth 1 https://github.com/emscripten-core/emsdk.git ~/emsdk
~/emsdk/emsdk install 6.0.6 && ~/emsdk/emsdk activate 6.0.6
```

## Prebuilt cache

In a fresh container, restore the trusted prebuilt firmware objects and
baseline preview instead of compiling firmware sources:

```bash
python3 scripts/prebuilt_cache.py download --profile web-preview
```

Then rebuild only your changed SD-card app and relink:

```bash
python3 scripts/build_app.py apps/<name> --output build/apps/<name>.bin
pio run -e simulator_x4_pro -t compiledb
source ~/emsdk/emsdk_env.sh
python3 web-preview/build/build.py --apps-dir build/apps
```

`web-preview` restores firmware objects to `web-preview/build/.build/` and the
baseline bundle to `web-preview/emulator/`, validating `preview-key` and
checksums. If `latest` is missing/corrupt, S3 is unavailable, or firmware
inputs changed (`firmware-key` mismatch), the restore command exits with
fallback instructions; run a full build with `python3
web-preview/build/build.py` (and `pio run -e simulator_x4_pro -t compiledb`
first). See [`docs/building-apps.md`](../docs/building-apps.md) and
[`docs/build-cache.md`](../docs/build-cache.md).

## Build and run locally

From a clean checkout:

```bash
git submodule update --init --recursive

# Refresh the PlatformIO compilation database for the simulator env.
pio run -e simulator_x4_pro -t compiledb

# Ensure the Xtensa toolchain is available if you have not built the firmware.
pio pkg install -e x4pro

source ~/emsdk/emsdk_env.sh

# Compile the firmware sources to web-preview/emulator/firmware.{js,wasm,data}
# and write web-preview/emulator/provenance.json.
python3 web-preview/build/build.py

# Serve with the COOP/COEP headers required for SharedArrayBuffer threads.
python3 web-preview/serve.py 8099
```

Open <http://127.0.0.1:8099/>. The page runs the firmware from
`web-preview/emulator/`. Its virtual SD card lives in browser IndexedDB and
survives reloads; a fresh browser profile is seeded from
`web-preview/build/sdcard/`. The preview requests persistent browser storage
(`navigator.storage.persist()`) so large files are not evicted, and exposes a
file manager for upload/download, folders, rename and delete. Clear site data
for the preview origin to reset the card.

To preview a staged/published tree (including the switcher), point `--dir` at it:

```bash
python3 web-preview/serve.py 8099 --dir path/to/published/web-preview
```

`build.py` also builds the bundled SD-card apps into `build/apps`, copies their
`.bin` files into `web-preview/emulator/apps/` and writes `apps.json` for the
import panel. Pass `--apps-dir DIR` to reuse an existing directory of built
apps instead of rebuilding them; the Xtensa toolchain must be installed
(`pio pkg install -e x4pro`).

`build.py` reuses unchanged objects from `web-preview/build/.build/`; pass
`--clean` to force a full rebuild, `--jobs N` to limit parallelism, or
`--build-id ID` to override the default timestamp+commit build id. The preview
title defaults to the current git branch name; on `main`, `master` or a
detached `HEAD` it falls back to the HEAD commit subject (then the firmware
version). Pass `--title TITLE` or set `WEB_PREVIEW_TITLE` to override it (for
example `--title "aglio/card-name fixed-header-issue"`). The title is display
metadata only and never changes the path-safe build id.

## Native SD apps in the preview

The preview includes an **Import apps** panel in the virtual SD card header.
It lists the app builds packaged with this preview (Tally, Calculator,
Backgammon, Chess, Sudoku and Poker) and an app's **Import** button writes its `.bin` to `/Apps/`
on the simulated SD card, creating `/Apps` if needed. The same panel is available in
the published/versioned preview because `publish.py` copies
`emulator/apps/` alongside the firmware assets.

The simulator build cannot execute arbitrary Xtensa machine code from
`/Apps/*.bin`. It compiles the bundled `apps/tally`, `apps/calculator`,
`apps/backgammon`, `apps/chess`, `apps/sudoku` and `apps/poker` sources for the browser
target, so importing any of them and opening it from **Home → APPS** runs the app in the preview
(including the control center and Home-key exit path). The import panel still
copies the matching `.bin` files to `/Apps/` so the device builds and metadata
stay the same. External Xtensa `.bin` files uploaded with the SD card panel are
listed by metadata, but launching one that is not bundled with the preview
shows an unsupported-platform error instead of trapping the browser worker.

## Controls

- Tap / drag the panel: touch input (including the device's header-back tap).
- Left / Right / Up / Down buttons (or arrow keys): directional and side keys.
- Back (Esc) and Confirm (Enter): front-button roles; Back swipe is a
  left-edge touch swipe.
- Power (P; hold to sleep) and Home (H): power button and capacitive Home key.
- The virtual SD card panel browses the same files the firmware sees at `/`,
  with upload, download, new folder, rename and delete actions.

## What is in here

- `build/build.py` — parses `compile_commands.json` from the PlatformIO
  `simulator_x4_pro` environment, swaps in the browser stubs and compiles the
  firmware with Emscripten.
- `build/stubs/` — browser SDL input/display shim, no-op network stubs and
  portable crypto shims needed by Emscripten.
- `build/sdcard/` — first-run SD card seed (`--preload-file ... @/fs_seed`),
  copied into the persistent IDBFS mount at `/fs_` when the browser profile has
  no card yet.
- `switcher/index.html` — static switcher page published alongside builds.
- `emulator.js`, `sdcard.js`, `apps.js`, `index.html` — the preview page,
  input/storage runtime, SD card file manager and app import panel; they load
  `emulator/firmware.{js,wasm,data}` and `emulator/apps/` with relative URLs.
  Bundled app sources and their SDK framework/font cuts are compiled into the
  simulator by `scripts/sim_apps.py` (loaded from `platformio.sim.ini`).
- `serve.py` — local HTTP server with COOP/COEP, content types and no-store
  cache headers.
- `publish.py` — stages a build and uploads the switcher, manifest, immutable
  build directory and `latest/` copy to S3.
- `emulator/` — generated build output. Ignored by git:
  `firmware.js`, `firmware.wasm`, `firmware.data`, `provenance.json`. The old
  hand-written `BUILT_FROM` file is gone.

Provenance is generated by `build.py` at build time in
`web-preview/emulator/provenance.json`: display `title`, branch, HEAD commit
subject, full and short git SHA, dirty flag, build time, version, target
environment and Emscripten version. The `title` defaults to the current git
branch name, or to the HEAD commit subject when the branch is `main`, `master`
or detached (falling back to the version when unavailable), and can be
overridden with `--title` or `WEB_PREVIEW_TITLE`. Build ids keep the timestamp
plus short SHA format (with optional `-dirty`), so slashes and spaces in the
title never enter S3 keys or filesystem paths. Cached firmware objects compile
with the stable `dev-simulator` `CROSSPOINT_VERSION` define so they remain
reusable across app-only and doc-only commits; the real short SHA/dirty version
is recorded in `provenance.json`.

## Publish to S3

Install the publishing dependency (`boto3`) and provide the S3 credentials
already configured as Aglio secrets in the runner environment:

```bash
python3 -m pip install -r web-preview/requirements.txt
# Required in the environment, never committed/logged:
#   AWS_BUCKET_NAME, AWS_USER_ID, AWS_USER_KEY
python3 web-preview/publish.py
```

Optional configuration: `AWS_REGION`/`AWS_DEFAULT_REGION` overrides bucket
region auto-discovery, and `AWS_ENDPOINT_URL`/`S3_ENDPOINT_URL` selects a
custom S3-compatible endpoint. `--dry-run` stages locally without uploading;
`--stage-dir DIR` writes the staged tree to a known directory for inspection.

The uploader reads the existing remote manifest, appends the new build, and
only writes keys beneath `firmwares/`:

```text
firmwares/web-preview/
  index.html                    switcher page
  manifest.json                 machine-readable list of builds
  <build-id>/                   immutable self-contained build
    index.html
    emulator.js
    sdcard.js
    apps.js
    emulator/firmware.js
    emulator/firmware.wasm
    emulator/firmware.data
    emulator/apps/apps.json
    emulator/apps/*.bin
    provenance.json
  latest/                       copy of the newest build
```

`<build-id>` is generated from the UTC build time plus the commit short SHA
(and `-dirty` when the working tree has tracked changes), e.g.
`20261216T154507Z-b1cd728`. Each build directory uses relative asset paths and
can be launched on its own. `manifest.json` records each build's id, display
title (copied from provenance), commit subject, branch, git SHA, dirty flag,
build date, version, path, provenance path and provenance object. The switcher
and firmware manager show the title as the primary label; older manifest
entries without a descriptive title fall back to their provenance
`commit_subject`/`title`, and then to `version`/`build_id` only when no
descriptive metadata exists. The manager's `latest/` row shows the copied
build's title and identifies the source build instead of showing the bare word
`latest`.

The uploader sets object metadata so cache and content-type behavior is sane:

- `Content-Type`: `.wasm` = `application/wasm`, `.js` = `text/javascript`,
  `.data`/`.bin` = `application/octet-stream`, `.json` = `application/json`,
  `.html` = `text/html; charset=utf-8`.
- `Cache-Control`: versioned `<build-id>/` files get
  `public, max-age=31536000, immutable`; `latest/`, `manifest.json` and the
  switcher `index.html` get `no-cache, max-age=0, must-revalidate`.

### Hosted URL and CDN headers

The published tree lives at the bucket path `firmwares/web-preview/`. With a
CDN/CDN equivalent in front of the bucket, the switcher URL is:

```text
https://<cdn-or-bucket-host>/firmwares/web-preview/
```

Raw S3 cannot attach custom response headers, but the threaded wasm runtime
needs `SharedArrayBuffer`, so the preview host must return these headers on the
HTML/wasm responses:

```text
Cross-Origin-Opener-Policy: same-origin
Cross-Origin-Embedder-Policy: require-corp
```

For a CloudFront distribution in front of the bucket, attach a response
headers policy to the default cache behavior with those two headers (for
example `Cross-Origin-Opener-Policy = same-origin`,
`Cross-Origin-Embedder-Policy = require-corp`), keep HTTPS-only viewer
protocol, and let origin `Cache-Control` metadata pass through (the managed
CachingOptimized policy does). Use an Origin Access Control on the S3 origin so
the bucket can stay private. No CORS configuration is needed because the
switcher and builds are same-origin. If a switch updates `latest/` or
`manifest.json` and an edge is still caching them, invalidate those two paths
in CloudFront; versioned build directories never need invalidation.

### CI automation

`.github/workflows/web-preview.yml` is a manual/daily workflow that builds the
SD-card apps (`build/apps`), builds `simulator_x4_pro` with Emscripten 6.0.6
and publishes via `publish.py`.
Because Aglio runner secrets are not automatically available to GitHub
Actions, the workflow reads the same four values from GitHub repository
secrets (`AWS_BUCKET_NAME`, `AWS_USER_ID`, `AWS_USER_KEY`, plus optional
`AWS_REGION`); mirror the Aglio secrets into the repository secrets for the
upload step to run, otherwise the workflow builds and skips publishing with a
warning. The Aglio runner can also run `python3 web-preview/publish.py`
directly because the secrets are already injected there.

`.github/workflows/nightly.yml` publishes the built firmware binaries alongside
this tree under `firmwares/firmware/<version>/`. Use
`scripts/firmware_manager.py` (see [docs/firmware-manager.md](../docs/firmware-manager.md))
to browse and delete artifacts under `firmwares/`. Deleting a versioned
`web-preview/<build-id>/` directory through the manager removes its
`manifest.json` entry so the switcher does not link to missing builds; the
physical `latest/` copy is left untouched until the next publish (or until it
is deleted explicitly), while the switcher's Latest card follows the newest
remaining manifest build.

### Agent workflow

When a task changes firmware code and builds a firmware image to verify it, or
when a task/card explicitly asks for a web preview build because of a firmware
change, the task must end with a preview built from the final verified code
state and uploaded to S3. Do not build or publish for docs-only or host-side
changes where no firmware image was built and no preview was requested. The
mandatory agent instructions live in [AGENTS.md](../AGENTS.md); follow them in
this order before declaring the task complete:

1. `pio run -e simulator_x4_pro -t compiledb`
2. Activate Emscripten 6.0.6 (`source ~/emsdk/emsdk_env.sh`; install per the
   prerequisites above if missing).
3. `python3 web-preview/build/build.py` (pass `--title` or set
   `WEB_PREVIEW_TITLE` for a short description; otherwise the branch name is
   used automatically).
4. Install/use `boto3` if needed (`python3 -m pip install -r
   web-preview/requirements.txt`), then `python3 web-preview/publish.py`.
   Credentials come from the runner environment (`AWS_BUCKET_NAME`,
   `AWS_USER_ID`, `AWS_USER_KEY`); never print, echo or commit them.
5. If required S3 variables/secrets are missing, still build the preview
   locally and state clearly in the task summary that the S3 upload was
   skipped — do not silently skip it.
6. Confirm publish succeeded and report the preview title and build id (and S3
   path/URL if available) in the task summary.

Never commit generated outputs (`web-preview/emulator/` is ignored); leave the
working tree clean of build artifacts.
