#include "AppStoreActivity.h"

#include <Arduino.h>
#include <FontCacheManager.h>
#include <FreeInkUIIcon.h>
#include <GfxRenderer.h>
#include <HalDisplay.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>
#include <WiFi.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>

#include "MappedInputManager.h"
#include "SdAppScanner.h"
#include "SilentRestart.h"
#include "activities/network/WifiSelectionActivity.h"
#include "activities/util/ConfirmationActivity.h"
#include "components/UITheme.h"
#include "components/icons/listIcons.h"
#include "fontIds.h"
#include "network/HttpDownloader.h"

namespace fui = freeink::ui;

namespace {
constexpr int16_t kIconSize = 32;
constexpr const char* kCatalogFetchTempPath = "/.crosspoint/app-store.fetch.tmp";

template <typename... Args>
std::string formatTr(const StrId id, Args... args) {
  char buffer[192];
  std::snprintf(buffer, sizeof(buffer), I18N.get(id), args...);
  return buffer;
}

std::string formatBytes(const size_t bytes) {
  char buffer[32];
  if (bytes >= 1024 * 1024) {
    std::snprintf(buffer, sizeof(buffer), "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
  } else if (bytes >= 1024) {
    std::snprintf(buffer, sizeof(buffer), "%.0f KB", static_cast<double>(bytes) / 1024.0);
  } else {
    std::snprintf(buffer, sizeof(buffer), "%zu B", bytes);
  }
  return buffer;
}
}  // namespace

AppStoreActivity::AppStoreActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
    : UiListActivity("AppStore", renderer, mappedInput) {}

void AppStoreActivity::onEnter() {
  appstore::cleanupStaleAppStoreTemps();
  loadInitialState();
  UiListActivity::onEnter();
}

void AppStoreActivity::onExit() {
  Activity::onExit();
  if (WiFi.getMode() != WIFI_MODE_NULL) {
    WiFi.disconnect(false);
    delay(30);
    silentRestart();
  }
}

bool AppStoreActivity::preventAutoSleep() { return state_ == State::LOADING_CATALOG || state_ == State::DOWNLOADING; }

bool AppStoreActivity::skipLoopDelay() { return state_ == State::LOADING_CATALOG || state_ == State::DOWNLOADING; }

const char* AppStoreActivity::headerTitle() const { return tr(STR_APP_STORE); }

void AppStoreActivity::drawChrome() {
  const auto& metrics = UITheme::getInstance().getMetrics();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, renderer.getScreenWidth(), metrics.headerHeight},
                 tr(STR_APP_STORE));
}

void AppStoreActivity::loadInitialState() {
  catalog_ = {};
  catalogLoaded_ = appstore::loadCatalogCache(catalog_);
  rescanAndRebuild();
}

void AppStoreActivity::rescanAndRebuild() {
  std::vector<SdAppListingEntry> listing;
  const SdAppsListStatus status = listSdApps(listing);
  if (status == SdAppsListStatus::IoError) {
    LOG_ERR("APPSTORE", "Cannot list /Apps");
    installed_.clear();
  } else {
    scanSdApps(listing, installed_);
  }
  rows_ = appstore::mergeCatalogAndInstalled(installed_, catalog_);
  updateCount_ = 0;
  for (const auto& row : rows_) {
    if (appstore::hasCompatibleUpdate(row)) ++updateCount_;
  }
  rebuildRowItems();
}

std::string AppStoreActivity::statusDetail(const appstore::StoreRow& row) const {
  switch (row.status) {
    case appstore::AppStoreStatus::Install:
      return formatTr(StrId::STR_APP_INSTALL_VERSION, static_cast<unsigned>(row.catalog.version));
    case appstore::AppStoreStatus::Incompatible:
    case appstore::AppStoreStatus::UpdateIncompatible:
      return formatTr(StrId::STR_APP_REQUIRES_ABI, static_cast<unsigned long>(row.catalog.requiredAbi));
    case appstore::AppStoreStatus::UpdateAvailable:
      return formatTr(StrId::STR_APP_UPDATE_DETAIL, static_cast<unsigned>(row.installedVersion),
                      static_cast<unsigned>(row.catalog.version));
    case appstore::AppStoreStatus::UpToDate:
      return tr(STR_APP_UP_TO_DATE);
    case appstore::AppStoreStatus::Installed:
      return tr(STR_INSTALLED);
    case appstore::AppStoreStatus::Unmanaged:
      return tr(STR_APP_INVALID_FILE);
  }
  return {};
}

