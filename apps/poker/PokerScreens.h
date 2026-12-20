#pragma once

// Poker screens as freestanding Toybox builders over plain models.
//
// No DeviceTarget, no Activity, no storage: the host UI tests build these
// against a fake DrawTarget and assert on the labels, hit targets and disabled
// controls. Card faces, card backs, chip/button markers and suit shapes are
// original 1bpp art drawn in PokerScreens.cpp.

#include <ToyboxScreen.h>

#include "PokerCore.h"
#include "PokerTournament.h"

namespace pokerui {

namespace fui = freeink::ui;

enum : fui::ActionId {
  ActionMenuRow = 1,
  ActionConfirmNew = 2,
  ActionCancelNew = 3,
  ActionDifficultyRow = 4,
  ActionSettingsBack = 5,
  ActionHelpNext = 6,
  ActionHelpPrev = 7,
  ActionHelpMenu = 8,
  ActionTableMenu = 9,
  ActionFold = 10,
  ActionCheckCall = 11,
  ActionBetRaise = 12,
  ActionAllIn = 13,
  ActionRaisePreset = 14,
  ActionRaiseMinus = 15,
  ActionRaisePlus = 16,
  ActionRaiseConfirm = 17,
  ActionRaiseCancel = 18,
  ActionNextHand = 19,
  ActionNewTournament = 20,
  ActionBackToMenu = 21,
};

enum class MenuRow : uint8_t { Continue = 0, NewTournament = 1, HowTo = 2, Settings = 3, Count = 4 };

struct MenuModel {
  bool hasSavedGame = false;
  const char* continueDetail = "";
  int selected = 0;
};

int startRows(const MenuModel& model);
MenuRow startRowAt(const MenuModel& model, int visibleIndex);
const char* startRowLabel(MenuRow row);
fui::Rect buildMenu(toybox::Screen& screen, const MenuModel& model);

struct ConfirmNewModel {
  const char* detail = "";
};

void buildConfirmNew(toybox::Screen& screen, const ConfirmNewModel& model);

struct SettingsModel {
  poker::AiDifficulty difficulty = poker::AiDifficulty::Normal;
  int selected = 1;
};

void buildSettings(toybox::Screen& screen, const SettingsModel& model);
const char* difficultyName(poker::AiDifficulty difficulty);

struct HelpModel {
  int page = 0;
};

int helpPageCount();
void buildHelp(toybox::Screen& screen, const HelpModel& model);

const char* seatName(int seat);

struct TableModel {
  poker::PublicState state{};
  poker::Card hole[poker::kPlayers][poker::kHoleCards]{};
  // Human cards are always visible; opponents are visible only when revealed.
  uint8_t holeVisibleMask = 0;
  int humanSeat = poker::kHumanSeat;
  bool humanTurn = false;
  poker::LegalActions legal{};
  const char* info = "";
  const char* statusLine = "";
  const char* logLines[4] = {};
  int logCount = 0;
};

fui::Rect buildTable(toybox::Screen& screen, const TableModel& model);

void formatCallLabel(const poker::LegalActions& legal, char* out, int cap);
void formatBetRaiseLabel(const poker::PublicState& state, const poker::LegalActions& legal, char* out, int cap);
void formatPotSummary(const poker::PublicState& state, char* out, int cap);

struct RaiseModel {
  poker::PublicState state{};
  poker::LegalActions legal{};
  int raiseTo = 0;
  int humanSeat = poker::kHumanSeat;
};

int clampRaiseTo(int desired, const poker::LegalActions& legal);
int raisePresetTo(int preset, const RaiseModel& model);
int stepRaiseTo(int current, int direction, const RaiseModel& model);
void formatRaiseLabel(int raiseTo, char* out, int cap);
fui::Rect buildRaisePanel(toybox::Screen& screen, const RaiseModel& model);

struct ResultModel {
  TableModel table{};
  poker::HandResult result{};
  bool hasResult = true;
  bool tournamentOver = false;
  bool humanEliminated = false;
  const char* message = nullptr;
};

fui::Rect buildResult(toybox::Screen& screen, const ResultModel& model);

struct TournamentEndModel {
  TableModel table{};
  poker::HandResult result{};
  bool hasResult = true;
  const char* message = nullptr;
};

fui::Rect buildTournamentEnd(toybox::Screen& screen, const TournamentEndModel& model);

}  // namespace pokerui
