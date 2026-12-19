#include "AppHostActivity.h"

#include <GfxRenderer.h>
#include <HalMemory.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>

#include <algorithm>
#include <cstring>

#include "AppHostApi.h"
#include "AppHostExports.h"
#ifdef SIMULATOR
#include "SimulatorApps.h"
#endif
#include "MappedInputManager.h"
#include "activities/RenderLock.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace {

// Same order of magnitude as the render task; tally/minlibc frames are small
// and the worker blocks at every host call, so this keeps internal RAM headroom.
constexpr uint32_t kAppTaskStackBytes = 8192;
constexpr unsigned long kWorkerStopTimeoutMs = 1000;

#ifndef SIMULATOR
void invokeInitArrayEntry(void* ctx, const uint32_t address) {
  (void)ctx;
  using InitFn = void (*)();
  reinterpret_cast<InitFn>(static_cast<uintptr_t>(address))();
}
#endif

const char* reasonText(const appruntime::AppError error) {
  switch (error) {
    case appruntime::AppError::InvalidElf:
    case appruntime::AppError::Truncated:
    case appruntime::AppError::TooLarge:
    case appruntime::AppError::UnsupportedElf:
    case appruntime::AppError::InvalidSectionTable:
    case appruntime::AppError::MissingMetadata:
    case appruntime::AppError::InvalidMetadata:
      return tr(STR_APP_ERROR_INVALID);
    case appruntime::AppError::UnsupportedAbi:
      return tr(STR_APP_ERROR_ABI);
    case appruntime::AppError::MissingSymbol:
      return tr(STR_APP_ERROR_MISSING_SYMBOL);
    case appruntime::AppError::UnsupportedRelocation:
    case appruntime::AppError::InvalidRelocation:
      return tr(STR_APP_ERROR_RELOCATION);
    case appruntime::AppError::MissingEntry:
      return tr(STR_APP_ERROR_ENTRY);
    case appruntime::AppError::AllocationFailed:
      return tr(STR_APP_ERROR_MEMORY);
    case appruntime::AppError::UnsupportedPlatform:
      return tr(STR_APP_ERROR_PLATFORM);
    default:
      return tr(STR_APP_ERROR_UNKNOWN);
  }
}

}  // namespace

AppHostActivity::AppHostActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string path,
                                 std::string displayName)
    : Activity("AppHost", renderer, mappedInput), path_(std::move(path)), displayName_(std::move(displayName)) {}

void AppHostActivity::onEnter() {
  Activity::onEnter();
  LOG_INF("APP", "Loading %s", path_.c_str());

  // onEnter() runs without the render lock; answer the launch immediately while the
  // blocking file read and ELF load below run. The popup stays on the panel until the
  // app paints its first frame or failLoad() renders the error page.
  {
    RenderLock lock;
    GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));
  }

  HalFile file = Storage.open(path_.c_str(), O_RDONLY);
  if (!file || !file.isOpen() || file.isDirectory()) {
    failLoad(appruntime::AppError::Truncated, tr(STR_APP_ERROR_FILE));
    return;
  }
  const uint64_t size64 = file.fileSize64();
  if (size64 == 0 || size64 > appruntime::kMaxAppFileBytes) {
    LOG_ERR("APP", "App file %s is %llu bytes (max %u)", path_.c_str(), static_cast<unsigned long long>(size64),
            static_cast<unsigned>(appruntime::kMaxAppFileBytes));
    failLoad(size64 > appruntime::kMaxAppFileBytes ? appruntime::AppError::TooLarge : appruntime::AppError::Truncated,
             nullptr);
    return;
  }
  const size_t size = static_cast<size_t>(size64);
  LOG_INF("APP", "App file size: %u bytes", static_cast<unsigned>(size));

  // Supported devices always have PSRAM; app loading never falls back to the
  // internal DRAM shared with the firmware.
  const HalMemory::PsramBuffer psram = HalMemory::allocatePsram(size);
  if (!psram) {
    failLoad(appruntime::AppError::AllocationFailed, nullptr);
    return;
  }
  uint8_t* const bytes = psram.get();
  const int read = file.read(bytes, size);
  if (read != static_cast<int>(size)) {
    failLoad(appruntime::AppError::Truncated, tr(STR_APP_ERROR_FILE));
    return;
  }

  appruntime::AppErrorInfo error{};
#ifdef SIMULATOR
  appruntime::AppMetadata metadata{};
  if (!appruntime::parseMetadata(bytes, size, metadata, error)) {
    failLoad(error.error, error.detail[0] != '\0' ? error.detail : nullptr);
    return;
  }
  if (metadata.requiredAbi == 0 || metadata.requiredAbi > CP_HOST_ABI_VERSION) {
    failLoad(appruntime::AppError::UnsupportedAbi, "requires a newer firmware");
    return;
  }
  const appruntime::SimulatorApp* simulatorApp = appruntime::findSimulatorApp(metadata.id);
  if (simulatorApp == nullptr) {
    failLoad(appruntime::AppError::UnsupportedPlatform,
             "This app is not bundled with the simulator preview; run it on an X4 Pro device.");
    return;
  }
  metadata_ = metadata;
  loaded_.metadata = metadata;
  simEntry_ = simulatorApp->entry;
  LOG_INF("APP", "Loaded simulator app %s (%s)", metadata_.id, metadata_.name);
#else
  memory_ = appruntime::hostMemoryCallbacks();
  if (!appruntime::loadApp(bytes, size, appruntime::firmwareHostSymbols(), memory_, loaded_, error)) {
    failLoad(error.error, error.detail[0] != '\0' ? error.detail : nullptr);
    return;
  }
  metadata_ = loaded_.metadata;
  LOG_INF("APP", "Loaded %s (%s) entry=0x%08lx code=%lu data=%lu", metadata_.id, metadata_.name,
          static_cast<unsigned long>(loaded_.entryAddress), static_cast<unsigned long>(loaded_.codeSize),
          static_cast<unsigned long>(loaded_.dataSize));