void AppStoreActivity::rebuildRowItems() {
  const int total = specialRowCount() + static_cast<int>(rows_.size());
  rowValues_.assign(static_cast<size_t>(total), std::string());
  if (updateCount_ > 0) {
    rowValues_[1] = updateCount_ == 1 ? std::string(tr(STR_APP_STORE_ONE_UPDATE))
                                      : formatTr(StrId::STR_APP_STORE_UPDATES, updateCount_);
  }
  for (size_t i = 0; i < rows_.size(); ++i) {
    rowValues_[static_cast<size_t>(specialRowCount()) + i] = statusDetail(rows_[i]);
  }

  rowItems_.clear();
  rowItems_.reserve(static_cast<size_t>(total));
  {
    fui::ListItem item{};
    item.label = tr(STR_CHECK_UPDATES);
    item.icon = fui::bitmapFromIcon(icon_refresh_cw_32);
    if (!catalogLoaded_) item.subtitle = tr(STR_APP_CHECK_HINT);
    item.actionValue = static_cast<int16_t>(0);
    rowItems_.push_back(item);
  }
  if (updateCount_ > 0) {
    fui::ListItem item{};
    item.label = tr(STR_UPDATE_ALL);
    item.icon = fui::bitmapFromIcon(icon_download_32);
    item.value = rowValues_[1].c_str();
    item.actionValue = static_cast<int16_t>(1);
    rowItems_.push_back(item);
  }
  for (size_t i = 0; i < rows_.size(); ++i) {
    const int rowIndex = static_cast<int>(specialRowCount()) + static_cast<int>(i);
    fui::ListItem item{};
    item.label = rows_[i].name.c_str();
    item.icon = fui::bitmapFromIcon(icon_blocks_32);
    if (!rowValues_[static_cast<size_t>(rowIndex)].empty())
      item.value = rowValues_[static_cast<size_t>(rowIndex)].c_str();
    item.actionValue = static_cast<int16_t>(rowIndex);
    rowItems_.push_back(item);
  }
  if (nav.selected >= listCount()) nav.selected = std::max(0, listCount() - 1);
}

void AppStoreActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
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
  props.rowHeight = static_cast<int16_t>(std::max<int16_t>(textHeight, kIconSize) + 2 * paddingY);
  syncListViewport(screen, props);
  screen.list(props);
}

void AppStoreActivity::showNotice(std::string title, std::string message) {
  actionPopup_.dismiss();
  state_ = State::NOTICE;
  noticeTitle_ = std::move(title);
  noticeMessage_ = std::move(message);
  requestUpdate();
}

void AppStoreActivity::returnToList() {
  state_ = State::LIST;
  noticeTitle_.clear();
  noticeMessage_.clear();
  requestUpdate();
}

void AppStoreActivity::activateIndex(const int index) {
  if (state_ != State::LIST || index < 0 || index >= listCount()) return;
  app.clearTapFlash();
  if (index == 0) {
    startWifiAction(PendingAction::Check);
    return;
  }
  if (isUpdateAllRow(index)) {
    promptUpdateAll();
    return;
  }
  const int appIndex = appIndexFromList(index);
  if (appIndex < 0 || appIndex >= static_cast<int>(rows_.size())) return;
  openActionPopup(appIndex);
}

