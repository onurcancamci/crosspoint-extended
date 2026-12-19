#include "PokerApp.h"

#include <ToyboxFormat.h>
#include <ToyboxTheme.h>
#include <fonts/toybox_10.h>
#include <fonts/toybox_20.h>
#include <fonts/toybox_30.h>

#include <cstdio>
#include <cstring>
#include <new>

#ifdef SIMULATOR
// The simulator links all bundled apps into one binary, so each app needs
// unique symbol names for its metadata and entry point.
#define cp_app_metadata sim_poker_metadata
#define cp_app_entry sim_poker_entry
extern "C" const cp_app_metadata_t sim_poker_metadata;
#endif

CP_APP_METADATA("poker", "Poker", 1, CP_HOST_ABI_VERSION);

namespace fui = freeink::ui;

namespace {

constexpr char kStateDir[] = "/.crosspoint/apps/poker";
constexpr char kSavePath[] = "/.crosspoint/apps/poker/poker.sav";
constexpr char kSettingsPath[] = "/.crosspoint/apps/poker/poker.cfg";
constexpr uint32_t kAiPauseMs = 420;

bool readFileBytes(const char* path, uint8_t* out, const int expected) {
  cp_file_t file = cp_storage_open_path(path, CP_STORAGE_READ);
  if (file == CP_FILE_INVALID) return false;
  const int32_t size = cp_storage_size(file);
  if (size != expected) {
    cp_storage_close(file);
    return false;
  }
  const int32_t read = cp_storage_read(file, out, static_cast<uint32_t>(expected));
  cp_storage_close(file);
  return read == expected;
}

bool writeFileBytes(const char* path, const uint8_t* data, const int length) {
  cp_storage_mkdir(kStateDir);
  cp_file_t file = cp_storage_open_path(path, CP_STORAGE_WRITE);
  if (file == CP_FILE_INVALID) return false;
  const int32_t written = cp_storage_write(file, data, static_cast<uint32_t>(length));
  cp_storage_close(file);
  return written == length;
}

void aiYieldHook() { cp_delay_ms(1); }

uint64_t mix64(uint64_t hash, uint32_t value) {
  for (int i = 0; i < 4; ++i) {
    hash ^= (value >> (i * 8)) & 0xFFu;
    hash *= 1099511628211ULL;
  }
  return hash;
}

}  // namespace

PokerApp::PokerApp(freeink::ui::DisplayTarget& target) : target_(target) {}

PokerApp::~PokerApp() = default;

int PokerApp::run() {
  initialize();
  while (!cp_exit_requested()) {
    if (updateRequested_) {
      render();
      updateRequested_ = false;
    }
    if (cp_exit_requested()) break;
    const cpapp::InputState input = cpapp::pollInput();
    handleInput(input);
    if (screen_ == Screen::Table && aiPending_ && aiDueMs_ != 0 &&
        static_cast<int32_t>(cpapp::millis() - aiDueMs_) >= 0) {
      aiDueMs_ = 0;
      performAiAction();
    }
    if (!updateRequested_ && !aiPending_)
      cp_delay_ms(20);
    else if (aiPending_)
      cp_delay_ms(8);
  }
  // Mid-hand state is never written: the card already holds the pre-hand
  // checkpoint, so exiting restores it. Settled hands were saved immediately.
  return 0;
}

void PokerApp::initialize() {
  cp_storage_mkdir(kStateDir);
  difficulty_ = poker::AiDifficulty::Normal;
  loadSettings();
  hasValidTournament_ = loadTournament();
  if (!hasValidTournament_) {
    tournament_ = poker::Tournament{};
    updateSaveFlags();
  } else {
    updateSaveFlags();
  }
  buildContinueDetail();
  screen_ = Screen::Menu;
  handActive_ = false;
  aiPending_ = false;
  aiDueMs_ = 0;
  helpPage_ = 0;
  menuSelected_ = 0;
  updateRequested_ = true;
}

void PokerApp::loadSettings() {
  if (readFileBytes(kSettingsPath, settingsBuffer_, poker::kSettingsBytes)) {
    poker::AiDifficulty loaded;
    if (poker::decodeSettings(settingsBuffer_, poker::kSettingsBytes, loaded)) {
      difficulty_ = loaded;
      return;
    }
  }
  difficulty_ = poker::AiDifficulty::Normal;
}

