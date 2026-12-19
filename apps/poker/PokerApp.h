#pragma once

// Poker as a standalone SD-card app. Thin SDK adapter: framebuffer/Toybox
// rendering, input routing through the revealed-interaction gate, and storage
// under /.crosspoint/apps/poker/. Rules, tournament, AI and screens are
// freestanding and host-tested.

#include <FreeInkUIDisplayTarget.h>
#include <ToyboxScreen.h>
#include <crosspoint_apps/cp_app.h>
#include <crosspoint_apps/cp_app_support.h>

#include "PokerAi.h"
#include "PokerCore.h"
#include "PokerScreens.h"
#include "PokerTournament.h"

class PokerApp final {
 public:
  explicit PokerApp(freeink::ui::DisplayTarget& target);
  ~PokerApp();

  int run();

 private:
  enum class Screen : uint8_t { Menu, ConfirmNew, Settings, Help, Table, Raise, Result, TournamentEnd };

  void initialize();
  void handleInput(const cpapp::InputState& input);
  void handleAction(freeink::ui::ActionId action, int16_t value);
  void render();
  void requestUpdate() { updateRequested_ = true; }

  void loadSettings();
  void saveSettings();
  bool loadTournament();
  bool saveTournament();
  void updateSaveFlags();

  void startNewTournament();
  void startHand();
  void leaveTableToMenu();
  void finishHand();
  void performAiAction();
  void applyHumanAction(const poker::Action& action);
  void afterAction(int actorSeat);
  uint64_t deriveAiSeed(int seat, const poker::PublicState& state);

  void fillTableModel(bool resultMode);
  void fillRaiseModel();
  void appendLog(const char* line);
  void logAction(int seat, const poker::Action& action, const poker::PublicState& before,
                 const poker::LegalActions& legal);
  void buildContinueDetail();
  void buildTournamentMessage();

  freeink::ui::DisplayTarget& target_;
  toybox::Interactions interactions_;
  bool interactionsReady_ = false;
  bool updateRequested_ = true;

  Screen screen_ = Screen::Menu;
  poker::AiDifficulty difficulty_ = poker::AiDifficulty::Normal;
  poker::Tournament tournament_{};
  poker::HandState hand_{};

  bool hasValidTournament_ = false;
  bool hasSavedGame_ = false;
  bool hasExistingSave_ = false;
  bool handActive_ = false;
  bool aiPending_ = false;
  uint32_t aiDueMs_ = 0;
  uint32_t decisionCounter_ = 0;
  int raiseDraft_ = 0;
  int helpPage_ = 0;
  int menuSelected_ = 0;

  char continueDetail_[40] = {};
  char resultMessage_[64] = {};
  char info_[48] = {};
  char statusLine_[32] = {};
  char logLines_[4][56] = {};
  int logCount_ = 0;

  pokerui::TableModel tableModel_;
  pokerui::ResultModel resultModel_;
  pokerui::TournamentEndModel endModel_;
  pokerui::RaiseModel raiseModel_;
  pokerui::MenuModel menuModel_;
  pokerui::SettingsModel settingsModel_;
  pokerui::HelpModel helpModel_;
  pokerui::ConfirmNewModel confirmModel_;

  uint8_t saveBuffer_[poker::kTournamentSaveBytes] = {};
  uint8_t settingsBuffer_[poker::kSettingsBytes] = {};
};