void AppStoreActivity::openActionPopup(const int appIndex) {
  if (appIndex < 0 || appIndex >= static_cast<int>(rows_.size())) return;
  const appstore::StoreRow& row = rows_[static_cast<size_t>(appIndex)];
  std::vector<std::string> labels;
  std::vector<RowAction> actions;
  if (row.status == appstore::AppStoreStatus::Unmanaged) {
    labels.emplace_back(tr(STR_APP_DELETE_FILE));
    actions.push_back(RowAction::DeleteFile);
  } else {
    if (row.status == appstore::AppStoreStatus::Install) {
      labels.emplace_back(tr(STR_INSTALL));
      actions.push_back(RowAction::Install);
    } else if (row.status == appstore::AppStoreStatus::UpdateAvailable) {
      labels.emplace_back(tr(STR_UPDATE));
      actions.push_back(RowAction::Update);
    }
    if (row.installed) {
      labels.emplace_back(tr(STR_PLUGIN_UNINSTALL));
      actions.push_back(RowAction::Uninstall);
      labels.emplace_back(tr(STR_APP_DELETE_DATA));
      actions.push_back(RowAction::DeleteData);
    }
  }
  if (actions.empty()) {
    if (row.hasCatalog) {
      showNotice(row.name, formatTr(StrId::STR_APP_REQUIRES_ABI, static_cast<unsigned long>(row.catalog.requiredAbi)));
    }
    return;
  }
  labels.emplace_back(tr(STR_CANCEL));
  actions.push_back(RowAction::None);

  std::vector<const char*> optionPtrs;
  optionPtrs.reserve(labels.size());
  for (const std::string& label : labels) optionPtrs.push_back(label.c_str());
  actionPopup_.show(row.name.c_str(), optionPtrs.data(), static_cast<int>(optionPtrs.size()), 0,
                    [this, appIndex, actions = std::move(actions)](const int index) {
                      if (index < 0 || index >= static_cast<int>(actions.size())) return;
                      const RowAction action = actions[static_cast<size_t>(index)];
                      if (action == RowAction::None) {
                        requestUpdate();
                        return;
                      }
                      app.clearTapFlash();
                      promptConfirm(action, appIndex);
                    });
  requestUpdate();
}

void AppStoreActivity::promptUpdateAll() {
  uint32_t count = 0;
  for (const auto& row : rows_) {
    if (appstore::hasCompatibleUpdate(row)) ++count;
  }
  if (count == 0) return;
  const std::string heading = tr(STR_UPDATE_ALL);
  const std::string body = formatTr(StrId::STR_APP_UPDATE_ALL_CONFIRM, count);
  auto confirmation =
      makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, heading, body, tr(STR_CANCEL), tr(STR_UPDATE));
  if (!confirmation) {
    LOG_ERR("APPSTORE", "OOM: update-all confirmation");
    showNotice(tr(STR_MEMORY_ERROR));
    return;
  }
  startActivityForResult(std::move(confirmation),
                         [this](const ActivityResult& result) { onConfirmResult(RowAction::UpdateAll, -1, result); });
}

void AppStoreActivity::promptConfirm(const RowAction action, const int appIndex) {
  if (appIndex < 0 || appIndex >= static_cast<int>(rows_.size())) return;
  const appstore::StoreRow& row = rows_[static_cast<size_t>(appIndex)];
  std::string heading;
  std::string body;
  std::string confirmLabel;
  switch (action) {
    case RowAction::Install:
      heading = formatTr(StrId::STR_APP_INSTALL_CONFIRM, row.name.c_str());
      confirmLabel = tr(STR_INSTALL);
      break;
    case RowAction::Update:
      heading = formatTr(StrId::STR_APP_UPDATE_CONFIRM, row.name.c_str());
      body = statusDetail(row);
      confirmLabel = tr(STR_UPDATE);
      break;
    case RowAction::Uninstall:
      heading = tr(STR_APP_UNINSTALL_TITLE);
      body = formatTr(StrId::STR_APP_UNINSTALL_CONFIRM, row.name.c_str());
      confirmLabel = tr(STR_PLUGIN_UNINSTALL);
      break;
    case RowAction::DeleteData:
      heading = tr(STR_APP_DELETE_DATA);
      body = formatTr(StrId::STR_APP_DELETE_DATA_CONFIRM, row.name.c_str());
      confirmLabel = tr(STR_DELETE);
      break;
    case RowAction::DeleteFile:
      heading = tr(STR_APP_DELETE_FILE);
      body = formatTr(StrId::STR_APP_DELETE_FILE_CONFIRM, row.name.c_str());
      confirmLabel = tr(STR_DELETE);
      break;
    default:
      return;
  }
  auto confirmation =
      makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, heading, body, tr(STR_CANCEL), confirmLabel);
  if (!confirmation) {
    LOG_ERR("APPSTORE", "OOM: confirmation dialog");
    showNotice(tr(STR_MEMORY_ERROR));
    return;
  }
  startActivityForResult(std::move(confirmation), [this, action, appIndex](const ActivityResult& result) {
    onConfirmResult(action, appIndex, result);
  });
}