void PokerApp::saveSettings() {
  const int length = poker::encodeSettings(difficulty_, settingsBuffer_, poker::kSettingsBytes);
  if (length > 0) writeFileBytes(kSettingsPath, settingsBuffer_, length);
}

bool PokerApp::loadTournament() {
  if (!readFileBytes(kSavePath, saveBuffer_, poker::kTournamentSaveBytes)) return false;
  poker::Tournament loaded;
  if (!poker::decodeTournamentSave(saveBuffer_, poker::kTournamentSaveBytes, loaded)) return false;
  tournament_ = loaded;
  return true;
}

bool PokerApp::saveTournament() {
  const int length = poker::encodeTournamentSave(tournament_, saveBuffer_, poker::kTournamentSaveBytes);
  if (length <= 0) return false;
  return writeFileBytes(kSavePath, saveBuffer_, length);
}

void PokerApp::updateSaveFlags() {
  hasSavedGame_ =
      hasValidTournament_ && tournament_.stacks[poker::kHumanSeat] > 0 && poker::activeCount(tournament_) >= 2;
  hasExistingSave_ = hasValidTournament_;
}

void PokerApp::startNewTournament() {
  const uint64_t uptime = cp_uptime_us();
  uint64_t seed = uptime ^ (static_cast<uint64_t>(cpapp::millis()) << 32) ^ 0x9E3779B97F4A7C15ULL;
  if (seed == 0) seed = 1;
  poker::startNewTournament(tournament_, seed);
  hasValidTournament_ = true;
  updateSaveFlags();
  buildContinueDetail();
  startHand();
}

void PokerApp::startHand() {
  if (!hasValidTournament_) return;
  // Save the pre-hand checkpoint before dealing; exiting mid-hand restores it.
  saveTournament();
  logCount_ = 0;
  decisionCounter_ = 0;
  raiseDraft_ = 0;
  aiPending_ = false;
  aiDueMs_ = 0;
  const int sb = poker::smallBlindForLevel(tournament_.blindLevel);
  const int bb = poker::bigBlindForLevel(tournament_.blindLevel);
  if (!hand_.start(tournament_.stacks, tournament_.buttonSeat, sb, bb, tournament_.deck)) {
    cpapp::logError("POKER", "Could not start hand");
    screen_ = Screen::Menu;
    requestUpdate();
    return;
  }
  handActive_ = true;
  screen_ = Screen::Table;
  char line[56];
  std::snprintf(line, sizeof(line), "HAND %u  BLINDS %d/%d", tournament_.handsCompleted + 1, sb, bb);
  appendLog(line);
  if (hand_.complete) {
    finishHand();
    return;
  }
  const int actor = hand_.actor();
  if (actor != poker::kHumanSeat) {
    aiPending_ = true;
    aiDueMs_ = 0;
  }
  requestUpdate();
}

void PokerApp::leaveTableToMenu() {
  // A hand in progress is abandoned: tournament_ was never mutated mid-hand,
  // and the saved card still holds the pre-hand checkpoint.
  handActive_ = false;
  aiPending_ = false;
  aiDueMs_ = 0;
  screen_ = Screen::Menu;
  menuSelected_ = 0;
  buildContinueDetail();
  requestUpdate();
}

void PokerApp::appendLog(const char* line) {
  if (line == nullptr) return;
  if (logCount_ < 4) {
    std::snprintf(logLines_[logCount_], sizeof(logLines_[0]), "%s", line);
    ++logCount_;
    return;
  }
  for (int i = 1; i < 4; ++i) {
    std::memcpy(logLines_[i - 1], logLines_[i], sizeof(logLines_[0]));
  }
  std::snprintf(logLines_[3], sizeof(logLines_[0]), "%s", line);
}

