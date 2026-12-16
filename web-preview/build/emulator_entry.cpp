// Browser preview entry point.
//
// The firmware is the same simulator build, wrapped in a tiny harness that
// starts setup()/loop() on a worker thread and exposes the display/input C ABI
// used by web-preview/emulator.js.

#include <HalDisplay.h>
#include <HalGPIO.h>
#include <SDL.h>
#include <SimulatorLifecycle.h>
#include <emscripten/emscripten.h>

#include <thread>

extern void setup();
extern void loop();

namespace {

void firmwareLoop() {
  while (!display.shouldQuit()) {
    gpio.beginFrame();
    loop();
    display.presentIfNeeded();
  }
}

bool firmwareStarted = false;

}  // namespace

extern "C" {

// Called from emulator.js after the browser has mounted the persistent virtual
// SD card at /fs_, so firmware setup never observes a half-initialized card.
void firmware_start() {
  if (firmwareStarted) return;
  firmwareStarted = true;
  setup();
  std::thread(firmwareLoop).detach();
}

uint32_t* firmware_frame_ptr() { return web_preview_sdl::frame_pixels(); }
int firmware_frame_width() { return web_preview_sdl::frame_width(); }
int firmware_frame_height() { return web_preview_sdl::frame_height(); }
int firmware_frame_rotation() { return web_preview_sdl::frame_rotation(); }
int firmware_consume_dirty() { return web_preview_sdl::consume_dirty() ? 1 : 0; }
void firmware_touch(int action, int x, int y) { web_preview_sdl::push_touch(action, x, y); }
void firmware_key(int scancode, int down) { web_preview_sdl::push_key(scancode, down != 0); }

}  // extern "C"

int main(int argc, char** argv) {
  SimulatorLifecycle::initProcessArgs(argv);
  emscripten_exit_with_live_runtime();
  return 0;
}