void AppStoreActivity::onConfirmResult(const RowAction action, const int appIndex, const ActivityResult& result) {
  if (result.isCancelled) {
    requestUpdate();
    return;
  }
  if (action == RowAction::UpdateAll) {
    startWifiAction(PendingAction::UpdateAll);
    return;
  }
  if (appIndex < 0 || appIndex >= static_cast<int>(rows_.size())) return;
  if (action == RowAction::Install || action == RowAction::Update) {
    const std::string id = rows_[static_cast<size_t>(appIndex)].id;
    if (id.empty()) return;
    startWifiAction(action == RowAction::Install ? PendingAction::Install : PendingAction::Update, id);
    return;
  }
  performDelete(action, appIndex);
}

void AppStoreActivity::performDelete(const RowAction action, const int appIndex) {
  if (appIndex < 0 || appIndex >= static_cast<int>(rows_.size())) return;
  const appstore::StoreRow row = rows_[static_cast<size_t>(appIndex)];
  bool failed = false;
  if (action == RowAction::DeleteFile) {
    if (row.status != appstore::AppStoreStatus::Unmanaged || !appstore::isSafeAppsFilePath(row.unmanagedPath)) {
      failed = true;
    } else if (Storage.exists(row.unmanagedPath.c_str()) && !Storage.remove(row.unmanagedPath.c_str())) {
      LOG_ERR("APPSTORE", "Could not delete %s", row.unmanagedPath.c_str());
      failed = true;
    }
  } else if (action == RowAction::Uninstall || action == RowAction::DeleteData) {
    const std::vector<std::string> targets = appstore::uninstallTargets(row);
    if (targets.empty() && !row.installed) failed = true;
    for (const std::string& path : targets) {
      if (!Storage.exists(path.c_str())) continue;
      if (!Storage.remove(path.c_str())) {
        LOG_ERR("APPSTORE", "Could not delete %s", path.c_str());
        failed = true;
      }
    }
    if (action == RowAction::DeleteData) {
      std::string dataDir;
      if (!appstore::appDataDeleteTarget(row, dataDir)) {
        failed = true;
      } else if (Storage.exists(dataDir.c_str())) {
        if (!appstore::isSafeAppDataDirPath(dataDir) || !Storage.removeDir(dataDir.c_str())) {
          LOG_ERR("APPSTORE", "Could not delete app data %s", dataDir.c_str());
          failed = true;
        }
      }
    }
  } else {
    return;
  }

  rescanAndRebuild();
  if (failed) {
    showNotice(tr(STR_APP_DELETE_FAILED), row.name);
  } else {
    state_ = State::LIST;
    requestUpdate();
  }
}

// --- Network lifecycle ------------------------------------------------------

bool AppStoreActivity::wifiConnected() const {
  return WiFi.status() == WL_CONNECTED && WiFi.localIP() != IPAddress(0, 0, 0, 0);
}

