#pragma once

#include <vector>

#include "SdAppScanner.h"
#include "activities/UiListActivity.h"

// Home's app folder: /Apps/*.bin native SD apps.
class AppsActivity final : public UiListActivity {
 public:
  AppsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput);

  void onEnter() override;
  void onExit() override;
  void onPause() override;
  void onResume() override;

 private:
  std::vector<SdAppEntry> sdApps_;
  std::vector<freeink::ui::ListItem> rowItems_{};
  std::string storeBadge_;
  uint32_t updateCount_ = 0;
  bool forceRescanOnLoad_ = false;

  const char* headerTitle() const override { return "Apps"; }
  int listCount() const override { return static_cast<int>(rowItems_.size()); }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onBackButton() override;

  void loadApps();
  void clearApps();
  void rebuildRows();
};
