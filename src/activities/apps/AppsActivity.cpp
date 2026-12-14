#include "AppsActivity.h"

#include <FreeInkUIIcon.h>
#include <GfxRenderer.h>
#include <Logging.h>

#include <algorithm>

#include "../calculator/CalculatorActivity.h"
#include "../chess/ChessActivity.h"
#include "../sudoku/SudokuActivity.h"
#include "MappedInputManager.h"
#include "components/UITheme.h"
#include "components/icons/listIcons.h"

namespace fui = freeink::ui;

namespace {
constexpr int16_t ICON_SIZE = 32;
}  // namespace

AppsActivity::AppsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
    : UiListActivity("Apps", renderer, mappedInput) {
  rowItems_[0].label = "CALCULATOR";
  rowItems_[0].icon = fui::bitmapFromIcon(icon_blocks_32);
  rowItems_[0].actionValue = 0;
  rowItems_[1].label = "SUDOKU";
  rowItems_[1].icon = fui::bitmapFromIcon(icon_blocks_32);
  rowItems_[1].actionValue = 1;
  rowItems_[2].label = "CHESS";
  rowItems_[2].icon = fui::bitmapFromIcon(icon_blocks_32);
  rowItems_[2].actionValue = 2;
}

void AppsActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  // Content below the GUI.drawHeader band, above the button hints.
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));

  fui::ListProps props;
  props.items = rowItems_.data();
  props.count = static_cast<uint16_t>(rowItems_.size());
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;  // physical buttons stay in loop()
  const auto& theme = screen.theme();
  const int16_t textHeight = static_cast<int16_t>(screen.target().lineHeight(theme.bodyText.font) +
                                                  screen.target().lineHeight(theme.smallText.font));
  const int16_t paddingY = mappedInput.hasTouch() ? theme.listTouchRowPaddingY : theme.listRowPaddingY;
  props.rowHeight = static_cast<int16_t>(std::max<int16_t>(textHeight, ICON_SIZE) + 2 * paddingY);
  syncListViewport(screen, props);
  screen.list(props);
}

void AppsActivity::activateIndex(const int index) {
  if (index < 0 || index >= kRowCount) return;
  app.clearTapFlash();

  std::unique_ptr<Activity> activity;
  if (index == 0) {
    activity = CalculatorActivity::create(renderer, mappedInput);
  } else if (index == 1) {
    activity = SudokuActivity::create(renderer, mappedInput);
  } else {
    activity = ChessActivity::create(renderer, mappedInput);
  }
  if (!activity) {
    LOG_ERR("APPS", "OOM: could not start app %d", index);
    return;
  }
  startActivityForResult(std::move(activity), [this](const ActivityResult&) {
    resetUi();
    requestUpdate();
  });
}

void AppsActivity::onBackButton() { onGoHome(HomeMenuItem::APPS); }