void AppStoreActivity::startWifiAction(const PendingAction action, std::string appId) {
  pendingAction_ = action;
  pendingAppId_ = std::move(appId);
  if (wifiConnected()) {
    executePendingAction();
    return;
  }
  launchWifiSelection();
}

void AppStoreActivity::launchWifiSelection() {
  WiFi.mode(WIFI_STA);
  auto wifi = makeUniqueNoThrow<WifiSelectionActivity>(renderer, mappedInput);
  if (!wifi) {
    LOG_ERR("APPSTORE", "OOM: Wi-Fi selection");
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
    pendingAction_ = PendingAction::None;
    pendingAppId_.clear();
    showNotice(tr(STR_MEMORY_ERROR));
    return;
  }
  wifiSessionStarted_ = true;
  state_ = State::WIFI_SELECTION;
  requestUpdate();
  startActivityForResult(std::move(wifi), [this](const ActivityResult& result) { onWifiResult(result); });
}

void AppStoreActivity::onWifiResult(const ActivityResult& result) {
  if (result.isCancelled) {
    pendingAction_ = PendingAction::None;
    pendingAppId_.clear();
    if (!wifiSessionStarted_) {
      WiFi.disconnect(true);
      WiFi.mode(WIFI_OFF);
    }
    state_ = State::LIST;
    showNotice(tr(STR_WIFI_CONN_FAILED));
    return;
  }
  if (!wifiConnected()) {
    pendingAction_ = PendingAction::None;
    pendingAppId_.clear();
    state_ = State::LIST;
    showNotice(tr(STR_WIFI_CONN_FAILED));
    return;
  }
  executePendingAction();
}

void AppStoreActivity::executePendingAction() {
  const PendingAction action = pendingAction_;
  pendingAction_ = PendingAction::None;
  const std::string appId = std::move(pendingAppId_);
  pendingAppId_.clear();
  switch (action) {
    case PendingAction::Check:
      performCheckForUpdates();
      return;
    case PendingAction::Install:
    case PendingAction::Update: {
      const appstore::CatalogApp* found = appstore::findCatalogApp(catalog_, appId);
      if (found == nullptr) {
        showNotice(tr(STR_APP_CATALOG_INVALID));
        return;
      }
      const appstore::CatalogApp entry = *found;
      if (entry.requiredAbi > appruntime::kHostAbiVersion) {
        showNotice(tr(STR_APP_REQUIRES_ABI_TITLE),
                   formatTr(StrId::STR_APP_REQUIRES_ABI, static_cast<unsigned long>(entry.requiredAbi)));
        return;
      }
      performSingleInstall(entry, action == PendingAction::Update);
      return;
    }
    case PendingAction::UpdateAll:
      performUpdateAll();
      return;
    case PendingAction::None:
      return;
  }
}

bool AppStoreActivity::prepareTls() {
  if (auto* fcm = renderer.getFontCacheManager()) {
    RenderLock lock(*this);
    fcm->releaseSdFontCaches();
  }
  if (ESP.getFreeHeap() < HttpDownloader::MIN_TLS_FREE_HEAP ||
      ESP.getMaxAllocHeap() < HttpDownloader::MIN_TLS_MAX_ALLOC) {
    LOG_ERR("APPSTORE", "Low heap for TLS (%u free, %u max block)", ESP.getFreeHeap(), ESP.getMaxAllocHeap());
    return false;
  }
  return true;
}

void AppStoreActivity::beginTransfer(const State state, std::string status) {
  transferProgress_ = 0;
  transferTotal_ = 0;
  cancelTransfer_ = false;
  goHomeAfterCancel_ = false;
  lastRenderedPercent_ = -1;
  lastProgressUpdateMs_ = 0;
  statusText_ = std::move(status);
  state_ = state;
  requestUpdateAndWait();
}

