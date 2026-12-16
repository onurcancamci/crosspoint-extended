#include "SDL.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>

namespace {

constexpr int kPanelWidth = 800;
constexpr int kPanelHeight = 480;

std::mutex g_eventMutex;
std::deque<SDL_Event> g_events;
uint8_t g_keyState[512] = {};

std::mutex g_frameMutex;
uint32_t g_framePixels[kPanelWidth * kPanelHeight] = {};
std::atomic<bool> g_dirty{false};
int g_rotation = 90;
const auto g_start = std::chrono::steady_clock::now();

SDL_Window g_window;
SDL_Renderer g_renderer;
SDL_Texture g_texture;
SDL_Surface g_surface;

}  // namespace

namespace web_preview_sdl {

void reset() {
  std::lock_guard<std::mutex> lock(g_eventMutex);
  g_events.clear();
  std::memset(g_keyState, 0, sizeof(g_keyState));
}

void push_key(int scancode, bool down) {
  if (scancode < 0 || scancode >= static_cast<int>(sizeof(g_keyState))) return;
  SDL_Event event{};
  event.type = down ? SDL_KEYDOWN : SDL_KEYUP;
  event.key.repeat = 0;
  event.key.keysym.scancode = static_cast<SDL_Scancode>(scancode);
  std::lock_guard<std::mutex> lock(g_eventMutex);
  g_keyState[scancode] = down ? 1 : 0;
  g_events.push_back(event);
}

void push_touch(int action, int x, int y) {
  SDL_Event event{};
  if (action == 0) {
    event.type = SDL_MOUSEBUTTONDOWN;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.x = x;
    event.button.y = y;
  } else if (action == 1) {
    event.type = SDL_MOUSEMOTION;
    event.motion.x = x;
    event.motion.y = y;
  } else {
    event.type = SDL_MOUSEBUTTONUP;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.x = x;
    event.button.y = y;
  }
  std::lock_guard<std::mutex> lock(g_eventMutex);
  g_events.push_back(event);
}

uint32_t* frame_pixels() { return g_framePixels; }
int frame_width() { return kPanelWidth; }
int frame_height() { return kPanelHeight; }

int frame_rotation() {
  std::lock_guard<std::mutex> lock(g_frameMutex);
  return g_rotation;
}

bool consume_dirty() { return g_dirty.exchange(false); }

}  // namespace web_preview_sdl

extern "C" {

int SDL_Init(uint32_t) { return 0; }
void SDL_Quit(void) {}
const char* SDL_GetError(void) { return "browser SDL stub"; }
void SDL_SetHint(const char*, const char*) {}
void SDL_Delay(uint32_t ms) {
  if (ms > 0) std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}
uint32_t SDL_GetTicks(void) {
  return static_cast<uint32_t>(
      std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - g_start).count());
}
uint8_t* SDL_GetKeyboardState(int*) {
  std::lock_guard<std::mutex> lock(g_eventMutex);
  return g_keyState;
}
int SDL_PollEvent(SDL_Event* event) {
  std::lock_guard<std::mutex> lock(g_eventMutex);
  if (g_events.empty()) return 0;
  if (event) *event = g_events.front();
  g_events.pop_front();
  return 1;
}

SDL_Window* SDL_CreateWindow(const char*, int, int, int, int, uint32_t) { return &g_window; }
SDL_Renderer* SDL_CreateRenderer(SDL_Window*, int, uint32_t) { return &g_renderer; }
void SDL_SetWindowSize(SDL_Window*, int, int) {}
int SDL_RenderSetLogicalSize(SDL_Renderer*, int, int) { return 0; }
SDL_Texture* SDL_CreateTexture(SDL_Renderer*, uint32_t, int, int, int) { return &g_texture; }
int SDL_UpdateTexture(SDL_Texture*, const SDL_Rect*, const void* pixels, int pitch) {
  if (!pixels) return -1;
  std::lock_guard<std::mutex> lock(g_frameMutex);
  if (pitch == kPanelWidth * static_cast<int>(sizeof(uint32_t))) {
    std::memcpy(g_framePixels, pixels, sizeof(g_framePixels));
  } else {
    const int rows = std::min(kPanelHeight, pitch > 0 ? kPanelHeight : 0);
    const auto* src = static_cast<const uint8_t*>(pixels);
    for (int row = 0; row < rows; ++row) {
      std::memcpy(g_framePixels + row * kPanelWidth, src + row * pitch, kPanelWidth * sizeof(uint32_t));
    }
  }
  return 0;
}
int SDL_RenderClear(SDL_Renderer*) { return 0; }
int SDL_RenderCopy(SDL_Renderer*, SDL_Texture*, const SDL_Rect*, const SDL_Rect*) {
  std::lock_guard<std::mutex> lock(g_frameMutex);
  g_rotation = 0;
  return 0;
}
int SDL_RenderCopyEx(SDL_Renderer*, SDL_Texture*, const SDL_Rect*, const SDL_Rect*, double angle, const SDL_Rect*,
                     int) {
  int degrees = static_cast<int>(angle) % 360;
  if (degrees < 0) degrees += 360;
  std::lock_guard<std::mutex> lock(g_frameMutex);
  g_rotation = degrees;
  return 0;
}
void SDL_RenderPresent(SDL_Renderer*) { g_dirty.store(true); }
int SDL_GetRendererOutputSize(SDL_Renderer*, int* w, int* h) {
  if (w) *w = kPanelWidth;
  if (h) *h = kPanelHeight;
  return 0;
}
int SDL_RenderReadPixels(SDL_Renderer*, const SDL_Rect*, uint32_t, void* pixels, int pitch) {
  if (!pixels) return -1;
  std::lock_guard<std::mutex> lock(g_frameMutex);
  std::memcpy(pixels, g_framePixels, sizeof(g_framePixels));
  (void)pitch;
  return 0;
}
SDL_Surface* SDL_CreateRGBSurfaceWithFormatFrom(void*, int, int, int, int, uint32_t) { return &g_surface; }
int SDL_SaveBMP(SDL_Surface*, const char*) { return 0; }
void SDL_FreeSurface(SDL_Surface*) {}

}  // extern "C"
