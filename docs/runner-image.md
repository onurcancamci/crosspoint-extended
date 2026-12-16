# Custom runner image

This project uses a custom Aglio runner image with the CrossPoint X4 Pro
toolchain baked in, so jobs do not reinstall it on every run.

- Image: `ghcr.io/onurcancamci/aglio-runner-crossp`
- Immutable tag pattern: `<full-git-commit-sha>` (for example
  `ghcr.io/onurcancamci/aglio-runner-crossp:<sha>`), never `latest`
- Dockerfile: [`docker/runner/Dockerfile`](../docker/runner/Dockerfile)
- Matching worker label: `runner:crossp` (multi-arch: `linux/amd64` and `linux/arm64`)
- Publishing workflow: [`.github/workflows/runner-image.yml`](../.github/workflows/runner-image.yml)
  builds and pushes on changes to `docker/runner/**` on `main`, using
  `GITHUB_TOKEN` with `packages: write`. Pushing a tag matching
  `runner-image-*` also publishes the image for that commit.

## What is baked in

On top of `ghcr.io/aglio-xyz/aglio-runner:latest`:

- Python 3.13.18 (mise), matching CI, plus a PlatformIO virtualenv
- pioarduino PlatformIO Core 6.1.19, the pinned `platform-espressif32` 55.03.311
  platform, Arduino framework, `xtensa-esp-elf` 14.2.0 toolchain and the Python
  build helpers used by the X4 Pro pipeline (other MCU library sets are
  pruned, since this project only targets Xteink X4 Pro)
- `cmake` and `ninja` for `pio run -t unit-tests` (`test/` gtest suites)
- `clang-format` 21.1.8 for `./bin/clang-format-fix`
- Emscripten 6.0.6 under `/opt/emsdk` (activated via
  `/etc/profile.d/emsdk.sh`) for `web-preview` wasm builds, matching
  `.github/workflows/web-preview.yml`
- `boto3>=1.35` in the Python 3.13 environment for S3 publishing and the local
  firmware manager
- Playwright 1.66.0 and Chromium under `/opt/ms-playwright` (also linked as
  `/usr/bin/chromium`) for `web-preview` screenshots and interaction, plus the
  Chromium runtime libraries and SDL2/OpenSSL headers for simulator builds

Project dependencies (`platformio.ini` libraries, `requirements.txt`) are not
baked into the image; they stay in the repository.

## Worker host access

The image is published to GitHub Container Registry. If the package is public,
no worker login is needed. If it is private, log the Docker daemon used by the
worker host in to GHCR with a token that can read packages (`read:packages`):

```sh
echo "$GHCR_READ_TOKEN" | docker login ghcr.io -u onurcancamci --password-stdin
```

The worker pulls the project-wide image rule saved with
`project_runner_image_set`. A worker serving this image should advertise the
`runner:crossp` label so routing stays aligned with the image it actually runs.

## Local build

```sh
docker build --platform linux/amd64 -t ghcr.io/onurcancamci/aglio-runner-crossp:local docker/runner
docker run --rm ghcr.io/onurcancamci/aglio-runner-crossp:local \
  bash -lc 'python3 --version && pio --version && clang-format --version && emcc --version && python3 -c "import boto3" && playwright --version && git --version'
```
