// Minimal SDL2 compatibility shim for the browser preview.
//
// The desktop simulator renders through SDL2. In the browser build the same
// simulator HAL sources are compiled against this header instead: there is no
// native window, events are injected from emulator.js, and the final frame is
// copied into a buffer that emulator.js paints on a canvas.

#pragma once

#include <cstdint>

typedef int SDL_bool;

enum SDL_Scancode {
  SDL_SCANCODE_UNKNOWN = 0,
  SDL_SCANCODE_A = 4,
  SDL_SCANCODE_H = 11,
  SDL_SCANCODE_P = 19,
  SDL_SCANCODE_S = 22,
  SDL_SCANCODE_T = 23,
  SDL_SCANCODE_RETURN = 40,
  SDL_SCANCODE_ESCAPE = 41,
  SDL_SCANCODE_PAGEUP = 75,
  SDL_SCANCODE_PAGEDOWN = 78,
  SDL_SCANCODE_RIGHT = 79,
  SDL_SCANCODE_LEFT = 80,
  SDL_SCANCODE_DOWN = 81,
  SDL_SCANCODE_UP = 82,
};

enum {
  SDL_QUIT = 0x100,
  SDL_KEYDOWN = 0x300,
  SDL_KEYUP = 0x301,
  SDL_MOUSEMOTION = 0x400,
  SDL_MOUSEBUTTONDOWN = 0x401,
  SDL_MOUSEBUTTONUP = 0x402,
};

enum { SDL_BUTTON_LEFT = 1 };

enum {
  SDL_INIT_VIDEO = 0x00000020,
  SDL_WINDOW_SHOWN = 0x00000004,
  SDL_WINDOW_BORDERLESS = 0x00000010,
  SDL_WINDOW_ALLOW_HIGHDPI = 0x00002000,
  SDL_WINDOWPOS_UNDEFINED = 0x1FFF0000,
  SDL_RENDERER_ACCELERATED = 0x00000002,
  SDL_TEXTUREACCESS_STREAMING = 1,
  SDL_PIXELFORMAT_ARGB8888 = 0x16362004,
  SDL_FLIP_NONE = 0,
};

#define SDL_HINT_RENDER_SCALE_QUALITY "SDL_RENDER_SCALE_QUALITY"

struct SDL_Window {};
struct SDL_Renderer {};
struct SDL_Texture {};
struct SDL_Surface {};

struct SDL_Rect {
  int x;
  int y;
  int w;
  int h;
};

struct SDL_Keysym {
  SDL_Scancode scancode;
};

struct SDL_KeyboardEvent {
  uint32_t type;
  uint8_t repeat;
  SDL_Keysym keysym;
};

struct SDL_MouseMotionEvent {
  uint32_t type;
  int x;
  int y;
};

struct SDL_MouseButtonEvent {
  uint32_t type;
  uint8_t button;
  int x;
  int y;
};

union SDL_Event {
  uint32_t type;
  SDL_KeyboardEvent key;
  SDL_MouseMotionEvent motion;
  SDL_MouseButtonEvent button;
};

extern "C" {
int SDL_Init(uint32_t flags);
void SDL_Quit(void);
const char* SDL_GetError(void);
void SDL_SetHint(const char* name, const char* value);
void SDL_Delay(uint32_t ms);
uint32_t SDL_GetTicks(void);
uint8_t* SDL_GetKeyboardState(int* numkeys);
int SDL_PollEvent(SDL_Event* event);

SDL_Window* SDL_CreateWindow(const char* title, int x, int y, int w, int h, uint32_t flags);
SDL_Renderer* SDL_CreateRenderer(SDL_Window* window, int index, uint32_t flags);
void SDL_SetWindowSize(SDL_Window* window, int w, int h);
int SDL_RenderSetLogicalSize(SDL_Renderer* renderer, int w, int h);
SDL_Texture* SDL_CreateTexture(SDL_Renderer* renderer, uint32_t format, int access, int w, int h);
int SDL_UpdateTexture(SDL_Texture* texture, const SDL_Rect* rect, const void* pixels, int pitch);
int SDL_RenderClear(SDL_Renderer* renderer);
int SDL_RenderCopy(SDL_Renderer* renderer, SDL_Texture* texture, const SDL_Rect* srcrect, const SDL_Rect* dstrect);
int SDL_RenderCopyEx(SDL_Renderer* renderer, SDL_Texture* texture, const SDL_Rect* srcrect, const SDL_Rect* dstrect,
                     double angle, const SDL_Rect* center, int flip);
void SDL_RenderPresent(SDL_Renderer* renderer);
int SDL_GetRendererOutputSize(SDL_Renderer* renderer, int* w, int* h);
int SDL_RenderReadPixels(SDL_Renderer* renderer, const SDL_Rect* rect, uint32_t format, void* pixels, int pitch);
SDL_Surface* SDL_CreateRGBSurfaceWithFormatFrom(void* pixels, int width, int height, int depth, int pitch,
                                                uint32_t format);
int SDL_SaveBMP(SDL_Surface* surface, const char* file);
void SDL_FreeSurface(SDL_Surface* surface);
}

namespace web_preview_sdl {
void push_key(int scancode, bool down);
void push_touch(int action, int x, int y);
uint32_t* frame_pixels();
int frame_width();
int frame_height();
int frame_rotation();
bool consume_dirty();
void reset();
}  // namespace web_preview_sdl