void PokerApp::logAction(const int seat, const poker::Action& action, const poker::PublicState& before,
                         const poker::LegalActions& legal) {
  char detail[32];
  switch (action.type) {
    case poker::ActionType::Fold:
      std::snprintf(detail, sizeof(detail), "FOLD");
      break;
    case poker::ActionType::Check:
      std::snprintf(detail, sizeof(detail), "CHECK");
      break;
    case poker::ActionType::Call:
      std::snprintf(detail, sizeof(detail), "CALL %d", legal.callAmount);
      break;
    case poker::ActionType::Bet:
      std::snprintf(detail, sizeof(detail), "BET %d", action.amount);
      break;
    case poker::ActionType::Raise:
      std::snprintf(detail, sizeof(detail), "RAISE TO %d", action.amount);
      break;
    case poker::ActionType::AllIn: {
      const int total = before.bets[seat] + before.stacks[seat];
      std::snprintf(detail, sizeof(detail), "ALL-IN %d", total);
      break;
    }
  }
  char line[56];
  std::snprintf(line, sizeof(line), "%s %s", pokerui::seatName(seat), detail);
  appendLog(line);
}

uint64_t PokerApp::deriveAiSeed(const int seat, const poker::PublicState& state) {
  uint64_t hash = 1469598103934665603ULL;
  hash = mix64(hash, static_cast<uint32_t>(seat));
  hash = mix64(hash, static_cast<uint32_t>(difficulty_));
  hash = mix64(hash, decisionCounter_);
  hash = mix64(hash, static_cast<uint32_t>(tournament_.rngState & 0xFFFFFFFFULL));
  hash = mix64(hash, static_cast<uint32_t>(tournament_.rngState >> 32));
  hash = mix64(hash, tournament_.handsCompleted);
  hash = mix64(hash, static_cast<uint32_t>(state.street));
  hash = mix64(hash, state.boardCount);
  hash = mix64(hash, static_cast<uint32_t>(state.currentBet));
  hash = mix64(hash, static_cast<uint32_t>(state.buttonSeat));
  for (int i = 0; i < poker::kPlayers; ++i) {
    hash = mix64(hash, static_cast<uint32_t>(state.stacks[i]));
    hash = mix64(hash, static_cast<uint32_t>(state.bets[i]));
    hash = mix64(hash, static_cast<uint32_t>(state.committed[i]));
  }
  return hash == 0 ? 1 : hash;
}

void PokerApp::performAiAction() {
  if (!handActive_ || hand_.complete) {
    aiPending_ = false;
    return;
  }
  const int actor = hand_.actor();
  if (actor < 0 || actor == poker::kHumanSeat) {
    aiPending_ = false;
    requestUpdate();
    return;
  }
  const poker::PublicState state = hand_.publicState();
  const poker::Card hole[2] = {hand_.hole[actor][0], hand_.hole[actor][1]};
  const poker::LegalActions legal = poker::legalActions(state, actor);
  const uint64_t seed = deriveAiSeed(actor, state);
  ++decisionCounter_;
  poker::Action chosen = poker::chooseAiAction(state, actor, hole, difficulty_, seed, &aiYieldHook);
  if (!poker::actionIsLegal(state, actor, chosen)) {
    if (legal.canCheck)
      chosen = poker::checkAction();
    else if (legal.canCall)
      chosen = poker::callAction();
    else
      chosen = poker::foldAction();
  }
  if (!hand_.applyAction(actor, chosen)) {
    if (legal.canCheck)
      chosen = poker::checkAction();
    else if (legal.canCall)
      chosen = poker::callAction();
    else
      chosen = poker::foldAction();
    if (!hand_.applyAction(actor, chosen)) {
      cpapp::logError("POKER", "AI action rejected");
      return;
    }
  }
  logAction(actor, chosen, state, legal);
  afterAction(actor);
}

void PokerApp::applyHumanAction(const poker::Action& action) {
  if (!handActive_ || hand_.complete || hand_.actor() != poker::kHumanSeat) return;
  const poker::PublicState state = hand_.publicState();
  const poker::LegalActions legal = poker::legalActions(state, poker::kHumanSeat);
  poker::Action actual = action;
  if (!poker::actionIsLegal(state, poker::kHumanSeat, actual)) return;
  if (!hand_.applyAction(poker::kHumanSeat, actual)) return;
  logAction(poker::kHumanSeat, actual, state, legal);
  afterAction(poker::kHumanSeat);
}

