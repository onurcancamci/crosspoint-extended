ARG BASE_IMAGE=ghcr.io/aglio-xyz/aglio-runner:latest
FROM ${BASE_IMAGE}

SHELL ["/bin/bash", "-o", "pipefail", "-c"]

ARG DEBIAN_FRONTEND=noninteractive
ARG TARGETARCH
ARG PYTHON_VERSION=3.13.18
ARG PIOARDUINO_VERSION=6.1.19
ARG ESP32_PLATFORM_URL=https://github.com/pioarduino/platform-espressif32/releases/download/55.03.311/platform-espressif32.zip
ARG CLANG_FORMAT_VERSION=21.1.8
ARG EMSCRIPTEN_VERSION=6.0.6
ARG PLAYWRIGHT_VERSION=1.66.0
ARG CPPCHECK_VERSION=2.20.1
ARG CPPCHECK_SHA256=97634b598b8adf23e6cbd75aec5a8ac2d8b5f49f53e6a145b1c8380525c48a91
ARG SCCACHE_VERSION=0.21.0
ARG SCCACHE_SHA256_AMD64=178e37c0b0d48f8f95f72b6ea9e1f2c1327be93822dc98de36d25c851dc65c80
ARG SCCACHE_SHA256_ARM64=3665b29aa28a6bf40eb13cbc559a0597822d3cf6c868015de1dacd8372266918

USER root

