# QEMU X4 Pro harness

The QEMU harness boots the **real** `qemu_x4pro` firmware on an emulated
Xteink X4 Pro (ESP32-S3, 16 MB flash, 8 MB octal PSRAM, SSD1677 800×480 panel,
GT911 touch, buttons, SDMMC/FAT SD card, RTC, CW2017 gauge) and exposes a
persistent, scriptable session for agents and humans. Real `/Apps/*.bin`
binaries are loaded from the FAT SD image through the real `AppHostActivity`
ELF loader and executed from PSRAM through the S3 cache MMU.

It is a development harness, not a test suite: there are no golden-image
assertions and no CI changes.

## Setup

Host dependencies (Debian/Ubuntu):

```sh
sudo apt-get install -y \
  meson ninja-build flex bison patch git python3 \
  libglib2.0-dev libpixman-1-dev libgcrypt20-dev \
  dosfstools mtools
# optional:
sudo apt-get install -y python3-tk   # for scripts/qemu/viewer.py
sudo apt-get install -y libsdl2-dev   # QEMU window (auto-enabled by setup_qemu.py when found)
```

Build the pinned ESP32-S3 QEMU fork with the CrossPoint board devices:

```sh
python3 scripts/qemu/setup_qemu.py
```

`setup_qemu.py` downloads the pinned Espressif QEMU source tarball
(`qemu/upstream.patch` + `qemu/overlay/` are applied on top), verifies its
SHA-256, builds `qemu-system-xtensa` in `.cache/qemu/`, and points
`.cache/qemu/current` at it. No binaries are committed. `--clean` re-extracts
the source tree. When SDL2 development headers are present the QEMU build
enables its SDL display automatically; otherwise it is built headless.

Build the firmware and flash image:

```sh
pio run -e qemu_x4pro
python3 scripts/qemu/build_image.py
```

`qemu_x4pro` is the normal `x4pro` setup with UART0 logging instead of USB-CDC
and without `CROSSPOINT_WAIT_FOR_USB_SERIAL`; it is defined in
`platformio.qemu.ini`. `build_image.py` produces the 16 MB merged flash image at
`.cache/qemu/firmware-merged.bin` (bootloader @ `0x0`, partition table @
`0x8000`, app @ `0x10000`).

## Start and use a session

```sh
# Starts QEMU headless, copies/creates the session SD image, waits for Home.
python3 scripts/qemu/harness.py start

python3 scripts/qemu/harness.py status
python3 scripts/qemu/harness.py tap 110 637          # Apps
python3 scripts/qemu/harness.py wait_refresh
python3 scripts/qemu/harness.py screenshot --out /tmp/home.png
python3 scripts/qemu/harness.py logs --tail 30
python3 scripts/qemu/harness.py mem
python3 scripts/qemu/harness.py serial CMD:MEM
python3 scripts/qemu/harness.py stop
```

Every command prints one JSON object on stdout and exits non-zero on error.
A session is one daemon process + one QEMU instance + one SD image + one log
stream. Multiple sessions can run in parallel; pass `--session ID` or set
`CROSSPOINT_QEMU_SESSION` (the CLI auto-selects when exactly one session is
active).

Useful options:

- `start --image template.img --state-dir DIR --boot-timeout MS`
  `--image` is copied into the session; without it a FAT32 template with
  `/Apps` and `/.crosspoint` is created atomically (apps from
  `build/apps/*.bin` are included when present).
- `start --cache-mode strict|fast` selects PSRAM cache coherence. `strict` is
  the default and enforces `esp_cache_msync`; `fast` uses coherent RAM for
  faster bring-up when cache behaviour is not under test. `status` reports the
  active `cache_mode`.
- `reset [--restore-sd]` hard-restarts QEMU. The same SD image is kept so app
  saves survive reboot; `--restore-sd` copies the template over it again.
- `screenshot --out PATH [--raw]` writes an exact 8-bit grayscale 480×800 PNG.
  `--raw` also writes `<out>.bw` (controller BW/LSB plane, 48,000 B),
  `<out>.red` (controller RED/MSB plane, 48,000 B), `<out>.code` (displayed
  2-bit panel code per pixel, 384,000 B one byte per pixel) and
  `<out>.gray` (physical 800×480 displayed grayscale).
- `shot` is an alias for `screenshot`.
- `--upload` (or `shot --upload`) tries to attach the PNG to the board card via
  Aglio MCP, using `/workspace/.aglio/pi/mcp.json` and `AGLIO_CARD_NUMBER`.
  Harness commands never require Aglio; agents can also attach the saved PNG
  with the board `artifact_attach` tool.

### Input

All coordinates are **screenshot pixel coordinates**: native portrait
480×800 (`x` 0..479, `y` 0..799), matching the PNG so what you see is what you
tap.