void AppStoreActivity::onTransferProgress(const size_t downloaded, const size_t total) {
  transferProgress_ = downloaded;
  transferTotal_ = total;
  mappedInput.update(true);
  if (mappedInput.wasPressed(MappedInputManager::Button::Back) ||
      mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    cancelTransfer_ = true;
  }
  if (mappedInput.wasHomeGesture()) {
    cancelTransfer_ = true;
    goHomeAfterCancel_ = true;
  }
  const int percent = total > 0 ? static_cast<int>(std::min<uint64_t>(100, downloaded * 100ULL / total)) : 0;
  const unsigned long now = millis();
  if (lastRenderedPercent_ < 0 || percent >= 100 || (total > 0 && percent >= lastRenderedPercent_ + 5) ||
      now - lastProgressUpdateMs_ >= 5000) {
    lastRenderedPercent_ = percent;
    lastProgressUpdateMs_ = now;
    requestUpdate(true);
  }
}

void AppStoreActivity::cleanupTemp(const std::string& path) {
  if (path.empty()) return;
  Storage.remove(path.c_str());
  const std::string part = path + ".part";
  Storage.remove(part.c_str());
}

std::string AppStoreActivity::verifyErrorText(const appstore::AppVerifyError error) const {
  switch (error) {
    case appstore::AppVerifyError::SizeMismatch:
      return tr(STR_APP_SIZE_MISMATCH);
    case appstore::AppVerifyError::ShaMismatch:
      return tr(STR_APP_SHA_MISMATCH);
    case appstore::AppVerifyError::InvalidMetadata:
    case appstore::AppVerifyError::MetadataMismatch:
      return tr(STR_APP_METADATA_MISMATCH);
    case appstore::AppVerifyError::IncompatibleAbi:
      return tr(STR_APP_ERROR_ABI);
    case appstore::AppVerifyError::OpenFailed:
      return tr(STR_APP_STORAGE_ERROR);
    case appstore::AppVerifyError::Ok:
      return {};
  }
  return {};
}

void AppStoreActivity::performCheckForUpdates() {
  if (!prepareTls()) {
    showNotice(tr(STR_MEMORY_ERROR));
    return;
  }
  if (!Storage.ensureDirectoryExists("/.crosspoint")) {
    showNotice(tr(STR_APP_STORAGE_ERROR));
    return;
  }
  cleanupTemp(kCatalogFetchTempPath);
  beginTransfer(State::LOADING_CATALOG, tr(STR_APP_CHECKING));

  const auto result = HttpDownloader::downloadToFile(
      APP_STORE_CATALOG_URL, kCatalogFetchTempPath,
      [this](const size_t downloaded, const size_t total) { onTransferProgress(downloaded, total); }, &cancelTransfer_,
      "", "", {}, /*downgradeRedirectsToHttp=*/false);

  if (result == HttpDownloader::ABORTED && goHomeAfterCancel_) {
    cleanupTemp(kCatalogFetchTempPath);
    onGoHome();
    return;
  }
  if (result == HttpDownloader::ABORTED) {
    cleanupTemp(kCatalogFetchTempPath);
    showNotice(tr(STR_APP_CHECK_CANCELLED));
    return;
  }
  if (result != HttpDownloader::OK) {
    const int httpStatus = (result == HttpDownloader::HTTP_ERROR) ? HttpDownloader::lastStatus() : 0;
    LOG_ERR("APPSTORE", "Catalog fetch failed: %d (HTTP %d)", static_cast<int>(result), httpStatus);
    cleanupTemp(kCatalogFetchTempPath);
    showNotice(tr(STR_APP_CHECK_FAILED), httpStatus > 0 ? "HTTP " + std::to_string(httpStatus) : std::string());
    return;
  }

  appstore::Catalog candidate;
  const bool parsed = appstore::parseCatalogFile(kCatalogFetchTempPath, candidate);
  cleanupTemp(kCatalogFetchTempPath);
  if (!parsed) {
    showNotice(tr(STR_APP_CATALOG_INVALID));
    return;
  }
  if (!appstore::saveCatalogCache(candidate)) {
    showNotice(tr(STR_APP_CACHE_SAVE_FAILED));
    return;
  }
  catalog_ = std::move(candidate);
  catalogLoaded_ = true;
  rescanAndRebuild();
  state_ = State::LIST;
  requestUpdate();
}

