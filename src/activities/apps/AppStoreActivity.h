#pragma once

#include <string>
#include <vector>

#include "AppStoreLogic.h"
#include "AppStoreStorage.h"
#include "activities/UiListActivity.h"
#include "components/OptionPopup.h"

#ifndef APP_STORE_CATALOG_URL
#define APP_STORE_CATALOG_URL "https://github.com/onurcancamci/crosspoint-extended/releases/latest/download/apps.json"
#endif

class AppStoreActivity final : public UiListActivity {
 public:
  AppStoreActivity(GfxRenderer& renderer, MappedInputManager& mappedInput);

  void onEnter() override;
  void onExit() override;
  void render(RenderLock&& lock) override;
  bool preventAutoSleep() override;
  bool skipLoopDelay() override;

 private:
  enum class State { LIST, WIFI_SELECTION, LOADING_CATALOG, DOWNLOADING, NOTICE };
  enum class PendingAction { None, Check, Install, Update, UpdateAll };
  enum class RowAction { None, Install, Update, UpdateAll, Uninstall, DeleteData, DeleteFile };

  State state_ = State::LIST;
  PendingAction pendingAction_ = PendingAction::None;
  std::string pendingAppId_;
  bool wifiSessionStarted_ = false;

  std::vector<SdAppEntry> installed_;
  appstore::Catalog catalog_;
  bool catalogLoaded_ = false;
  std::vector<appstore::StoreRow> rows_;
  std::vector<std::string> rowValues_;
  std::vector<freeink::ui::ListItem> rowItems_;
  uint32_t updateCount_ = 0;

  OptionPopup actionPopup_;
  std::string statusText_;
  std::string noticeTitle_;
  std::string noticeMessage_;
  std::string lastError_;

  size_t transferProgress_ = 0;
  size_t transferTotal_ = 0;
  bool cancelTransfer_ = false;
  bool goHomeAfterCancel_ = false;
  int lastRenderedPercent_ = -1;
  unsigned long lastProgressUpdateMs_ = 0;

  const char* headerTitle() const override;
  int listCount() const override { return static_cast<int>(rowItems_.size()); }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void drawChrome() override;
  bool handleCustomInput() override;

  void loadInitialState();
  void rescanAndRebuild();
  void rebuildRowItems();
  std::string statusDetail(const appstore::StoreRow& row) const;
  int specialRowCount() const { return updateCount_ > 0 ? 2 : 1; }
  bool isUpdateAllRow(int index) const { return updateCount_ > 0 && index == 1; }
  int appIndexFromList(int index) const { return index - specialRowCount(); }

  void openActionPopup(int appIndex);
  void promptConfirm(RowAction action, int appIndex);
  void promptUpdateAll();
  void onConfirmResult(RowAction action, int appIndex, const ActivityResult& result);
  void performDelete(RowAction action, int appIndex);
  void showNotice(std::string title, std::string message = {});
  void returnToList();

  bool wifiConnected() const;
  void startWifiAction(PendingAction action, std::string appId = {});
  void launchWifiSelection();
  void onWifiResult(const ActivityResult& result);
  void executePendingAction();

  bool prepareTls();
  void beginTransfer(State state, std::string status);
  void onTransferProgress(size_t downloaded, size_t total);
  void cleanupTemp(const std::string& path);
  void performCheckForUpdates();
  void performSingleInstall(const appstore::CatalogApp& entry, bool isUpdate);
  bool downloadAndInstall(const appstore::CatalogApp& entry, bool isUpdate);
  void performUpdateAll();
  std::string verifyErrorText(appstore::AppVerifyError error) const;
  void renderNotice();
  void renderTransfer();
};
