#pragma once

#include <AppElf.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <string>

#include "activities/Activity.h"

class AppHostActivity final : public Activity {
 public:
  AppHostActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string path, std::string displayName);

  void onEnter() override;
  void onExit() override;
  void onPause() override;
  void onResume() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  std::string path_;
  std::string displayName_;
  std::string errorDetail_;
  appruntime::AppMetadata metadata_{};
  appruntime::LoadedApp loaded_{};
  appruntime::AppMemory memory_{};
  appruntime::AppError errorKind_ = appruntime::AppError::Ok;
  TaskHandle_t workerTask_ = nullptr;
#ifdef SIMULATOR
  int (*simEntry_)() = nullptr;
#endif
  bool appActive_ = false;
  bool cleanedUp_ = false;
  bool failed_ = false;

  static void workerTrampoline(void* param);
  void cleanupWorker(bool stopIfRunning);
  void failLoad(appruntime::AppError error, const char* detail);
  const char* errorMessage() const;
};