bool AppStoreActivity::downloadAndInstall(const appstore::CatalogApp& entry, const bool isUpdate) {
  lastError_.clear();
  if (!appstore::validateCatalogApp(entry)) {
    lastError_ = tr(STR_APP_CATALOG_INVALID);
    return false;
  }
  if (!prepareTls()) {
    lastError_ = tr(STR_MEMORY_ERROR);
    return false;
  }
  if (!Storage.ensureDirectoryExists("/Apps")) {
    lastError_ = tr(STR_APP_STORAGE_ERROR);
    return false;
  }
  const std::string tempPath = appstore::appTempDownloadPath(entry.id);
  if (tempPath.empty()) {
    lastError_ = tr(STR_APP_CATALOG_INVALID);
    return false;
  }
  cleanupTemp(tempPath);

  beginTransfer(State::DOWNLOADING, isUpdate ? formatTr(StrId::STR_APP_UPDATING, entry.name.c_str())
                                             : formatTr(StrId::STR_APP_INSTALLING, entry.name.c_str()));

  const auto result = HttpDownloader::downloadToFile(
      entry.downloadUrl, tempPath,
      [this](const size_t downloaded, const size_t total) { onTransferProgress(downloaded, total); }, &cancelTransfer_,
      "", "", {}, /*downgradeRedirectsToHttp=*/false);

  if (result == HttpDownloader::ABORTED) {
    cleanupTemp(tempPath);
    lastError_ = tr(STR_APP_DOWNLOAD_CANCELLED);
    return false;
  }
  if (result != HttpDownloader::OK) {
    LOG_ERR("APPSTORE", "Download failed for %s: %d", entry.id.c_str(), static_cast<int>(result));
    cleanupTemp(tempPath);
    lastError_ = formatTr(StrId::STR_APP_DOWNLOAD_FAILED, entry.name.c_str());
    return false;
  }

  const appstore::AppVerifyError verifyError = appstore::verifyAppFile(tempPath.c_str(), entry);
  if (verifyError != appstore::AppVerifyError::Ok) {
    lastError_ = verifyErrorText(verifyError);
    cleanupTemp(tempPath);
    return false;
  }

  const std::string canonical = appstore::canonicalAppPath(entry.id);
  if (canonical.empty() || !Storage.ensureDirectoryExists("/Apps")) {
    cleanupTemp(tempPath);
    lastError_ = tr(STR_APP_STORAGE_ERROR);
    return false;
  }
  const std::string partPath = tempPath + ".part";
  Storage.remove(partPath.c_str());
  if (!Storage.replaceFile(tempPath.c_str(), canonical.c_str())) {
    cleanupTemp(tempPath);
    lastError_ = tr(STR_APP_INSTALL_FAILED);
    return false;
  }
  appstore::cleanupDuplicateAppBinaries(entry.id, canonical);
  rescanAndRebuild();
  return true;
}

void AppStoreActivity::performSingleInstall(const appstore::CatalogApp& entry, const bool isUpdate) {
  const bool ok = downloadAndInstall(entry, isUpdate);
  if (goHomeAfterCancel_) {
    onGoHome();
    return;
  }
  if (!ok) {
    showNotice(isUpdate ? tr(STR_UPDATE_FAILED) : tr(STR_APP_INSTALL_FAILED), lastError_);
    return;
  }
  state_ = State::LIST;
  requestUpdate();
}