```sh
python3 scripts/qemu/harness.py tap 110 637 --hold-ms 150
python3 scripts/qemu/harness.py swipe 20 430 360 430 --duration-ms 300
python3 scripts/qemu/harness.py key up click      # up/down/power/home; up|down|click
```

Touch events are injected into the real GT911 I2C device; the firmware GT911
driver, orientation transform, tap/swipe/long-press classifier and the app's
`cp_input_poll` ABI are all unmodified. `key up`/`down` drive the physical side
keys (GPIO0/GPIO7), `key power` drives GPIO3, and `key home` sets the GT911
capacitive Home-key bit.

An observation fence is: input → `wait_refresh` → `screenshot`. `wait_refresh`
waits for the panel refresh counter to advance after `--after SEQ` (or after
the current sequence when omitted) and returns `{seq, mode, changed_rect}`.
Display refresh in the model is immediate (no waveform delay); input holds are
controlled by `--hold-ms` because the real firmware idle loop samples at ~50 ms
slices.

### SD and apps

```sh
python3 scripts/qemu/harness.py install-app build/apps/chess.bin
python3 scripts/qemu/harness.py sd ls /Apps
python3 scripts/qemu/harness.py sd cat /.crosspoint/apps/chess/chess.sav
python3 scripts/qemu/harness.py sd put ./file.txt /file.txt
python3 scripts/qemu/harness.py sd get /file.txt --out ./file.txt
python3 scripts/qemu/harness.py sd rm /file.txt
```

`install-app` and SD mutations stop QEMU, edit the raw FAT32 image with
`mtools`/`dosfstools` (real blocks, not a host-filesystem bypass), restart QEMU
and wait for Home again.

### Peripherals

```sh
python3 scripts/qemu/harness.py periph battery --percent 75
python3 scripts/qemu/harness.py periph usb on
python3 scripts/qemu/harness.py periph time 2026-06-01T12:00:00Z
```

`time` accepts a Unix timestamp or ISO-8601. Defaults: battery 80 %, USB off,
RTC starting at 2026-01-01 00:00:00 UTC and advancing with QEMU time.

### Logs, memory and panics

- `logs [--tail N] [--grep REGEX]` returns UART0 lines from the current boot
  (boot ROM, loader, IDF and firmware logs, panics/backtraces included).
- `mem` sends `CMD:MEM` over the firmware serial hook and returns the live
  `HalMemory::getInternalHeap()` / `getPsramHeap()` values
  (`free`, `total`, `min_free`, `largest`).
- `serial LINE` sends one line to the firmware UART0 input (for example
  `serial CMD:MEM` or a debug serial-hook command) and returns newly emitted log
  lines.
- `status` reports `booting|running|app_running|panicked|stopped`, QEMU
  liveness, last panic text, refresh counter, current app id and last heap
  snapshot. A wedged guest or exceeded command timeout returns an error instead
  of hanging.

### Human viewer / QEMU console

`python3 scripts/qemu/viewer.py --session ID` opens a Tk window streaming the
same session (`python3-tk` required). Mouse press/drag/release maps to touch,
arrow keys to the side keys, space/Return to Home. It reuses the session daemon
and does not affect headless sessions.

The panel device also registers a QEMU graphic console (native 800×480
landscape panel, exact displayed grayscale) so `screendump` works from the HMP
monitor, and `-display sdl` works when QEMU was built with SDL2 support:

```sh
qemu-system-xtensa -machine crosspoint-x4pro -m 8M \
  -drive file=.cache/qemu/firmware-merged.bin,if=mtd,format=raw \
  -drive file=/tmp/session-sd.img,if=sd,format=raw \
  -display none -serial stdio -monitor stdio \
  -chardev socket,id=x4proctrl,path=/tmp/x4ctrl.sock,server=on,wait=off \
  -L .cache/qemu/current/share/qemu
# at the (qemu) prompt:
screendump /tmp/panel.ppm x4pro-epd
```

The device id is `x4pro-epd`; without it `screendump` selects console 0 (the
text console) instead of the panel. Harness screenshots still read the panel
model directly, never the console or SDL surface, so they remain exact and
portrait 480×800.

## Architecture and fidelity

- **QEMU**: pinned Espressif ESP32-S3 SoC with 16 MB flash MTD, 8 MB octal
  PSRAM, S3 cache MMU, FreeRTOS, timers, watchdog, SDMMC host, GDMA, SPI,
  GPIO, UART and the real IDF bootloader/partition/OTA layout.
