#pragma once

#include <vector>

#include "SdAppScanner.h"
#include "activities/UiListActivity.h"

// Home's app folder: built-in apps followed by /Apps/*.bin native SD apps.
class AppsActivity final : public UiListActivity {
 public:
  AppsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput);

  void onEnter() override;

 private:
  static constexpr int kBuiltInCount = 2;

  std::vector<SdAppEntry> sdApps_;
  std::vector<freeink::ui::ListItem> rowItems_{};

  const char* headerTitle() const override { return "Apps"; }
  int listCount() const override { return static_cast<int>(rowItems_.size()); }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onBackButton() override;

  void rebuildRows();
};
