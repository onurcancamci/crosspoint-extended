#pragma once

#include <array>

#include "activities/UiListActivity.h"

// Home's app folder: Sudoku and Chess live here instead of occupying two
// top-level Home rows of their own.
class AppsActivity final : public UiListActivity {
 public:
  AppsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput);

 private:
  static constexpr int kRowCount = 3;

  std::array<freeink::ui::ListItem, kRowCount> rowItems_{};

  const char* headerTitle() const override { return "APPS"; }
  int listCount() const override { return kRowCount; }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onBackButton() override;
};
