#pragma once

#include <AppElf.h>

#include <string>

#include "activities/Activity.h"

class AppHostActivity final : public Activity {
 public:
  AppHostActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string path, std::string displayName);

  void onEnter() override;
  void onExit() override;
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
  bool failed_ = false;
  bool started_ = false;
  bool completed_ = false;

  void failLoad(appruntime::AppError error, const char* detail);
  const char* errorMessage() const;
};
