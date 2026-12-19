# Shared S3 object cache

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

## Retention, lifecycle and IAM

Cache entries are content-addressed. The build script never deletes or
overwrites old entries when source files change, so other branches, rollbacks
and concurrent workers keep using their entries. There is no delete/list logic
in the build script.

Recommended S3 lifecycle rule: expire objects beneath the `build-cache/` prefix
after 30 days. Keep `firmwares/` on its own lifecycle policy.

Minimal IAM permissions for a read/write cache, scoped to the cache prefix:

```json
{
  "Version": "2012-10-17",
  "Statement": [
    {
      "Effect": "Allow",
      "Action": ["s3:GetObject", "s3:PutObject"],
      "Resource": "arn:aws:s3:::<bucket>/build-cache/crosspoint/v1/*"
    },
    {
      "Effect": "Allow",
      "Action": "s3:ListBucket",
      "Resource": "arn:aws:s3:::<bucket>",
      "Condition": {
        "StringLike": {"s3:prefix": ["build-cache/crosspoint/v1/*"]}
      }
    }
  ]
}
```

sccache reads cache entries with `GetObject` and writes them with `PutObject`.
It does not list the bucket, but `s3:ListBucket` is needed so a missing entry
returns `404 Not Found` instead of `403 Access Denied`.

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