void PokerApp::afterAction(const int actorSeat) {
  (void)actorSeat;
  if (hand_.complete) {
    finishHand();
    return;
  }
  const int actor = hand_.actor();
  if (actor == poker::kHumanSeat) {
    aiPending_ = false;
    aiDueMs_ = 0;
  } else {
    aiPending_ = true;
    aiDueMs_ = 0;
  }
  requestUpdate();
}

void PokerApp::finishHand() {
  if (!handActive_ || !hand_.complete) return;
  poker::applyHandResult(tournament_, hand_);
  saveTournament();
  hasValidTournament_ = true;
  updateSaveFlags();
  handActive_ = false;
  aiPending_ = false;
  aiDueMs_ = 0;
  const bool humanOut = hand_.stacks[poker::kHumanSeat] <= 0;
  const bool tournamentOver = humanOut || poker::activeCount(tournament_) <= 1;
  if (tournamentOver) {
    buildTournamentMessage();
    screen_ = Screen::TournamentEnd;
  } else {
    screen_ = Screen::Result;
  }
  requestUpdate();
}

void PokerApp::buildTournamentMessage() {
  resultMessage_[0] = '\0';
  const int active = poker::activeCount(tournament_);
  if (active <= 1) {
    int winner = -1;
    for (int seat = 0; seat < poker::kPlayers; ++seat) {
      if (poker::seatBit(seat) & poker::activeMask(tournament_)) {
        winner = seat;
        break;
      }
    }
    if (winner == poker::kHumanSeat) {
      std::snprintf(resultMessage_, sizeof(resultMessage_), "YOU WIN THE TOURNAMENT");
    } else if (hand_.complete && hand_.stacks[poker::kHumanSeat] <= 0) {
      std::snprintf(resultMessage_, sizeof(resultMessage_), "YOU ARE ELIMINATED");
    } else if (winner >= 0) {
      std::snprintf(resultMessage_, sizeof(resultMessage_), "%s WINS THE TOURNAMENT", pokerui::seatName(winner));
    } else {
      std::snprintf(resultMessage_, sizeof(resultMessage_), "TOURNAMENT OVER");
    }
  } else if (hand_.complete && hand_.stacks[poker::kHumanSeat] <= 0) {
    std::snprintf(resultMessage_, sizeof(resultMessage_), "YOU ARE ELIMINATED");
  } else {
    std::snprintf(resultMessage_, sizeof(resultMessage_), "TOURNAMENT OVER");
  }
}

void PokerApp::fillTableModel(const bool resultMode) {
  const poker::PublicState state = hand_.publicState();
  tableModel_.state = state;
  for (int seat = 0; seat < poker::kPlayers; ++seat) {
    for (int i = 0; i < poker::kHoleCards; ++i) tableModel_.hole[seat][i] = hand_.hole[seat][i];
  }
  uint8_t visible = poker::seatBit(poker::kHumanSeat);
  if (resultMode && hand_.complete && hand_.showdown) {
    visible = static_cast<uint8_t>(visible | (hand_.revealedMask & ~poker::seatBit(poker::kHumanSeat)));
  }
  tableModel_.holeVisibleMask = visible;
  tableModel_.humanSeat = poker::kHumanSeat;
  const bool humanTurn =
      !resultMode && screen_ == Screen::Table && handActive_ && !hand_.complete && hand_.actor() == poker::kHumanSeat;
  tableModel_.humanTurn = humanTurn;
  if (humanTurn)
    tableModel_.legal = hand_.legalActionsFor(poker::kHumanSeat);
  else
    tableModel_.legal = poker::LegalActions{};

  const uint32_t handNo =
      resultMode ? (tournament_.handsCompleted > 0 ? tournament_.handsCompleted : 1) : tournament_.handsCompleted + 1;
  const uint32_t completedForLevel =
      resultMode ? (tournament_.handsCompleted > 0 ? tournament_.handsCompleted - 1 : 0) : tournament_.handsCompleted;
  const uint8_t level = static_cast<uint8_t>(poker::blindLevelForHands(completedForLevel));
  std::snprintf(info_, sizeof(info_), "LEVEL %u  %d/%d  HAND %u", static_cast<unsigned>(level), hand_.smallBlind,
                hand_.bigBlind, static_cast<unsigned>(handNo));
  tableModel_.info = info_;

  statusLine_[0] = '\0';
  if (!resultMode && !humanTurn) {
    const int actor = hand_.complete ? -1 : hand_.actor();
    if (actor >= 0) {
      std::snprintf(statusLine_, sizeof(statusLine_), "%s TO ACT", pokerui::seatName(actor));
    } else if (!handActive_) {
      std::snprintf(statusLine_, sizeof(statusLine_), "WAITING");
    }
  }
  tableModel_.statusLine = statusLine_;
  tableModel_.logCount = logCount_;
  for (int i = 0; i < 4; ++i) tableModel_.logLines[i] = i < logCount_ ? logLines_[i] : nullptr;
}