# System tools the stock general runner lacks:
# - cmake/ninja for the host gtest suite (pio run -t unit-tests)
# - SDL2/OpenSSL headers for the simulator/web-preview wasm prerequisite
# - extra Chromium runtime libraries for a full (not headless-shell-only) browser
# - libpcre3-dev, for rebuilding the bundled cppcheck with working PCRE rules support
RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        cmake ninja-build pkg-config libexpat1-dev libpcre3-dev \
        curl ca-certificates \
        libsdl2-dev libssl-dev \
        libgtk-3-0 libxss1 libx11-xcb1 libxcursor1 libxi6 libxtst6 \
    && rm -rf /var/lib/apt/lists/* /usr/share/doc/* /usr/share/man/* /usr/share/info/*

# Repository CI pins Python 3.13 for PlatformIO and build scripts. The stock
# general image only carries Debian Python 3.11, so install the pinned runtime
# with mise (already present in the base image).
RUN mise install "python@${PYTHON_VERSION}" \
    && mise use --global "python@${PYTHON_VERSION}" \
    && aglio-mise-reshim \
    && test "$(python3 --version)" = "Python ${PYTHON_VERSION}" \
    && python3 -m venv /opt/pio-venv

# PlatformIO (pioarduino core) plus the Python build helpers the firmware
# pipeline needs, and clang-format 21 for the repository format check.
# Project dependencies from platformio.ini / requirements.txt stay in the repo.
RUN /opt/pio-venv/bin/python -m pip install --no-cache-dir --upgrade pip \
    && /opt/pio-venv/bin/python -m pip install --no-cache-dir \
        "https://github.com/pioarduino/platformio-core/archive/refs/tags/v${PIOARDUINO_VERSION}.zip" \
        "clang-format==${CLANG_FORMAT_VERSION}" \
        "littlefs-python==0.19.2" "fatfs-ng==0.1.16" "pyyaml==6.0.5" \
        "rich-click==1.9.9" "zopfli==0.4.3" "intelhex==2.3.0" "rich==15.0.0" \
        "urllib3==1.26.20" "cryptography==51.0.1" "certifi==2026.11.20" \
        "ecdsa==0.19.2" "bitstring==4.3.1" "reedsolo==1.7.0" \
        "esp-idf-size==2.4.0" "esp-coredump==1.19.0" \
    && ln -sf /opt/pio-venv/bin/pio /usr/local/bin/pio \
    && ln -sf /opt/pio-venv/bin/clang-format /usr/local/bin/clang-format \
    && ln -sf /opt/pio-venv/bin/clang-format /usr/local/bin/clang-format-21

# Bake the ESP32-S3 platform, Arduino framework and compiler toolchain used by
# x4pro/x4pro-gh_release. A minimal bootstrap sketch makes PlatformIO run
# idf_tools and unpack the real xtensa compiler into the image; it has no
# project libraries, so assets from the repository are still resolved per job.
RUN /opt/pio-venv/bin/pio pkg install --global --platform "${ESP32_PLATFORM_URL}" \
    && mkdir -p /tmp/pio-bootstrap/src \
    && printf '[env:bootstrap]\nplatform = %s\nboard = esp32-s3-devkitc1-n16r8\nframework = arduino\ncheck_tool = cppcheck\n' "${ESP32_PLATFORM_URL}" > /tmp/pio-bootstrap/platformio.ini \
    && printf 'void setup() {}\nvoid loop() {}\n' > /tmp/pio-bootstrap/src/main.cpp \
    && /opt/pio-venv/bin/pio pkg install -d /tmp/pio-bootstrap \
    && /opt/pio-venv/bin/pio run -d /tmp/pio-bootstrap \
    && /root/.platformio/penv/bin/python -m pip install --no-cache-dir "pioarduino==${PIOARDUINO_VERSION}" \
    && /root/.platformio/penv/bin/pio --version \
    && rm -rf /tmp/pio-bootstrap /root/.platformio/.cache/* \
    && rm -rf /root/.platformio/packages/framework-arduinoespressif32-libs/{esp32,esp32c3,esp32c5,esp32c6,esp32h2,esp32p4,esp32p4_es,esp32s2,hosted}

# PlatformIO's prebuilt tool-cppcheck is linked against a newer glibc and
# expects PCRE1 (libpcre.so.3), so it cannot start on this Debian 12 base.
# Rebuild the same cppcheck release against the image's system libraries.
RUN set -eux; \
    mkdir -p /tmp/cppcheck-src /tmp/cppcheck-build; \
    curl -fsSL -o /tmp/cppcheck.tar.gz \
        "https://github.com/danmar/cppcheck/archive/refs/tags/${CPPCHECK_VERSION}.tar.gz"; \
    echo "${CPPCHECK_SHA256}  /tmp/cppcheck.tar.gz" | sha256sum -c -; \
    tar -xzf /tmp/cppcheck.tar.gz -C /tmp/cppcheck-src --strip-components=1; \
    cmake -S /tmp/cppcheck-src -B /tmp/cppcheck-build \
        -DCMAKE_BUILD_TYPE=Release \
        -DBUILD_GUI=OFF \
        -DBUILD_TESTING=OFF \
        -DHAVE_RULES=ON \
        -DUSE_MATCHCOMPILER=ON \
        -DFILESDIR=/root/.platformio/packages/tool-cppcheck; \
    cmake --build /tmp/cppcheck-build --target cppcheck -j"$(nproc)"; \
    install -m 0755 /tmp/cppcheck-build/bin/cppcheck /root/.platformio/packages/tool-cppcheck/cppcheck; \
    rm -rf /tmp/cppcheck-src /tmp/cppcheck-build /tmp/cppcheck.tar.gz; \
    /root/.platformio/packages/tool-cppcheck/cppcheck --version

# sccache 0.21.0 wraps C/C++ compilations for the shared S3 object cache.
# Install the musl release binary for the target architecture with pinned
# SHA-256 verification and fail the image build if the version does not match.
RUN set -eux; \
    arch="${TARGETARCH:-$(uname -m)}"; \
    case "${arch}" in \
        amd64|x86_64) sccache_asset="x86_64-unknown-linux-musl"; sccache_sha="${SCCACHE_SHA256_AMD64}" ;; \
        arm64|aarch64) sccache_asset="aarch64-unknown-linux-musl"; sccache_sha="${SCCACHE_SHA256_ARM64}" ;; \
        *) echo "Unsupported architecture for sccache: ${arch}" >&2; exit 1 ;; \
    esac; \
    curl -fsSL -o /tmp/sccache.tar.gz \
        "https://github.com/mozilla/sccache/releases/download/v${SCCACHE_VERSION}/sccache-v${SCCACHE_VERSION}-${sccache_asset}.tar.gz"; \
    echo "${sccache_sha}  /tmp/sccache.tar.gz" | sha256sum -c -; \
    tar -xzf /tmp/sccache.tar.gz -C /tmp; \
    install -m 0755 "/tmp/sccache-v${SCCACHE_VERSION}-${sccache_asset}/sccache" /usr/local/bin/sccache; \
    rm -rf /tmp/sccache.tar.gz "/tmp/sccache-v${SCCACHE_VERSION}-${sccache_asset}"; \
    test "$(sccache --version)" = "sccache ${SCCACHE_VERSION}"

# Emscripten 6.0.6 for web-preview wasm builds, matching
# .github/workflows/web-preview.yml. Install under /opt and source emsdk_env.sh
# from /etc/profile.d so login shells (the runner's job shell) have emcc/em++.
RUN git clone --depth 1 https://github.com/emscripten-core/emsdk.git /opt/emsdk \
    && cd /opt/emsdk \
    && ./emsdk install "${EMSCRIPTEN_VERSION}" \
    && ./emsdk activate "${EMSCRIPTEN_VERSION}" \
    && printf 'source /opt/emsdk/emsdk_env.sh >/dev/null 2>&1\n' > /etc/profile.d/emsdk.sh \
    && chmod 0644 /etc/profile.d/emsdk.sh \
    && bash -lc 'emcc --version'

ENV EMSDK=/opt/emsdk \
    EM_CONFIG=/opt/emsdk/.emscripten
ENV PATH="/opt/emsdk:/opt/emsdk/upstream/emscripten:${PATH}"

# Python package for S3 publishing and the local firmware manager.
RUN python3 -m pip install --no-cache-dir "boto3>=1.35" \
    && python3 -c 'import boto3; print(boto3.__version__)'

# Playwright + Chromium for web-preview screenshots and interaction. Browsers
# live under /opt so the runner's /root/.cache/ms-playwright cache volume does
# not shadow the baked copy.
ENV PLAYWRIGHT_BROWSERS_PATH=/opt/ms-playwright
RUN python3 -m venv /opt/playwright-venv \
    && /opt/playwright-venv/bin/python -m pip install --no-cache-dir "playwright==${PLAYWRIGHT_VERSION}" \
    && /opt/playwright-venv/bin/playwright install chromium \
    && ln -sf /opt/playwright-venv/bin/playwright /usr/local/bin/playwright \
    && CHROME="$(find /opt/ms-playwright -type f -path '*/chrome-linux*/chrome' | head -n1)" \
    && test -n "${CHROME}" \
    && ln -sf "${CHROME}" /usr/bin/chromium \
    && ln -sf "${CHROME}" /usr/local/bin/chromium

RUN git --version \
    && python3 --version \
    && pio --version \
    && /root/.platformio/packages/tool-cppcheck/cppcheck --version \
    && clang-format --version \
    && sccache --version \
    && emcc --version \
    && python3 -c 'import boto3' \
    && playwright --version \
    && test -x /usr/bin/chromium

WORKDIR /workspace

CMD ["sleep", "infinity"]
