#include "AppsActivity.h"

#include <FreeInkUIIcon.h>
#include <GfxRenderer.h>
#include <Logging.h>

#include <algorithm>
#include <utility>

#include "AppHostActivity.h"
#include "MappedInputManager.h"
#include "components/UITheme.h"
#include "components/icons/listIcons.h"

namespace fui = freeink::ui;

namespace {
constexpr int16_t ICON_SIZE = 32;
}  // namespace

AppsActivity::AppsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
    : UiListActivity("Apps", renderer, mappedInput) {
  rebuildRows();
}

void AppsActivity::onEnter() {
  loadApps();
  UiListActivity::onEnter();
}

void AppsActivity::onExit() {
  clearApps();
  UiListActivity::onExit();
}

void AppsActivity::onPause() {
  // Free the listing while another activity (e.g. an app) is in front of us.
  // The render task may still be painting this screen until we take the lock.
  RenderLock lock;
  clearApps();
  UiListActivity::onPause();
}

void AppsActivity::onResume() {
  UiListActivity::onResume();
  loadApps();
  requestUpdate();
}

void AppsActivity::loadApps() {
  rowItems_.clear();
  loadSdApps(sdApps_);
  rebuildRows();
}

void AppsActivity::clearApps() {
  rowItems_.clear();
  sdApps_.clear();
  std::vector<freeink::ui::ListItem>().swap(rowItems_);
  std::vector<SdAppEntry>().swap(sdApps_);
}

void AppsActivity::rebuildRows() {
  rowItems_.clear();
  rowItems_.reserve(sdApps_.size());
  for (size_t i = 0; i < sdApps_.size(); ++i) {
    freeink::ui::ListItem item{};
    item.label = sdApps_[i].displayName.c_str();
    item.icon = fui::bitmapFromIcon(icon_blocks_32);
    item.actionValue = static_cast<int16_t>(i);
    rowItems_.push_back(item);
  }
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
  if (index < 0 || index >= listCount()) return;
  app.clearTapFlash();

  const size_t sdIndex = static_cast<size_t>(index);
  if (sdIndex >= sdApps_.size()) return;
  std::unique_ptr<Activity> activity =
      makeUniqueNoThrow<AppHostActivity>(renderer, mappedInput, sdApps_[sdIndex].path, sdApps_[sdIndex].displayName);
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