void PokerApp::fillRaiseModel() {
  raiseModel_.state = hand_.publicState();
  raiseModel_.legal = poker::legalActions(raiseModel_.state, poker::kHumanSeat);
  raiseModel_.humanSeat = poker::kHumanSeat;
  raiseModel_.raiseTo = pokerui::clampRaiseTo(raiseDraft_, raiseModel_.legal);
}

void PokerApp::buildContinueDetail() {
  continueDetail_[0] = '\0';
  if (!hasValidTournament_) return;
  if (poker::activeCount(tournament_) <= 1 || tournament_.stacks[poker::kHumanSeat] <= 0) {
    std::snprintf(continueDetail_, sizeof(continueDetail_), "TOURNAMENT OVER");
    return;
  }
  const uint8_t level = tournament_.blindLevel;
  std::snprintf(continueDetail_, sizeof(continueDetail_), "L%u %d/%d %d", static_cast<unsigned>(level),
                poker::smallBlindForLevel(level), poker::bigBlindForLevel(level),
                tournament_.stacks[poker::kHumanSeat]);
}

void PokerApp::handleAction(const fui::ActionId action, const int16_t value) {
  switch (screen_) {
    case Screen::Menu:
      if (action == pokerui::ActionMenuRow) {
        menuModel_.hasSavedGame = hasSavedGame_;
        const pokerui::MenuRow row = pokerui::startRowAt(menuModel_, value);
        switch (row) {
          case pokerui::MenuRow::Continue:
            if (hasSavedGame_) startHand();
            return;
          case pokerui::MenuRow::NewTournament:
            if (hasExistingSave_) {
              buildContinueDetail();
              screen_ = Screen::ConfirmNew;
              requestUpdate();
            } else {
              startNewTournament();
            }
            return;
          case pokerui::MenuRow::HowTo:
            helpPage_ = 0;
            screen_ = Screen::Help;
            requestUpdate();
            return;
          case pokerui::MenuRow::Settings:
            screen_ = Screen::Settings;
            requestUpdate();
            return;
          default:
            return;
        }
      }
      return;
    case Screen::ConfirmNew:
      if (action == pokerui::ActionConfirmNew) {
        startNewTournament();
      } else if (action == pokerui::ActionCancelNew) {
        screen_ = Screen::Menu;
        requestUpdate();
      }
      return;
    case Screen::Settings:
      if (action == pokerui::ActionDifficultyRow && value >= 0 && value <= 2) {
        difficulty_ = static_cast<poker::AiDifficulty>(value);
        saveSettings();
        requestUpdate();
      } else if (action == pokerui::ActionSettingsBack) {
        screen_ = Screen::Menu;
        requestUpdate();
      }
      return;
    case Screen::Help:
      if (action == pokerui::ActionHelpNext) {
        if (helpPage_ + 1 >= pokerui::helpPageCount())
          screen_ = Screen::Menu;
        else
          ++helpPage_;
        requestUpdate();
      } else if (action == pokerui::ActionHelpPrev) {
        if (helpPage_ > 0) --helpPage_;
        requestUpdate();
      } else if (action == pokerui::ActionHelpMenu) {
        screen_ = Screen::Menu;
        requestUpdate();
      }
      return;
    case Screen::Table:
      if (action == pokerui::ActionTableMenu) {
        leaveTableToMenu();
        return;
      }
      if (!handActive_ || hand_.complete || hand_.actor() != poker::kHumanSeat) return;
      if (action == pokerui::ActionFold) {
        applyHumanAction(poker::foldAction());
      } else if (action == pokerui::ActionCheckCall) {
        const poker::LegalActions legal = hand_.legalActionsFor(poker::kHumanSeat);
        if (legal.canCheck)
          applyHumanAction(poker::checkAction());
        else if (legal.canCall)
          applyHumanAction(poker::callAction());
      } else if (action == pokerui::ActionBetRaise) {
        const poker::LegalActions legal = hand_.legalActionsFor(poker::kHumanSeat);
        if (legal.canBetOrRaise) {
          fillRaiseModel();
          raiseDraft_ = pokerui::clampRaiseTo(legal.minRaiseTo, legal);
          screen_ = Screen::Raise;
          requestUpdate();
        }
      } else if (action == pokerui::ActionAllIn) {
        const poker::LegalActions legal = hand_.legalActionsFor(poker::kHumanSeat);
        if (legal.canAllIn) applyHumanAction(poker::allInAction());
      }
      return;
    case Screen::Raise: {
      if (action == pokerui::ActionRaiseCancel) {
        screen_ = Screen::Table;
        requestUpdate();
        return;
      }
      fillRaiseModel();
      if (action == pokerui::ActionRaisePreset && value >= 0 && value <= 3) {
        raiseDraft_ = pokerui::raisePresetTo(value, raiseModel_);
        requestUpdate();
      } else if (action == pokerui::ActionRaiseMinus) {
        raiseDraft_ = pokerui::stepRaiseTo(raiseDraft_, -1, raiseModel_);
        requestUpdate();
      } else if (action == pokerui::ActionRaisePlus) {
        raiseDraft_ = pokerui::stepRaiseTo(raiseDraft_, 1, raiseModel_);
        requestUpdate();
      } else if (action == pokerui::ActionRaiseConfirm) {
        const int target = pokerui::clampRaiseTo(raiseDraft_, raiseModel_.legal);
        const poker::Action chosen =
            raiseModel_.state.currentBet == 0 ? poker::betAction(target) : poker::raiseAction(target);
        screen_ = Screen::Table;
        applyHumanAction(chosen);
      }
      return;
    }
    case Screen::Result:
      if (action == pokerui::ActionNextHand) {
        startHand();
      } else if (action == pokerui::ActionNewTournament) {
        startNewTournament();
      } else if (action == pokerui::ActionBackToMenu || action == pokerui::ActionTableMenu) {
        leaveTableToMenu();
      }
      return;
    case Screen::TournamentEnd:
      if (action == pokerui::ActionNewTournament) {
        startNewTournament();
      } else if (action == pokerui::ActionBackToMenu || action == pokerui::ActionTableMenu) {
        leaveTableToMenu();
      }
      return;
  }
}