#endif

  appruntime::hostApiBegin(renderer, mappedInput, metadata_.id);
  appruntime::markAppRunning(true);
  appActive_ = true;
  xTaskCreatePinnedToCore(&AppHostActivity::workerTrampoline, "CrossPointApp", kAppTaskStackBytes, this, 1,
                          &workerTask_, 0);
  if (workerTask_ == nullptr) {
    appruntime::markAppRunning(false);
    appruntime::hostApiEnd();
    appruntime::unloadApp(loaded_, memory_);
    appActive_ = false;
    failLoad(appruntime::AppError::AllocationFailed, nullptr);
    return;
  }
}

void AppHostActivity::onExit() {
  Activity::onExit();
  cleanupWorker(true);
}

void AppHostActivity::onPause() {
  if (appActive_) appruntime::hostApiRequestPause();
}

void AppHostActivity::onResume() {
  if (appActive_) appruntime::hostApiResume();
}

void AppHostActivity::workerTrampoline(void* param) {
  auto* self = static_cast<AppHostActivity*>(param);
  int result = -1;
#ifdef SIMULATOR
  if (self->simEntry_ != nullptr) result = self->simEntry_();
#else
  appruntime::runInitArray(self->loaded_, &invokeInitArrayEntry, nullptr);
  using EntryFn = int (*)(void);
  const auto entry = reinterpret_cast<EntryFn>(static_cast<uintptr_t>(self->loaded_.entryAddress));
  result = entry();
#endif
  LOG_INF("APP", "%s exited with %d", self->metadata_.id, result);
  appruntime::hostApiWorkerFinished(result);
}

void AppHostActivity::cleanupWorker(const bool stopIfRunning) {
  if (cleanedUp_) return;
  if (workerTask_ != nullptr) {
    if (stopIfRunning && !appruntime::hostApiWorkerFinishedFlag() && !appruntime::hostApiWorkerStoppedFlag()) {
      appruntime::hostApiRequestStop();
      const unsigned long start = millis();
      while (!appruntime::hostApiWorkerFinishedFlag() && !appruntime::hostApiWorkerStoppedFlag()) {
        if (millis() - start >= kWorkerStopTimeoutMs) {
          LOG_ERR("APP", "Timed out stopping %s", metadata_.id);
          break;
        }
        delay(5);
      }
    }
    vTaskDelete(workerTask_);
    workerTask_ = nullptr;
  }
  if (appActive_) {
    appruntime::markAppRunning(false);
    appruntime::hostApiEnd();
    appruntime::unloadApp(loaded_, memory_);
    appActive_ = false;
  }
  cleanedUp_ = true;
}

void AppHostActivity::failLoad(const appruntime::AppError error, const char* detail) {
  failed_ = true;
  errorKind_ = error;
  errorDetail_.clear();
  if (detail != nullptr && detail[0] != '\0') {
    errorDetail_ = detail;
  } else {
    errorDetail_ = appruntime::errorName(error);
  }
  LOG_ERR("APP", "Load failed (%s): %s", displayName_.c_str(), errorDetail_.c_str());
  requestUpdate();
}

const char* AppHostActivity::errorMessage() const { return reasonText(errorKind_); }

void AppHostActivity::loop() {
  if (failed_) {
    int x = 0;
    int y = 0;
    if (mappedInput.wasReleased(MappedInputManager::Button::Back) ||
        mappedInput.wasReleased(MappedInputManager::Button::Confirm) || mappedInput.wasScreenTapped(x, y)) {
      finish();
    }
    return;
  }
  if (cleanedUp_ || workerTask_ == nullptr) return;

  if (appruntime::hostApiWorkerFinishedFlag() || appruntime::hostApiWorkerStoppedFlag()) {
    cleanupWorker(false);
    finish();
    return;
  }
  appruntime::hostApiCaptureInput(mappedInput);
}

void AppHostActivity::render(RenderLock&&) {
  if (!failed_) return;

  renderer.clearScreen();
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int pageWidth = renderer.getScreenWidth();
  const int contentWidth = pageWidth - 2 * metrics.contentSidePadding;
  const int x = metrics.contentSidePadding;
  const int lineHeight = renderer.getLineHeight(UI_10_FONT_ID);

  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.headerHeight}, tr(STR_APP_ERROR_TITLE),
                 nullptr, false);

  int y = metrics.topPadding + metrics.headerHeight + metrics.verticalSpacing;
  const auto nameLines = renderer.wrappedText(UI_12_FONT_ID, displayName_.c_str(), contentWidth, 2);
  for (const auto& line : nameLines) {
    renderer.drawText(UI_12_FONT_ID, x, y, line.c_str());
    y += renderer.getLineHeight(UI_12_FONT_ID);
  }
  y += metrics.verticalSpacing;

  const auto messageLines = renderer.wrappedText(UI_10_FONT_ID, errorMessage(), contentWidth, 4);
  for (const auto& line : messageLines) {
    renderer.drawText(UI_10_FONT_ID, x, y, line.c_str());
    y += lineHeight;
  }
  y += metrics.verticalSpacing;

  if (!errorDetail_.empty()) {
    const auto detailLines = renderer.wrappedText(UI_10_FONT_ID, errorDetail_.c_str(), contentWidth, 4);
    for (const auto& line : detailLines) {
      renderer.drawText(UI_10_FONT_ID, x, y, line.c_str());
      y += lineHeight;
    }
  }

  const auto labels = mappedInput.mapLabels(tr(STR_BACK), "", "", "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}
