# S3 caches

Two separate caches live in the existing private S3 bucket. They serve
different purposes and must not be confused:

1. **sccache object cache** (`build-cache/crosspoint/v1/`) — C/C++ compilation
   objects and compiler-generated `.d` dependency files, keyed by sccache.
2. **Prebuilt artifact cache** (`firmwares/prebuilt/`) — immutable packages of
   firmware binaries, native simulator build trees and web-preview objects plus
   the trusted mutable pointer `firmwares/prebuilt/latest.json`.

Both are fail-open for local builds, both are separate from final release
artifacts under `firmwares/firmware/` and `firmwares/web-preview/`, and GitHub
Actions object builds intentionally stay uncached.

## Shared sccache object cache

X4 Pro firmware, simulator, host unit-test, web-preview and native-app C/C++
builds share compiled object files (and the compiler-generated `.d` dependency
files) through the existing private S3 bucket. The cache is implemented with
[sccache 0.21.0](https://github.com/mozilla/sccache/releases/tag/v0.21.0),
which wraps local C and C++ compiler invocations.

- Every local C/C++ build path uses the cache by default:
  - all PlatformIO environments that load `scripts/build_cache.py` (including
    `x4pro`, `x4pro-gh_release`, release-candidate envs and `simulator_*`),
  - host unit tests (`pio run -t unit-tests` or the wrapper for direct CMake),
  - web-preview builds (`web-preview/build/build.py`),
  - native SD-card app builds (`scripts/build_app.py` / `build_apps.py`).
- GitHub Actions builds are explicitly left uncached.
- Only C/C++ compilation is cached. Linking, archiving, assembly, final firmware
  images, test execution (`ctest`) and generated assets are not cached.
- Cache entries live under `build-cache/crosspoint/v1/` and never touch
  `firmwares/`.

## Local setup

1. Install sccache 0.21.0 and make sure it is on `PATH`:

   ```sh
   # Linux amd64 (use aarch64-unknown-linux-musl on arm64)
   VERSION=0.21.0
   ASSET=x86_64-unknown-linux-musl
   curl -fsSL -o /tmp/sccache.tar.gz \
     "https://github.com/mozilla/sccache/releases/download/v${VERSION}/sccache-v${VERSION}-${ASSET}.tar.gz"
   tar -xzf /tmp/sccache.tar.gz -C /tmp
   install -m 0755 "/tmp/sccache-v${VERSION}-${ASSET}/sccache" /usr/local/bin/sccache
   sccache --version   # must report sccache 0.21.0
   ```

   The custom runner image also bakes in sccache 0.21.0 for both `linux/amd64`
   and `linux/arm64`; see [runner-image.md](./runner-image.md). No container
   changes are needed for the cache.

   The local disk cache is ephemeral: `scripts/build_cache.py` defaults
   `SCCACHE_DIR` to `${TMPDIR:-/tmp}/sccache` and `SCCACHE_CACHE_SIZE` to `2G`.
   Stateless CI/Aglio containers therefore start with an empty local disk cache
   every run and rely on S3 for reuse; no persistent directory is required.
   An explicitly exported `SCCACHE_DIR` / `SCCACHE_CACHE_SIZE` is preserved.

2. Export the same S3 variables used by `scripts/publish_firmware_s3.py`:

   ```sh
   export AWS_BUCKET_NAME=...
   export AWS_USER_ID=...
   export AWS_USER_KEY=...
   # Optional:
   export AWS_REGION=...            # or AWS_DEFAULT_REGION
   export AWS_ENDPOINT_URL=...      # or S3_ENDPOINT_URL
   ```

   When no region is set, `scripts/build_cache.py` discovers the bucket region
   with boto3, the same way the firmware publisher does. If boto3 is missing
   from PlatformIO's Python environment, it retries through the system
   `python3`; set `AWS_REGION` if neither has boto3. If discovery is
   unavailable, the build continues without the cache and prints a notice.

3. Run the normal build:

   ```sh
   pio run -e x4pro
   pio run -e simulator_x4_pro
   pio run -t unit-tests
   python3 web-preview/build/build.py
   python3 scripts/build_apps.py
   ```

   Direct CMake invocations can use the shared environment wrapper:

   ```sh
   python3 scripts/with_object_cache.py -- cmake -S test -B build/test -DCMAKE_BUILD_TYPE=Release
   python3 scripts/with_object_cache.py -- cmake --build build/test
   ```

   `test/CMakeLists.txt` enables sccache as the C/C++ compiler launcher when
   `SCCACHE_BUCKET` is present, so `pio run -t unit-tests` and wrapper-driven
   CMake builds use the cache automatically.

`scripts/build_cache.py` runs as a PlatformIO pre-build script and maps the
existing variables to sccache:

- `AWS_USER_ID` → `AWS_ACCESS_KEY_ID`
- `AWS_USER_KEY` → `AWS_SECRET_ACCESS_KEY`
- `AWS_BUCKET_NAME` → `SCCACHE_BUCKET`
- `AWS_REGION` / `AWS_DEFAULT_REGION` (or discovery) → `SCCACHE_REGION`
- `AWS_ENDPOINT_URL` / `S3_ENDPOINT_URL` → `SCCACHE_ENDPOINT`
- `SCCACHE_S3_KEY_PREFIX=build-cache/crosspoint/v1`
- `SCCACHE_BASEDIRS=<project root>` (absolute checkout path is stripped from keys)
- `SCCACHE_DIR=${TMPDIR:-/tmp}/sccache` (ephemeral default; existing value preserved)
- `SCCACHE_CACHE_SIZE=2G` (existing value preserved)
- `SCCACHE_MULTILEVEL_CHAIN=disk,s3`
- `SCCACHE_MULTILEVEL_WRITE_ERROR_POLICY=ignore`
- `SCCACHE_IGNORE_SERVER_IO_ERROR=1` and a bounded S3 read timeout so cache
  failures fall back to local compilation instead of failing the build.

The same settings are applied by `scripts/with_object_cache.py`, the CMake
launcher, the simulator pre-build hook, the web-preview builder and the native
app builder. Every compile entry point invokes compilers through the fail-open
`scripts/sccache_compiler.py` launcher instead of calling `sccache` directly.

Credentials, the bucket name and the endpoint are never printed.

## Expected logs and stats

A build with the cache configured prints one line such as:

```text
[build-cache] object cache enabled via sccache (S3 prefix build-cache/crosspoint/v1)
```

On a cold build, C/C++ translation units are compiled and uploaded; a shared
checkout or another worker with the same compiler inputs gets cache hits. Use
`sccache --show-stats` to inspect compile requests, hits, misses, errors and
cache locations. Force recompilation for a cold/warm check by removing the
PlatformIO build directory (and the local SCons `.cache` directory if present),
then rebuilding with `pio run -e x4pro`. The normal link step still runs and
the final binary is not expected to be byte-identical across build times.

sccache warnings about S3 write/read failures are expected when the bucket is
temporarily unavailable; with the fail-open settings above they do not fail
the build.

## Disable or fail-open behavior

Set `CROSSPOINT_OBJECT_CACHE=0` to disable the cache explicitly for a build:

```sh
CROSSPOINT_OBJECT_CACHE=0 pio run -e x4pro
```

The build also proceeds normally without the cache, with one concise
non-sensitive notice, when sccache is not installed, a required S3 variable is
missing, the bucket region cannot be discovered, or the cache backend is
unreachable. Cache errors never fail the build. GitHub Actions builds are
explicitly left uncached (`is_github_actions` in `scripts/build_cache.py`).

The compiler launcher also fails open per translation unit: if a local sccache
invocation exits non-zero with an sccache infrastructure/fatal marker (for
example `sccache: encountered fatal error`, a server connection failure, or an
error hashing an input file), the launcher prints one non-sensitive warning and
retries that single compile directly with the real compiler. Normal compiler
errors and successful cache hits/misses are passed through unchanged. Fallback
warnings never include credentials, bucket names or captured sccache output.

## Cache keys and correctness limits

sccache keys each object on the full preprocessed input (source, transitive
headers, generated headers, macros, includes and compiler command line), the
compiler/assembler binary and version, and the checkout paths after
`SCCACHE_BASEDIRS` normalization. The `.o` and `.d` outputs are stored as one
cache entry.

- Generated headers (`build_html.py`, `gen_i18n.py`, `gen_app_exports.py`,
  shared font tables) are recreated during pre-build and hashed by content:
  unchanged content hits, changed content invalidates dependent translation
  units.
- `scripts/git_branch.py` adds the Git branch/commit define only to sources
  that reference `CROSSPOINT_VERSION`, so a commit change misses only those
  translation units.
- SdFat's `CompileDateTime.h` is patched by
  `scripts/sdfat_patches/0004-deterministic-compile-datetime.patch` to use a
  fixed fallback timestamp of `2026-01-01T00:00:00Z` instead of `__DATE__` /
  `__TIME__`. The X4 Pro has a runtime clock; this fixed date is only the
  library's fallback for filesystem metadata and keeps SdFat object keys stable.
- `SdFirmwareUpdateActivity.cpp` and two ESP32 framework files
  (`chip-debug-report.cpp`, `firmware_msc_fat.c`) still embed
  `__DATE__`/`__TIME__`. sccache disables its preprocessor fast path for such
  sources and keys on preprocessed output, so a stale timestamp is never served;
  those few units (about 3 of 842 on `x4pro`) may miss across time.
- The link step is not cached. Archives, firmware images, test execution,
  simulator links and web-preview links are outside sccache.

## Prebuilt artifact cache

The prebuilt artifact cache lets app tasks download the latest verified X4 Pro
firmware binaries, native simulator build tree and web-preview build inputs
without compiling firmware translation units. Aglio containers start with an
empty disk, so this cache is the persistent source of those build inputs.

### Layout and immutable packages

```text
firmwares/prebuilt/
  latest.json                                      sole mutable pointer
  <firmware-key>/<build-id>/                       immutable package
    firmware/crosspoint-<version>-x4pro.bin
    firmware/crosspoint-<version>-x4pro-full.bin
    firmware/provenance.json
    simulator/simulator_x4_pro-build.tar.zst
    web-preview/web-preview-objects.tar.zst
    manifest.json
```

- `firmware-key` is a deterministic SHA-256 of firmware-affecting inputs only:
  `src/`, `lib/`, `include/`, `sdk/`, the `freeink-sdk` submodule revision,
  `boards/`, partitions, `platformio.ini`, `platformio.sim.ini` and build
  scripts that affect firmware/simulator output. It deliberately excludes
  `apps/`, examples, docs, tests, workflows, READMEs and app-only build scripts.
- `preview-key` is `firmware-key` plus `web-preview/build/` and the other
  web-preview build inputs (excluding `apps/`). A change under
  `web-preview/build/` changes only `preview-key`.
- `apps-key` hashes bundled app sources `apps/` and app SDK/framework inputs for
  metadata only. It is not required to match for firmware/preview object reuse;
  an app-only change can compile and link the changed app against restored
  firmware/preview objects.
- `build-id` is a path-safe UTC timestamp plus short commit SHA, for example
  `20261219T210000Z-abc1234`, so rolling/concurrent runs never overwrite an
  existing package.
- The simulator archive contains the native build tree/objects, SCons signature
  data (`.cache/.sconsign*.dblite`) and reusable `.pio/libdeps/simulator_x4_pro`
  files, with bundled-app objects omitted and the baseline `program` included.
- The web-preview archive contains Emscripten firmware objects and metadata in
  `web-preview/build/.build/obj/` (bundled-app objects omitted), plus the
  baseline emulator bundle (`firmware.js`, `firmware.wasm`, `firmware.data`,
  staged apps and provenance). `web-preview/build/build.py` uses a stable
  `CROSSPOINT_VERSION` define for cached objects and records the real commit,
  version and title in `provenance.json`.
- `manifest.json` records schema version, keys, source commit/version/timestamp,
  artifact keys, sizes and SHA-256 checksums.
- `latest.json` records the keys, `build-id`, manifest key/size/checksum and
  source metadata. It is written **last**, only after every immutable object in
  that package uploaded successfully, and only by the trusted `main` workflow.
  Unmerged branches, PRs and cards must never update `latest.json`.

### Publisher workflow

`.github/workflows/prebuilt.yml` runs on pushes to `main` and
`workflow_dispatch` with a non-cancelling concurrency group. It builds
`x4pro-gh_release`, `simulator_x4_pro`, the bundled baseline SD-card apps and
the web-preview baseline using the pinned CI toolchains, then calls:

```bash
python3 scripts/publish_prebuilt_s3.py --version <version> --commit <sha> --latest
```

`scripts/publish_prebuilt_s3.py` reuses the credentials/region discovery
conventions of `scripts/publish_firmware_s3.py`, validates every key stays under
`firmwares/prebuilt/`, supports `--dry-run`, uploads immutable objects first and
updates `latest.json` last. `--latest` refuses any ref other than
`refs/heads/main`; the workflow also checks the ref before uploading. If the S3
secrets are absent, the workflow emits a visible warning and skips only the
upload step. The existing `web-preview/publish.py` workflow and the public
version switcher under `firmwares/web-preview/` are unchanged. GitHub Actions
compiles remain uncached; the prebuilt cache is a separate artifact cache.

### Download and fallback

Restore from a checkout with:

```bash
python3 scripts/prebuilt_cache.py download --profile firmware|simulator|web-preview|all
```

`all` is the default. The script reads `latest.json`, computes local keys and
validates schema, keys, sizes and SHA-256 checksums before writing anything. It
only writes under ignored/build paths:

- `build/prebuilt/firmware/` — firmware binaries, provenance and marker;
- `.pio/build/project.checksum`, `.pio/build/simulator_x4_pro/`,
  `.pio/libdeps/simulator_x4_pro/` and `.cache/` — native simulator build
  tree/signatures, PlatformIO project checksum and marker (plus the ignored
  generated headers under `src/*.generated.h` and `lib/I18n/` that PlatformIO
  includes in its checksum);
- `web-preview/build/.build/` and `web-preview/emulator/` — firmware objects,
  baseline bundle and marker (baseline app bins also seed `build/apps/` for
  changed-app `--apps-dir` use).

If the local `firmware-key` differs from `latest.json`, restore refuses to use
stale firmware and prints full-build fallback commands. If only `apps-key`
differs, restore proceeds so the changed app can be compiled and linked. A
`preview-key` mismatch refuses only the web-preview profile. Missing S3
configuration, network/S3 errors, missing `latest.json` or corrupt checksums
also produce a concise non-sensitive notice and nonzero status with fallback
commands. Repeat downloads with matching markers are idempotent. Simulator and
web-preview build paths validate their restored markers against current keys
and clear incompatible objects rather than mixing stale headers/objects.

## Retention, lifecycle and IAM

Both caches are content-addressed and never overwritten by a different source
state: old build-cache entries and old prebuilt packages remain usable by other
branches, rollbacks and concurrent workers. Prebuilt package objects are
immutable; only `firmwares/prebuilt/latest.json` is mutable.

Use separate S3 lifecycle policies:

- expire `build-cache/` entries after 30 days;
- give `firmwares/prebuilt/` its own explicit lifecycle policy (for example
  keep the newest packages for 90 days, expire non-current immutable packages
  older than that, and never expire `latest.json` by age alone). Keep
  `firmwares/firmware/`, `firmwares/web-preview/` and app release assets on
  their existing release policies.

Read-only restore needs `s3:GetObject` for objects beneath
`firmwares/prebuilt/*` (and `s3:ListBucket` with that prefix so a missing key
returns `404 Not Found` instead of `403`). Publishing additionally needs
`s3:PutObject` beneath `firmwares/prebuilt/*`. Minimal IAM covering both
caches:

```json
{
  "Version": "2012-10-17",
  "Statement": [
    {
      "Effect": "Allow",
      "Action": ["s3:GetObject", "s3:PutObject"],
      "Resource": [
        "arn:aws:s3:::<bucket>/build-cache/crosspoint/v1/*",
        "arn:aws:s3:::<bucket>/firmwares/prebuilt/*"
      ]
    },
    {
      "Effect": "Allow",
      "Action": "s3:ListBucket",
      "Resource": "arn:aws:s3:::<bucket>",
      "Condition": {
        "StringLike": {
          "s3:prefix": [
            "build-cache/crosspoint/v1/*",
            "firmwares/prebuilt/*"
          ]
        }
      }
    }
  ]
}
```

sccache reads/writes cache entries with `GetObject`/`PutObject` and does not
list the bucket; `s3:ListBucket` is still needed so missing entries return
`404 Not Found` instead of `403 Access Denied`. Restore only needs `GetObject`
and `ListBucket`; the main-only publisher needs `PutObject` as well. The
publisher and restore script never print credentials, bucket names or endpoint
URLs.


## Runner image activation

[`docker/runner/Dockerfile`](../docker/runner/Dockerfile) installs sccache
0.21.0 for `linux/amd64` and `linux/arm64` with pinned SHA-256 checks and a
build-time `sccache --version` check.

[`.github/workflows/runner-image.yml`](../.github/workflows/runner-image.yml)
publishes the multi-arch custom runner image. It runs on pushes to `main` that
touch `docker/runner/**` or the workflow file, and also supports
`workflow_dispatch` and `runner-image-*` tags. It does not run on pull requests,
so a change to the Dockerfile is published only after it merges. The workflow
publishes the immutable tag
`ghcr.io/onurcancamci/aglio-runner-crossp:<full-commit-sha>` (never `latest`).

After merging a runner-image change:

1. Verify the workflow run for the merge commit succeeds. If the automatic
   trigger did not run, run `workflow_dispatch` on `main`.
2. Set the project runner image rule with `project_runner_image_set` to
   `ghcr.io/onurcancamci/aglio-runner-crossp:<merge-sha>` before any integration
   job can use the new image.
3. Ensure the Aglio worker serving the image advertises the `runner:crossp`
   label.
