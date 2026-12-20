#include "AppsActivity.h"

#include <FreeInkUIIcon.h>
#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>

#include <algorithm>
#include <cstdio>
#include <utility>

#include "AppHostActivity.h"
#include "AppStoreActivity.h"
#include "AppStoreLogic.h"
#include "AppStoreStorage.h"
#include "MappedInputManager.h"
#include "components/UITheme.h"
#include "components/icons/listIcons.h"

namespace fui = freeink::ui;

namespace {
constexpr int16_t ICON_SIZE = 32;
constexpr int STORE_ROW_INDEX = 0;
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
  if (forceRescanOnLoad_) {
    forceRescanOnLoad_ = false;
    std::vector<SdAppListingEntry> listing;
    if (listSdApps(listing) == SdAppsListStatus::IoError) {
      sdApps_.clear();
    } else {
      scanSdApps(listing, sdApps_);
      writeSdAppsCache(sdApps_);
    }
  } else {
    loadSdApps(sdApps_);
  }
  appstore::Catalog catalog;
  updateCount_ = 0;
  if (appstore::loadCatalogCache(catalog)) {
    updateCount_ = appstore::countAvailableUpdates(sdApps_, catalog);
  }
  rebuildRows();
}

void AppsActivity::clearApps() {
  rowItems_.clear();
  sdApps_.clear();
  storeBadge_.clear();
  std::vector<freeink::ui::ListItem>().swap(rowItems_);
  std::vector<SdAppEntry>().swap(sdApps_);
}

void AppsActivity::rebuildRows() {
  rowItems_.clear();
  rowItems_.reserve(sdApps_.size() + 1);

  {
    freeink::ui::ListItem item{};
    item.label = tr(STR_APP_STORE);
    item.icon = fui::bitmapFromIcon(icon_download_32);
    item.actionValue = STORE_ROW_INDEX;
    rowItems_.push_back(item);
  }

  for (size_t i = 0; i < sdApps_.size(); ++i) {
    freeink::ui::ListItem item{};
    item.label = sdApps_[i].displayName.c_str();
    item.icon = fui::bitmapFromIcon(icon_blocks_32);
    item.actionValue = static_cast<int16_t>(i + 1);
    rowItems_.push_back(item);
  }

  storeBadge_.clear();
  if (updateCount_ > 0) {
    char badge[48];
    if (updateCount_ == 1) {
      std::snprintf(badge, sizeof(badge), "%s", tr(STR_APP_STORE_ONE_UPDATE));
    } else {
      std::snprintf(badge, sizeof(badge), tr(STR_APP_STORE_UPDATES), static_cast<unsigned>(updateCount_));
    }
    storeBadge_ = badge;
    rowItems_[STORE_ROW_INDEX].value = storeBadge_.c_str();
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

  if (index == STORE_ROW_INDEX) {
    auto activity = makeUniqueNoThrow<AppStoreActivity>(renderer, mappedInput);
    if (!activity) {
      LOG_ERR("APPS", "OOM: could not start App Store");
      return;
    }
    startActivityForResult(std::move(activity), [this](const ActivityResult&) {
      forceRescanOnLoad_ = true;
      resetUi();
      loadApps();
      requestUpdate();
    });
    return;
  }

  const size_t sdIndex = static_cast<size_t>(index - 1);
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