void AppStoreActivity::performUpdateAll() {
  std::vector<appstore::CatalogApp> pending;
  for (const auto& row : rows_) {
    if (row.hasCatalog && appstore::hasCompatibleUpdate(row)) pending.push_back(row.catalog);
  }
  if (pending.empty()) {
    state_ = State::LIST;
    requestUpdate();
    return;
  }
  for (const appstore::CatalogApp& entry : pending) {
    const bool ok = downloadAndInstall(entry, true);
    if (goHomeAfterCancel_) {
      onGoHome();
      return;
    }
    if (!ok) {
      showNotice(tr(STR_UPDATE_FAILED),
                 formatTr(StrId::STR_APP_UPDATE_FAILED_APP, entry.name.c_str(), lastError_.c_str()));
      return;
    }
  }
  state_ = State::LIST;
  requestUpdate();
}

// --- Input / rendering ------------------------------------------------------

bool AppStoreActivity::handleCustomInput() {
  if (actionPopup_.isActive()) {
    actionPopup_.handleInput(mappedInput, [this] { requestUpdate(); });
    return true;
  }
  if (state_ == State::LIST) return false;
  if (state_ == State::NOTICE) {
    int x = 0;
    int y = 0;
    if (mappedInput.wasReleased(MappedInputManager::Button::Back) ||
        mappedInput.wasReleased(MappedInputManager::Button::Confirm) || mappedInput.wasScreenTapped(x, y)) {
      returnToList();
    }
    return true;
  }
  return true;
}

void AppStoreActivity::renderNotice() {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int pageHeight = renderer.getScreenHeight();
  const int lineHeight = renderer.getLineHeight(UI_10_FONT_ID);
  const int centerY = (pageHeight - lineHeight) / 2;
  renderer.clearScreen();
  drawChrome();
  renderer.drawCenteredText(UI_10_FONT_ID, centerY - lineHeight, noticeTitle_.c_str(), true, EpdFontFamily::BOLD);
  if (!noticeMessage_.empty()) {
    renderer.drawCenteredText(UI_10_FONT_ID, centerY + metrics.verticalSpacing, noticeMessage_.c_str());
  }
  const auto labels = mappedInput.mapLabels(tr(STR_BACK), "", "", "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer();
}

void AppStoreActivity::renderTransfer() {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int pageWidth = renderer.getScreenWidth();
  const int pageHeight = renderer.getScreenHeight();
  const int lineHeight = renderer.getLineHeight(UI_10_FONT_ID);
  const int centerY = (pageHeight - lineHeight) / 2;
  renderer.clearScreen();
  drawChrome();
  renderer.drawCenteredText(UI_10_FONT_ID, centerY - lineHeight, statusText_.c_str());

  const int barY = centerY + metrics.verticalSpacing;
  const int percent =
      transferTotal_ > 0 ? static_cast<int>(std::min<uint64_t>(100, transferProgress_ * 100ULL / transferTotal_)) : 0;
  GUI.drawProgressBar(
      renderer,
      Rect{metrics.contentSidePadding, barY, pageWidth - metrics.contentSidePadding * 2, metrics.progressBarHeight},
      percent, 100);
  const std::string progressText = transferTotal_ > 0
                                       ? formatBytes(transferProgress_) + " / " + formatBytes(transferTotal_)
                                       : formatBytes(transferProgress_);
  renderer.drawCenteredText(UI_10_FONT_ID,
                            barY + metrics.progressBarHeight + BaseTheme::PROGRESS_LABEL_GAP + lineHeight,
                            progressText.c_str());
  const auto labels = mappedInput.mapLabels(tr(STR_CANCEL), "", "", "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer();
}

void AppStoreActivity::render(RenderLock&& lock) {
  if (state_ == State::NOTICE) {
    renderNotice();
    return;
  }
  if (state_ == State::LOADING_CATALOG || state_ == State::DOWNLOADING) {
    renderTransfer();
    return;
  }
  if (state_ == State::LIST && actionPopup_.isActive()) {
    renderer.clearScreen();
    drawChrome();
    renderUi();
    for (int pass = 0; activeNav().consumeRebuildNeeded() && pass < 8; ++pass) {
      renderer.clearScreen();
      drawChrome();
      renderUi();
    }
    actionPopup_.processRender(renderer, mappedInput);
    return;
  }
  UiListActivity::render(std::move(lock));
}