void PokerApp::handleInput(const cpapp::InputState& input) {
  if (input.wasReleased(CP_BUTTON_BACK)) {
    switch (screen_) {
      case Screen::Menu:
        cp_request_exit(0);
        return;
      case Screen::ConfirmNew:
      case Screen::Settings:
      case Screen::Help:
        screen_ = Screen::Menu;
        requestUpdate();
        return;
      case Screen::Raise:
        screen_ = Screen::Table;
        requestUpdate();
        return;
      case Screen::Table:
      case Screen::Result:
      case Screen::TournamentEnd:
        leaveTableToMenu();
        return;
    }
  }
  if (!input.wasTapped() || !interactionsReady_) return;
  fui::InputSnapshot tap;
  tap.touchReleased = true;
  tap.touchX = static_cast<int16_t>(input.touchX);
  tap.touchY = static_cast<int16_t>(input.touchY);
  const fui::ActionEvent event = interactions_.route(tap);
  if (event.action == fui::NO_ACTION) return;
  handleAction(event.action, event.value);
}

void PokerApp::render() {
  target_.fill(target_.deviceContext().screen(), fui::Paint::solid(fui::Color::White));
  const fui::DeviceContext device = target_.deviceContext();
  const fui::InputSnapshot noInput{};
  interactionsReady_ = false;
  toybox::Frame frame(target_, device, noInput, interactions_);
  toybox::Screen surface(frame);

  switch (screen_) {
    case Screen::Menu:
      buildContinueDetail();
      menuModel_.hasSavedGame = hasSavedGame_;
      menuModel_.continueDetail = continueDetail_;
      menuModel_.selected = menuSelected_;
      pokerui::buildMenu(surface, menuModel_);
      break;
    case Screen::ConfirmNew:
      confirmModel_.detail = continueDetail_;
      pokerui::buildConfirmNew(surface, confirmModel_);
      break;
    case Screen::Settings:
      settingsModel_.difficulty = difficulty_;
      settingsModel_.selected = static_cast<int>(difficulty_);
      pokerui::buildSettings(surface, settingsModel_);
      break;
    case Screen::Help:
      helpModel_.page = helpPage_;
      pokerui::buildHelp(surface, helpModel_);
      break;
    case Screen::Table:
      fillTableModel(false);
      pokerui::buildTable(surface, tableModel_);
      break;
    case Screen::Raise:
      fillRaiseModel();
      raiseModel_.raiseTo = pokerui::clampRaiseTo(raiseDraft_, raiseModel_.legal);
      pokerui::buildRaisePanel(surface, raiseModel_);
      break;
    case Screen::Result:
      fillTableModel(true);
      resultModel_.table = tableModel_;
      resultModel_.result = hand_.result;
      resultModel_.hasResult = true;
      resultModel_.tournamentOver = false;
      resultModel_.humanEliminated = hand_.stacks[poker::kHumanSeat] <= 0;
      resultModel_.message = nullptr;
      pokerui::buildResult(surface, resultModel_);
      break;
    case Screen::TournamentEnd:
      fillTableModel(true);
      buildTournamentMessage();
      endModel_.table = tableModel_;
      endModel_.result = hand_.result;
      endModel_.hasResult = hand_.complete;
      endModel_.message = resultMessage_;
      pokerui::buildTournamentEnd(surface, endModel_);
      break;
  }

  interactionsReady_ = true;
  toybox::reportOverflow(interactions_, "Poker");
  cpapp::present(CP_REFRESH_FAST);
  if (screen_ == Screen::Table && aiPending_ && aiDueMs_ == 0) {
    aiDueMs_ = cpapp::millis() + kAiPauseMs;
  }
}