- **Board devices** (`qemu/overlay/`): `crosspoint-x4pro` machine variant;
  `x4pro_sens` ADC-calibration stub; `esp32s3_cache.c`/`.h` strict PSRAM cache
  coherence overlay; `epd_x4pro` SSD1677 protocol model with BW/RED RAM,
  window addressing, partial updates, inversion data path, 4-level grayscale
  composition and a QEMU graphic console; `esp32s3_gpspi` SPI2 master; `x4pro_i2c`
  PCF8563 RTC and CW2017 gauge; `gt911` touch controller; `x4pro_board`
  control chardev (`STATUS`, `FRAME`, `TOUCH`, `KEY`, `PERIPH`, `RESET`).
- **Display path**: firmware framebuffer → real GfxRenderer/HalDisplay →
  real FreeInkDisplay SSD1677 driver → SPI2 → QEMU panel model. Screenshots are
  read from the panel model, not from SDL or a host framebuffer. Refresh
  completes synchronously with no waveform delay; BUSY stays idle.
- **4-level grayscale**: absolute (`lut_factory_quality`) and overlay
  (`lut_grayscale`) LUTs are recognised from the streamed LUT bytes and the
  displayed image is composed from the controller BW/RED planes using the X4
  Pro measured levels (0/89/204/255). Partial windows retain pixels outside
  the addressed window. Text-AA LUTs use a reasonable 4-level map rather than
  waveform simulation; analog ghosting/waveform timing/temperature/VCOM drift
  are intentionally not modelled.
- **Memory/loader**: separate fixed 8 MB PSRAM and internal SRAM; no host
  malloc backfill. Apps execute from PSRAM mapped through `esp_mmu_map` +
  `MMU_TARGET_PSRAM0` with 64 KB pages; unmapped/invalid MMU entries do not
  translate and fault (an unmapped instruction fetch raises an Xtensa
  InstrPIFAddrError panic with PC/register/backtrace output). The PSRAM and
  internal heaps are the real IDF heaps, so allocations past 8 MB PSRAM or
  internal capacity fail instead of spilling into host or PSRAM memory.
- **Cache coherence**: `strict` mode (default) models the PSRAM data and
  instruction views as separate shadow regions, indexed by PSRAM physical
  pages. D-bus accesses go through the data view; C2M `esp_cache_msync`
  writeback copies the synced 32-byte-line range into PSRAM backing, while M2C
  invalidate copies PSRAM backing into the ICache view. Instruction fetches
  only see code after C2M writeback + M2C instruction invalidate; removing the
  loader sync leaves stale/zero instructions and traps. M2C invalidate on a
  D-bus address refreshes the data view from backing. `fast` mode bypasses the
  shadows and maps both views directly to coherent PSRAM. Cache line/tag
  geometry and timing are not cycle-accurate.
- **Display console/screendump**: the panel model exposes its displayed
  grayscale image through QEMU's graphic console as well as the control socket
  frame dumps. Native console geometry is the 800×480 landscape panel; the
  harness rotates to the 480×800 portrait screenshot that matches touch
  coordinates.
- **Not modelled**: Wi-Fi/RF, USB MSC host, charger chemistry, haptics
  physics, cycle-accurate CPU/PSRAM/SPI timing. Wi-Fi/USB paths fail cleanly or
  are skipped; no host networking is needed for games.
- **Unaltered paths**: `lib/hal/`, display/input/storage drivers and the app
  loader are untouched. Firmware edits are limited to the serial `CMD:MEM`
  debug hook and additive `CROSSPOINT_QEMU`/UART0 build flags.

## Measured latency (development host, TCG, headless)

- Boot to Home: ~2.5 s wall clock (release/optimized QEMU build; debug build
  was ~4 s).
- App launch (real FAT read + ELF relocation + PSRAM mapping + first paint):
  ~2–4 s wall clock for `chess.bin`.
- Tap → next refresh on the Chess board: ~0.1–0.3 s wall clock once the app
  is up; no display waveform delay is added.

Exact numbers vary with host CPU and QEMU optimization; measure on the target
runner before relying on them.

## Troubleshooting

- `qemu-system-xtensa not found`: run `python3 scripts/qemu/setup_qemu.py`, or
  set `CROSSPOINT_QEMU_BIN` / `CROSSPOINT_QEMU_SHARE`.
- `flash image not found`: run `pio run -e qemu_x4pro` then
  `python3 scripts/qemu/build_image.py`, or set `CROSSPOINT_QEMU_FLASH`.
- `mdir`/`mkfs.vfat` missing: install `dosfstools mtools`.
- Boot timeout: inspect `logs --tail 100`; the session log is in the session
  `state_dir/serial.log` shown by `status`. A panic is reported by `status`.
- `wait_refresh` timeout usually means the tap missed (for example during the
  firmware low-power 50 ms polling slice). Retry with a longer `--hold-ms`, or
  check `status`/`logs` to confirm whether the UI changed.
