#include "AppHostApi.h"

#include <GfxRenderer.h>
#include <HalMemory.h>
#include <HalStorage.h>
#include <Logging.h>
#include <MappedInputManager.h>
#include <crosspoint_apps/cp_app.h>
#ifndef SIMULATOR
#include <esp_attr.h>
#include <esp_cache.h>
#include <esp_heap_caps.h>
#include <esp_memory_utils.h>
#include <esp_mmu_map.h>
#include <esp_timer.h>
#include <soc/soc.h>
#endif

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "AppHostSupport.h"
#include "activities/RenderLock.h"
#include "fontIds.h"
#ifndef SIMULATOR
#include "util/TaskWatchdog.h"
#endif

extern "C" {

uint32_t cp_host_abi_version = CP_HOST_ABI_VERSION;

}  // extern "C"

namespace appruntime {
namespace {

constexpr uint32_t kAppRunMarkerMagic = 0x43504150u;  // "CPAP"
constexpr size_t kMaxOpenFiles = 4;
constexpr size_t kMaxAppAllocations = 256;
constexpr size_t kNameMax = 72;

#ifdef SIMULATOR
uint32_t cpAppRunMarker = 0;
#else
RTC_NOINIT_ATTR uint32_t cpAppRunMarker;
#endif

struct OpenFile {
  bool used = false;
  bool writing = false;
  char path[kMaxAppStoragePathBytes] = {};
  char tmpPath[kMaxAppStorageTempPathBytes] = {};
  HalFile file;
};

struct AppAllocation {
  void* pointer = nullptr;
};

struct HostContext {
  GfxRenderer* renderer = nullptr;
  const MappedInputManager* input = nullptr;
  char appId[32] = {};
  char stateDir[96] = {};
  bool active = false;
  bool exitRequested = false;
  int32_t exitCode = 0;
  OpenFile files[kMaxOpenFiles];
  AppAllocation allocations[kMaxAppAllocations];
};

HostContext context;

bool validStateName(const char* name) {
  if (name == nullptr || name[0] == '\0') return false;
  if (std::strcmp(name, ".") == 0 || std::strcmp(name, "..") == 0) return false;
  size_t length = 0;
  for (const char* p = name; *p != '\0'; ++p) {
    if (++length >= kNameMax) return false;
    const char c = *p;
    const bool ok =
        (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
    if (!ok) return false;
  }
  return true;
}

bool storageEnsureDirectory(void* ctx, const char* path) {
  (void)ctx;
  return Storage.ensureDirectoryExists(path);
}

bool storageRemovePath(void* ctx, const char* path) {
  (void)ctx;
  return Storage.remove(path);
}

bool storageReplaceFile(void* ctx, const char* tmpPath, const char* path) {
  (void)ctx;
  return Storage.replaceFile(tmpPath, path);
}

StoragePathOps storagePathOps() { return {nullptr, &storageEnsureDirectory, &storageRemovePath, &storageReplaceFile}; }

OpenFile* findFile(cp_file_t handle) {
  if (handle == 0 || handle > kMaxOpenFiles) return nullptr;
  OpenFile& entry = context.files[handle - 1];
  return entry.used ? &entry : nullptr;
}

int fontIdFor(const uint32_t font) {
  switch (font) {
    case CP_FONT_SMALL:
      return SMALL_FONT_ID;
    case CP_FONT_LARGE:
      return NOTOSANS_18_FONT_ID;
    case CP_FONT_BODY:
    default:
      return UI_12_FONT_ID;
  }
}

uint32_t mapButtons(const MappedInputManager& input, bool pressed) {
  uint32_t bits = 0;
  auto add = [&](const MappedInputManager::Button button, const uint32_t bit) {
    const bool matches = pressed ? input.wasPressed(button) : input.wasReleased(button);
    if (matches) bits |= bit;
  };
  add(MappedInputManager::Button::Back, CP_BUTTON_BACK);
  add(MappedInputManager::Button::Confirm, CP_BUTTON_CONFIRM);
  add(MappedInputManager::Button::Left, CP_BUTTON_LEFT);
  add(MappedInputManager::Button::Right, CP_BUTTON_RIGHT);
  add(MappedInputManager::Button::Up, CP_BUTTON_UP);
  add(MappedInputManager::Button::Down, CP_BUTTON_DOWN);
  add(MappedInputManager::Button::Power, CP_BUTTON_POWER);
  add(MappedInputManager::Button::PageBack, CP_BUTTON_PAGE_BACK);
  add(MappedInputManager::Button::PageForward, CP_BUTTON_PAGE_FORWARD);
  return bits;
}

uint32_t mapHeld(const MappedInputManager& input) {
  uint32_t bits = 0;
  auto add = [&](const MappedInputManager::Button button, const uint32_t bit) {
    if (input.isPressed(button)) bits |= bit;
  };
  add(MappedInputManager::Button::Back, CP_BUTTON_BACK);
  add(MappedInputManager::Button::Confirm, CP_BUTTON_CONFIRM);
  add(MappedInputManager::Button::Left, CP_BUTTON_LEFT);
  add(MappedInputManager::Button::Right, CP_BUTTON_RIGHT);
  add(MappedInputManager::Button::Up, CP_BUTTON_UP);
  add(MappedInputManager::Button::Down, CP_BUTTON_DOWN);
  add(MappedInputManager::Button::Power, CP_BUTTON_POWER);
  add(MappedInputManager::Button::PageBack, CP_BUTTON_PAGE_BACK);
  add(MappedInputManager::Button::PageForward, CP_BUTTON_PAGE_FORWARD);
  return bits;
}

void freeRaw(void* pointer) {
#ifdef SIMULATOR
  std::free(pointer);
#else
  heap_caps_free(pointer);
#endif
}

#ifndef SIMULATOR
#if defined(CONFIG_IDF_TARGET_ESP32S3)
// ESP32-S3 cannot execute instructions out of PSRAM through the data mapping,
// but its cache MMU can map the same physical PSRAM pages on the instruction
// bus. Large apps (Calculator) exceed the free internal DIRAM block, so fall
// back to an instruction-bus alias of page-aligned PSRAM.
constexpr uint32_t kPsramExecPageBytes = 0x10000;

struct PsramExecMapping {
  uint8_t* writePtr = nullptr;
  void* execPtr = nullptr;
  uint32_t mappedSize = 0;
  bool active = false;
};

PsramExecMapping psramExec;
#endif
#endif

bool commitExecMemory(void* ctx, uint8_t* writePtr, const uint32_t execAddr, const uint32_t size) {
  (void)ctx;
  (void)size;
#ifdef SIMULATOR
  (void)writePtr;
  (void)execAddr;
  return true;
#elif defined(CONFIG_IDF_TARGET_ESP32S3)
  if (!psramExec.active || writePtr != psramExec.writePtr) return true;
  const size_t mappedSize = psramExec.mappedSize;
  if (esp_cache_msync(writePtr, mappedSize, ESP_CACHE_MSYNC_FLAG_DIR_C2M) != ESP_OK) {
    return false;
  }
  void* const execPtr = reinterpret_cast<void*>(static_cast<uintptr_t>(execAddr));
  if (esp_cache_msync(execPtr, mappedSize, ESP_CACHE_MSYNC_FLAG_DIR_M2C | ESP_CACHE_MSYNC_FLAG_TYPE_INST) != ESP_OK) {
    return false;
  }
  if (esp_cache_msync(execPtr, mappedSize, ESP_CACHE_MSYNC_FLAG_DIR_M2C | ESP_CACHE_MSYNC_FLAG_TYPE_DATA) != ESP_OK) {
    return false;
  }
  return true;
#else
  (void)writePtr;
  (void)execAddr;
  return true;
#endif
}

void resetHostWatchdog() {
#ifndef SIMULATOR
  resetTaskWatchdogIfSubscribed();
#endif
}

#ifdef SIMULATOR
void* alignedHostAlloc(const uint32_t size, const uint32_t alignment) {
  if (size == 0) return nullptr;
  const uint32_t allocAlign = alignment < sizeof(void*) ? sizeof(void*) : alignment;
  if (allocAlign & (allocAlign - 1)) return nullptr;
  const size_t rounded = (static_cast<size_t>(size) + allocAlign - 1) / allocAlign * allocAlign;
  return std::aligned_alloc(allocAlign, rounded == 0 ? allocAlign : rounded);
}
#endif

#if !defined(SIMULATOR) && defined(CONFIG_IDF_TARGET_ESP32S3)
bool allocPsramExec(const uint32_t size, const uint32_t alignment, uint8_t** writePtr, uint32_t* execAddr) {
  if (alignment > kPsramExecPageBytes) return false;
  if (size > 0xffffffffu - (kPsramExecPageBytes - 1)) return false;
  const uint32_t mappedSize = (size + kPsramExecPageBytes - 1) & ~(kPsramExecPageBytes - 1);
  void* const data = heap_caps_aligned_alloc(kPsramExecPageBytes, mappedSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (data == nullptr) return false;

  esp_paddr_t paddr = 0;
  mmu_target_t target = MMU_TARGET_FLASH0;
  if (esp_mmu_vaddr_to_paddr(data, &paddr, &target) != ESP_OK || target != MMU_TARGET_PSRAM0 ||
      (paddr % kPsramExecPageBytes) != 0) {
    heap_caps_free(data);
    return false;
  }
  for (uint32_t offset = kPsramExecPageBytes; offset < mappedSize; offset += kPsramExecPageBytes) {
    esp_paddr_t pagePaddr = 0;
    mmu_target_t pageTarget = MMU_TARGET_FLASH0;
    if (esp_mmu_vaddr_to_paddr(static_cast<uint8_t*>(data) + offset, &pagePaddr, &pageTarget) != ESP_OK ||
        pageTarget != MMU_TARGET_PSRAM0 || pagePaddr != paddr + offset) {
      heap_caps_free(data);
      return false;
    }
  }

  void* exec = nullptr;
  const auto caps = static_cast<mmu_mem_caps_t>(MMU_MEM_CAP_EXEC | MMU_MEM_CAP_READ);
  if (esp_mmu_map(paddr, mappedSize, MMU_TARGET_PSRAM0, caps, ESP_MMU_MMAP_FLAG_PADDR_SHARED, &exec) != ESP_OK ||
      exec == nullptr) {
    heap_caps_free(data);
    return false;
  }
  if (psramExec.active) {
    // Should not happen: the previous app is unloaded before a new load.
    esp_mmu_unmap(psramExec.execPtr);
    heap_caps_free(psramExec.writePtr);
  }
  psramExec = {static_cast<uint8_t*>(data), exec, mappedSize, true};
  *writePtr = static_cast<uint8_t*>(data);
  *execAddr = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(exec));
  LOG_INF("APP", "Exec code mapped in PSRAM: data=%p exec=0x%08lx mapped=%u bytes", data, *execAddr, mappedSize);
  return true;
}
#endif

bool allocExec(void* ctx, const uint32_t size, const uint32_t alignment, uint8_t** writePtr, uint32_t* execAddr) {
  (void)ctx;
  if (writePtr == nullptr || execAddr == nullptr || size == 0) return false;
  uint32_t allocAlign = alignment < 4 ? 4 : alignment;
  if (allocAlign & (allocAlign - 1)) return false;
#ifdef SIMULATOR
  void* pointer = alignedHostAlloc(size, allocAlign);
  if (pointer == nullptr) return false;
  *writePtr = static_cast<uint8_t*>(pointer);
  *execAddr = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(pointer));
  return true;
#else
  uint32_t caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
#ifdef CONFIG_IDF_TARGET_ESP32S3
  caps |= MALLOC_CAP_EXEC;
#endif
  void* pointer = heap_caps_aligned_alloc(allocAlign, size, caps);
#ifdef CONFIG_IDF_TARGET_ESP32S3
  if (pointer == nullptr) {
    pointer = heap_caps_aligned_alloc(allocAlign, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  }
  if (pointer != nullptr && !esp_ptr_in_diram_dram(pointer)) {
    heap_caps_free(pointer);
    pointer = nullptr;
  }
  if (pointer != nullptr) {
    *writePtr = static_cast<uint8_t*>(pointer);
    *execAddr = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(esp_ptr_diram_dram_to_iram(pointer)));
    return true;
  }
  return allocPsramExec(size, allocAlign, writePtr, execAddr);
#else
  if (pointer == nullptr) return false;
  *writePtr = static_cast<uint8_t*>(pointer);
  *execAddr = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(pointer));
#endif
  return true;
#endif
}

void freeExec(void* ctx, uint8_t* writePtr) {
  (void)ctx;
#ifndef SIMULATOR
#if defined(CONFIG_IDF_TARGET_ESP32S3)
  if (psramExec.active && writePtr == psramExec.writePtr) {
    esp_mmu_unmap(psramExec.execPtr);
    heap_caps_free(psramExec.writePtr);
    psramExec = {};
    return;
  }
#endif
#endif
  freeRaw(writePtr);
}

bool allocData(void* ctx, const uint32_t size, const uint32_t alignment, uint8_t** addrPtr) {
  (void)ctx;
  if (addrPtr == nullptr || size == 0) return false;
  uint32_t allocAlign = alignment < 4 ? 4 : alignment;
  if (allocAlign & (allocAlign - 1)) return false;
#ifdef SIMULATOR
  void* pointer = alignedHostAlloc(size, allocAlign);
  if (pointer == nullptr) return false;
  *addrPtr = static_cast<uint8_t*>(pointer);
  return true;
#else
  void* pointer = nullptr;
  if (HalMemory::getPsramHeap().totalBytes > 0) {
    pointer = heap_caps_aligned_alloc(allocAlign, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  }
  if (pointer == nullptr) {
    pointer = heap_caps_aligned_alloc(allocAlign, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  }
  if (pointer == nullptr) return false;
  *addrPtr = static_cast<uint8_t*>(pointer);
  return true;
#endif
}

void freeData(void* ctx, uint8_t* dataPtr) {
  (void)ctx;
  freeRaw(dataPtr);
}

bool trackAllocation(void* pointer) {
  if (pointer == nullptr) return true;
  for (auto& entry : context.allocations) {
    if (entry.pointer == nullptr) {
      entry.pointer = pointer;
      return true;
    }
  }
  return false;
}

constexpr uint32_t kStopGraceMs = 250;
constexpr uint32_t kTouchFlagsMask = 0x7u;
constexpr uint32_t kTouchCoordsValid = 1u << 25;
constexpr uint32_t kTouchCoordMask = 0x7FFu;

std::atomic<bool> gPauseRequested{false};
std::atomic<bool> gStopRequested{false};
std::atomic<uint32_t> gStopRequestedAt{0};
std::atomic<bool> gWorkerFinished{false};
std::atomic<bool> gWorkerStopped{false};
std::atomic<uint32_t> gPressedLatch{0};
std::atomic<uint32_t> gReleasedLatch{0};
std::atomic<uint32_t> gHeldLatch{0};
std::atomic<uint32_t> gTouchLatch{0};
std::atomic<bool> gTouchHeldLatch{false};
std::atomic<uint32_t> gSwipeLatch{0};

[[noreturn]] void parkWorkerForever() {
  for (;;) {
    delay(1000);
  }
}

// Returns false once the activity is shutting the app down. During the grace
// window the app loop can observe cp_exit_requested() and save/exit cleanly;
// after that the worker is parked so the host can delete its task safely.
bool hostGate() {
  for (;;) {
    if (gStopRequested.load(std::memory_order_acquire)) {
      const uint32_t elapsed = static_cast<uint32_t>(millis()) - gStopRequestedAt.load(std::memory_order_acquire);
      if (elapsed >= kStopGraceMs) {
        gWorkerStopped.store(true, std::memory_order_release);
        parkWorkerForever();
      }
      return false;
    }
    if (!gPauseRequested.load(std::memory_order_acquire)) return true;
    delay(5);
  }
}

template <typename Fn>
bool withRenderLock(Fn&& fn) {
  for (;;) {
    if (!hostGate()) return false;
    // Poll the lock so a paused/stopped app can park without waiting behind a
    // main-loop transition that is itself waiting for the app worker.
    RenderLock lock(RenderLock::Mode::Try);
    if (!lock.ownsLock()) {
      delay(5);
      continue;
    }
    if (gStopRequested.load(std::memory_order_acquire) || gPauseRequested.load(std::memory_order_acquire)) {
      continue;
    }
    fn();
    return true;
  }
}

uint32_t packTouch(const uint32_t flags, const int x, const int y) {
  const uint32_t cx = static_cast<uint32_t>(x) & kTouchCoordMask;
  const uint32_t cy = static_cast<uint32_t>(y) & kTouchCoordMask;
  return (flags & kTouchFlagsMask) | (cx << 3) | (cy << 14) | kTouchCoordsValid;
}

uint32_t packSwipe(const uint32_t direction, const int startX, const int startY) {
  const uint32_t cx = static_cast<uint32_t>(startX) & kTouchCoordMask;
  const uint32_t cy = static_cast<uint32_t>(startY) & kTouchCoordMask;
  return (direction & 0x7u) | (cx << 3) | (cy << 14) | kTouchCoordsValid;
}

void mergeTouchLatch(const uint32_t flags, const bool coordsValid, const int x, const int y) {
  uint32_t current = gTouchLatch.load(std::memory_order_relaxed);
  for (;;) {
    const uint32_t nextFlags = (current & kTouchFlagsMask) | flags;
    uint32_t nextCoords = current & ~kTouchFlagsMask;
    if (coordsValid) nextCoords = packTouch(0, x, y) & ~kTouchFlagsMask;
    const uint32_t next = nextFlags | nextCoords;
    if (gTouchLatch.compare_exchange_weak(current, next, std::memory_order_acq_rel, std::memory_order_relaxed)) {
      return;
    }
  }
}

OpenFile* findFreeSlot(size_t& slotIndex) {
  for (size_t i = 0; i < kMaxOpenFiles; ++i) {
    if (!context.files[i].used) {
      slotIndex = i;
      return &context.files[i];
    }
  }
  return nullptr;
}

cp_file_t openSlotFile(OpenFile* slot, const size_t slotIndex, const uint32_t mode) {
  slot->writing = mode == CP_STORAGE_WRITE;
  if (slot->writing) {
    slot->file = Storage.open(slot->tmpPath, O_WRONLY | O_CREAT | O_TRUNC);
  } else {
    slot->file = Storage.open(slot->path, O_RDONLY);
  }
  if (!slot->file.isOpen()) {
    *slot = {};
    return CP_FILE_INVALID;
  }
  slot->used = true;
  return static_cast<cp_file_t>(slotIndex + 1);
}

}  // namespace

void hostApiBegin(GfxRenderer& renderer, const MappedInputManager& input, const char* appId) {
  hostApiEnd();
  context = {};
  context.renderer = &renderer;
  context.input = &input;
  context.active = true;
  if (appId != nullptr) {
    std::snprintf(context.appId, sizeof(context.appId), "%s", appId);
    std::snprintf(context.stateDir, sizeof(context.stateDir), "/.crosspoint/apps/%s", appId);
  }
  gPauseRequested.store(false, std::memory_order_release);
  gStopRequested.store(false, std::memory_order_release);
  gStopRequestedAt.store(0, std::memory_order_release);
  gWorkerFinished.store(false, std::memory_order_release);
  gWorkerStopped.store(false, std::memory_order_release);
  gPressedLatch.store(0, std::memory_order_release);
  gReleasedLatch.store(0, std::memory_order_release);
  gHeldLatch.store(0, std::memory_order_release);
  gTouchLatch.store(0, std::memory_order_release);
  gTouchHeldLatch.store(false, std::memory_order_release);
  gSwipeLatch.store(0, std::memory_order_release);
}

void hostApiEnd() {
  for (auto& entry : context.files) {
    if (!entry.used) continue;
    if (entry.writing) {
      entry.file.close();
      Storage.remove(entry.tmpPath);
    } else {
      entry.file.close();
    }
    entry = {};
  }
  for (auto& entry : context.allocations) {
    if (entry.pointer != nullptr) {
      freeRaw(entry.pointer);
      entry.pointer = nullptr;
    }
  }
  context.active = false;
  context.renderer = nullptr;
  context.input = nullptr;
  context.exitRequested = false;
  context.exitCode = 0;
}

void hostApiRequestPause() { gPauseRequested.store(true, std::memory_order_release); }

void hostApiResume() { gPauseRequested.store(false, std::memory_order_release); }

void hostApiRequestStop() {
  gPauseRequested.store(false, std::memory_order_release);
  if (!gStopRequested.exchange(true, std::memory_order_acq_rel)) {
    gStopRequestedAt.store(static_cast<uint32_t>(millis()), std::memory_order_release);
  }
}

bool hostApiWorkerFinishedFlag() { return gWorkerFinished.load(std::memory_order_acquire); }

bool hostApiWorkerStoppedFlag() { return gWorkerStopped.load(std::memory_order_acquire); }

[[noreturn]] void hostApiWorkerFinished(const int32_t code) {
  context.exitCode = code;
  gWorkerFinished.store(true, std::memory_order_release);
  parkWorkerForever();
}

void hostApiCaptureInput(const MappedInputManager& input) {
  if (!context.active || gStopRequested.load(std::memory_order_acquire) ||
      gPauseRequested.load(std::memory_order_acquire)) {
    return;
  }
  const uint32_t pressed = mapButtons(input, true);
  const uint32_t released = mapButtons(input, false);
  if (pressed != 0) gPressedLatch.fetch_or(pressed, std::memory_order_acq_rel);
  if (released != 0) gReleasedLatch.fetch_or(released, std::memory_order_acq_rel);
  gHeldLatch.store(mapHeld(input), std::memory_order_release);

  uint32_t flags = 0;
  int x = 0;
  int y = 0;
  bool coordsValid = false;
  bool held = false;
  if (input.wasScreenTapped(x, y)) {
    flags |= CP_TOUCH_TAPPED;
    coordsValid = true;
  }
  if (input.wasScreenTouchPressed(x, y)) {
    flags |= CP_TOUCH_DOWN;
    coordsValid = true;
  }
  if (input.isScreenTouchHeld(x, y)) {
    held = true;
    coordsValid = true;
  }
  if (input.wasScreenTouchReleased()) {
    flags |= CP_TOUCH_RELEASED;
  }
  if (flags != 0 || coordsValid) mergeTouchLatch(flags, coordsValid, x, y);
  if (held) gTouchHeldLatch.store(true, std::memory_order_release);

  int swipeX = 0;
  int swipeY = 0;
  const auto swipe = input.wasSwipe(&swipeX, &swipeY);
  uint32_t swipeDir = CP_SWIPE_NONE;
  switch (swipe) {
    case MappedInputManager::SwipeDir::Left:
      swipeDir = CP_SWIPE_LEFT;
      break;
    case MappedInputManager::SwipeDir::Right:
      swipeDir = CP_SWIPE_RIGHT;
      break;
    case MappedInputManager::SwipeDir::Up:
      swipeDir = CP_SWIPE_UP;
      break;
    case MappedInputManager::SwipeDir::Down:
      swipeDir = CP_SWIPE_DOWN;
      break;
    case MappedInputManager::SwipeDir::None:
    default:
      break;
  }
  if (swipeDir != CP_SWIPE_NONE) {
    gSwipeLatch.store(packSwipe(swipeDir, swipeX, swipeY), std::memory_order_release);
  }
}

void hostApiRequestExit(const int32_t code) {
  context.exitRequested = true;
  context.exitCode = code;
}

bool hostApiExitRequested() { return context.exitRequested || gStopRequested.load(std::memory_order_acquire); }
int32_t hostApiExitCode() { return context.exitCode; }

AppMemory hostMemoryCallbacks() {
  AppMemory memory{};
  memory.ctx = nullptr;
  memory.allocExec = &allocExec;
  memory.allocData = &allocData;
  memory.freeExec = &freeExec;
  memory.freeData = &freeData;
  memory.commitExec = &commitExecMemory;
  return memory;
}

bool consumeInterruptedAppRun() {
  if (cpAppRunMarker != kAppRunMarkerMagic) return false;
  cpAppRunMarker = 0;
  return true;
}

void markAppRunning(const bool running) { cpAppRunMarker = running ? kAppRunMarkerMagic : 0; }

}  // namespace appruntime

using namespace appruntime;

extern "C" {

int cp_screen_width(void) {
  if (context.renderer == nullptr || !hostGate()) return 0;
  int width = 0;
  withRenderLock([&] { width = context.renderer->getScreenWidth(); });
  return width;
}

int cp_screen_height(void) {
  if (context.renderer == nullptr || !hostGate()) return 0;
  int height = 0;
  withRenderLock([&] { height = context.renderer->getScreenHeight(); });
  return height;
}

void cp_clear_screen(const uint8_t color) {
  if (context.renderer == nullptr) return;
  withRenderLock([&] { context.renderer->clearScreen(color); });
}

void cp_draw_pixel(const int x, const int y, const uint8_t black) {
  if (context.renderer == nullptr) return;
  withRenderLock([&] { context.renderer->drawPixel(x, y, black != 0); });
}

void cp_draw_rect(const int x, const int y, const int width, const int height, const uint8_t black) {
  if (context.renderer == nullptr) return;
  withRenderLock([&] { context.renderer->drawRect(x, y, width, height, black != 0); });
}

void cp_fill_rect(const int x, const int y, const int width, const int height, const uint8_t black) {
  if (context.renderer == nullptr) return;
  withRenderLock([&] { context.renderer->fillRect(x, y, width, height, black != 0); });
}

int cp_font_height(const uint32_t font) {
  if (context.renderer == nullptr || !hostGate()) return 0;
  int height = 0;
  withRenderLock([&] { height = context.renderer->getLineHeight(fontIdFor(font)); });
  return height;
}

int cp_measure_text(const uint32_t font, const char* text) {
  if (context.renderer == nullptr || text == nullptr || !hostGate()) return 0;
  int width = 0;
  withRenderLock([&] { width = context.renderer->getTextWidth(fontIdFor(font), text); });
  return width;
}

void cp_draw_text(const uint32_t font, const int x, const int y, const char* text, const uint8_t black) {
  if (context.renderer == nullptr || text == nullptr) return;
  withRenderLock([&] { context.renderer->drawText(fontIdFor(font), x, y, text, black != 0); });
}

void cp_draw_text_centered(const uint32_t font, const int y, const char* text, const uint8_t black) {
  if (context.renderer == nullptr || text == nullptr) return;
  withRenderLock([&] { context.renderer->drawCenteredText(fontIdFor(font), y, text, black != 0); });
}

void cp_display(const uint32_t refresh_mode) {
  if (context.renderer == nullptr) return;
  HalDisplay::RefreshMode mode = HalDisplay::FAST_REFRESH;
  if (refresh_mode == CP_REFRESH_FULL) {
    mode = HalDisplay::FULL_REFRESH;
  } else if (refresh_mode == CP_REFRESH_HALF) {
    mode = HalDisplay::HALF_REFRESH;
  }
  withRenderLock([&] { context.renderer->displayBuffer(mode); });
  resetHostWatchdog();
}

uint8_t* cp_framebuffer(void) {
  if (context.renderer == nullptr || !hostGate()) return nullptr;
  uint8_t* framebuffer = nullptr;
  withRenderLock([&] { framebuffer = context.renderer->getFrameBuffer(); });
  return framebuffer;
}

int cp_framebuffer_width(void) {
  if (context.renderer == nullptr || !hostGate()) return 0;
  int width = 0;
  withRenderLock([&] { width = context.renderer->getDisplayWidth(); });
  return width;
}

int cp_framebuffer_height(void) {
  if (context.renderer == nullptr || !hostGate()) return 0;
  int height = 0;
  withRenderLock([&] { height = context.renderer->getDisplayHeight(); });
  return height;
}

int cp_framebuffer_stride(void) {
  if (context.renderer == nullptr || !hostGate()) return 0;
  int stride = 0;
  withRenderLock([&] { stride = context.renderer->getDisplayWidthBytes(); });
  return stride;
}

void cp_input_poll(cp_input_snapshot_t* snapshot) {
  if (snapshot == nullptr) return;
  cp_input_snapshot_t result{};
  result.struct_size = sizeof(result);
  if (hostGate()) {
    result.pressed = gPressedLatch.exchange(0, std::memory_order_acq_rel);
    result.released = gReleasedLatch.exchange(0, std::memory_order_acq_rel);
    result.held = gHeldLatch.load(std::memory_order_acquire);
    const uint32_t touch = gTouchLatch.exchange(0, std::memory_order_acq_rel);
    result.touch_flags = touch & kTouchFlagsMask;
    if ((touch & kTouchCoordsValid) != 0) {
      result.touch_x = static_cast<int32_t>((touch >> 3) & kTouchCoordMask);
      result.touch_y = static_cast<int32_t>((touch >> 14) & kTouchCoordMask);
    }
    result.touch_held = gTouchHeldLatch.exchange(false, std::memory_order_acq_rel) ? 1u : 0u;
    const uint32_t swipe = gSwipeLatch.exchange(0, std::memory_order_acq_rel);
    if ((swipe & kTouchCoordsValid) != 0) {
      result.swipe_dir = swipe & 0x7u;
      result.swipe_start_x = static_cast<int32_t>((swipe >> 3) & kTouchCoordMask);
      result.swipe_start_y = static_cast<int32_t>((swipe >> 14) & kTouchCoordMask);
    }
  }
  copyInputSnapshot(result, snapshot);
  resetHostWatchdog();
}

void cp_input_swallow_touch(void) {
  if (!context.active || !hostGate()) return;
  if (context.input != nullptr) context.input->swallowCurrentTouch();
  gTouchLatch.store(0, std::memory_order_release);
  gTouchHeldLatch.store(false, std::memory_order_release);
}

void cp_delay_ms(const uint32_t milliseconds) {
  uint32_t remaining = milliseconds;
  while (remaining > 0) {
    if (!hostGate()) return;
    const uint32_t chunk = remaining > 10 ? 10 : remaining;
    delay(chunk);
    resetHostWatchdog();
    remaining -= chunk;
  }
}

uint32_t cp_millis(void) { return hostGate() ? millis() : 0; }
uint64_t cp_uptime_us(void) {
  if (!hostGate()) return 0;
#ifdef SIMULATOR
  return static_cast<uint64_t>(millis()) * 1000ULL;
#else
  return esp_timer_get_time();
#endif
}

void cp_request_exit(const int32_t code) { appruntime::hostApiRequestExit(code); }
int cp_exit_requested(void) { return appruntime::hostApiExitRequested() ? 1 : 0; }

cp_file_t cp_storage_open(const char* name, const uint32_t mode) {
  if (!hostGate() || !context.active || !appruntime::validStateName(name)) return CP_FILE_INVALID;
  if (mode != CP_STORAGE_READ && mode != CP_STORAGE_WRITE) return CP_FILE_INVALID;
  size_t slotIndex = 0;
  OpenFile* slot = appruntime::findFreeSlot(slotIndex);
  if (slot == nullptr) return CP_FILE_INVALID;

  *slot = {};
  const int pathLength = std::snprintf(slot->path, sizeof(slot->path), "%s/%s", context.stateDir, name);
  if (pathLength <= 0 || static_cast<size_t>(pathLength) >= sizeof(slot->path)) {
    *slot = {};
    return CP_FILE_INVALID;
  }
  const int tmpLength = std::snprintf(slot->tmpPath, sizeof(slot->tmpPath), "%s.tmp", slot->path);
  if (tmpLength <= 0 || static_cast<size_t>(tmpLength) >= sizeof(slot->tmpPath)) {
    *slot = {};
    return CP_FILE_INVALID;
  }
  if (mode == CP_STORAGE_WRITE) {
    Storage.ensureDirectoryExists("/.crosspoint");
    Storage.ensureDirectoryExists("/.crosspoint/apps");
    Storage.ensureDirectoryExists(context.stateDir);
  }
  return appruntime::openSlotFile(slot, slotIndex, mode);
}

int32_t cp_storage_read(const cp_file_t handle, void* buffer, const uint32_t length) {
  if (!hostGate()) return -1;
  OpenFile* entry = appruntime::findFile(handle);
  if (entry == nullptr || entry->writing || buffer == nullptr || length > 0x7fffffffu) return -1;
  const int read = entry->file.read(buffer, length);
  return read < 0 ? -1 : static_cast<int32_t>(read);
}

int32_t cp_storage_write(const cp_file_t handle, const void* buffer, const uint32_t length) {
  if (!hostGate()) return -1;
  OpenFile* entry = appruntime::findFile(handle);
  if (entry == nullptr || !entry->writing || buffer == nullptr || length > 0x7fffffffu) return -1;
  const size_t written = entry->file.write(buffer, length);
  return written > 0x7fffffffu ? -1 : static_cast<int32_t>(written);
}

int32_t cp_storage_seek(const cp_file_t handle, const uint32_t offset) {
  if (!hostGate()) return -1;
  OpenFile* entry = appruntime::findFile(handle);
  if (entry == nullptr) return -1;
  return entry->file.seek(offset) ? static_cast<int32_t>(offset) : -1;
}

int32_t cp_storage_size(const cp_file_t handle) {
  if (!hostGate()) return -1;
  OpenFile* entry = appruntime::findFile(handle);
  if (entry == nullptr) return -1;
  const uint64_t size = entry->file.fileSize64();
  return size > 0x7fffffffu ? -1 : static_cast<int32_t>(size);
}

void cp_storage_close(const cp_file_t handle) {
  if (!hostGate()) return;
  OpenFile* entry = appruntime::findFile(handle);
  if (entry == nullptr) return;
  if (entry->writing) {
    entry->file.flush();
    entry->file.close();
    appruntime::commitStorageWrite(appruntime::storagePathOps(), entry->tmpPath, entry->path);
  } else {
    entry->file.close();
  }
  *entry = {};
}

int cp_storage_delete(const char* name) {
  if (!hostGate() || !context.active || !appruntime::validStateName(name)) return 0;
  char path[kMaxAppStorageTempPathBytes];
  const int tmpLength = std::snprintf(path, sizeof(path), "%s/%s.tmp", context.stateDir, name);
  if (tmpLength <= 0 || static_cast<size_t>(tmpLength) >= sizeof(path)) return 0;
  Storage.remove(path);
  const int finalLength = std::snprintf(path, sizeof(path), "%s/%s", context.stateDir, name);
  if (finalLength <= 0 || static_cast<size_t>(finalLength) >= sizeof(path)) return 0;
  return Storage.remove(path) ? 1 : 0;
}

cp_file_t cp_storage_open_path(const char* path, const uint32_t mode) {
  if (!hostGate() || !context.active || !appruntime::validAbsoluteStoragePath(path)) return CP_FILE_INVALID;
  if (mode != CP_STORAGE_READ && mode != CP_STORAGE_WRITE) return CP_FILE_INVALID;
  size_t slotIndex = 0;
  OpenFile* slot = appruntime::findFreeSlot(slotIndex);
  if (slot == nullptr) return CP_FILE_INVALID;

  *slot = {};
  const int pathLength = std::snprintf(slot->path, sizeof(slot->path), "%s", path);
  if (pathLength <= 0 || static_cast<size_t>(pathLength) >= sizeof(slot->path)) {
    *slot = {};
    return CP_FILE_INVALID;
  }
  if (mode == CP_STORAGE_WRITE) {
    if (!appruntime::prepareStorageWritePath(appruntime::storagePathOps(), slot->path, slot->tmpPath,
                                             sizeof(slot->tmpPath))) {
      *slot = {};
      return CP_FILE_INVALID;
    }
  }
  return appruntime::openSlotFile(slot, slotIndex, mode);
}

int cp_storage_delete_path(const char* path) {
  if (!hostGate() || !context.active) return 0;
  return appruntime::deleteStoragePath(appruntime::storagePathOps(), path) ? 1 : 0;
}

int cp_storage_mkdir(const char* path) {
  if (!hostGate() || !context.active) return 0;
  return appruntime::mkdirStoragePath(appruntime::storagePathOps(), path) ? 1 : 0;
}

void* cp_malloc_psram(const uint32_t bytes) {
  if (bytes == 0 || !hostGate()) return nullptr;
#ifdef SIMULATOR
  void* pointer = std::malloc(bytes);
#else
  void* pointer = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#endif
  if (!appruntime::trackAllocation(pointer)) {
    appruntime::freeRaw(pointer);
    return nullptr;
  }
  return pointer;
}

void* cp_malloc_internal(const uint32_t bytes) {
  if (bytes == 0 || !hostGate()) return nullptr;
#ifdef SIMULATOR
  void* pointer = std::malloc(bytes);
#else
  void* pointer = heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
#endif
  if (!appruntime::trackAllocation(pointer)) {
    appruntime::freeRaw(pointer);
    return nullptr;
  }
  return pointer;
}

void cp_free(void* pointer) {
  if (pointer == nullptr || !hostGate()) return;
  for (auto& entry : context.allocations) {
    if (entry.pointer != pointer) continue;
    appruntime::freeRaw(pointer);
    entry.pointer = nullptr;
    return;
  }
}

void cp_log(const uint32_t level, const char* tag, const char* message) {
  if (!hostGate()) return;
  const char* safeTag = tag != nullptr ? tag : "APP";
  const char* safeMessage = message != nullptr ? message : "";
  if (level == CP_LOG_ERROR) {
    LOG_ERR("APP", "%s: %s", safeTag, safeMessage);
  } else if (level == CP_LOG_INFO) {
    LOG_INF("APP", "%s: %s", safeTag, safeMessage);
  } else {
    LOG_DBG("APP", "%s: %s", safeTag, safeMessage);
  }
}

}  // extern "C"