extern "C" int cp_app_entry(void) {
  uint8_t* framebuffer = cp_framebuffer();
  const int width = cp_framebuffer_width();
  const int height = cp_framebuffer_height();
  const int stride = cp_framebuffer_stride();
  if (framebuffer == nullptr || width <= 0 || height <= 0 || stride <= 0) {
    cp_request_exit(1);
    return 1;
  }

  freeink::ui::DisplayTarget displayTarget(framebuffer, static_cast<int16_t>(width), static_cast<int16_t>(height),
                                           static_cast<int16_t>(stride));
  displayTarget.setFont(freeink::ui::FONT_SLOT_SMALL, toybox::fonts::kToybox10);
  displayTarget.setFont(freeink::ui::FONT_SLOT_BODY, toybox::fonts::kToybox20);
  displayTarget.setFont(freeink::ui::FONT_SLOT_TITLE, toybox::fonts::kToybox30);
  toybox::verifyCutMetrics(toybox::fonts::kToybox10, toybox::kTileCut, "toybox_10");
  toybox::verifyCutMetrics(toybox::fonts::kToybox20, toybox::kUiCut, "toybox_20");
  toybox::verifyCutMetrics(toybox::fonts::kToybox30, toybox::kDisplayCut, "toybox_30");

  PokerApp* app = new (std::nothrow) PokerApp(displayTarget);
  if (app == nullptr) {
    cpapp::logError("POKER", "Out of memory starting Poker");
    cp_request_exit(1);
    return 1;
  }
  const int result = app->run();
  delete app;
  return result;
}
