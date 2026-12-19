#include "BackgammonApp.h"

#include <ToyboxFormat.h>
#include <fonts/toybox_10.h>
#include <fonts/toybox_20.h>
#include <fonts/toybox_30.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>

#ifdef SIMULATOR
#define cp_app_metadata sim_backgammon_metadata
#define cp_app_entry sim_backgammon_entry
extern "C" const cp_app_metadata_t sim_backgammon_metadata;
#endif

CP_APP_METADATA("backgammon", "Backgammon", 1, CP_HOST_ABI_VERSION);

namespace {

using Rect = fui::Rect;

constexpr char kStateDir[] = "/.crosspoint/apps/backgammon";
constexpr char kSettingsPath[] = "/.crosspoint/apps/backgammon/backgammon.cfg";
constexpr char kSavePath[] = "/.crosspoint/apps/backgammon/backgammon.sav";
constexpr int kSaveVersion = 1;
constexpr int kSettingsVersion = 2;

constexpr int kBarHeight = 38;
constexpr int kBarBottomMargin = 2;
constexpr int kButtonHeight = 32;
constexpr int kIconSize = 26;
constexpr int kRowHeight = 56;
constexpr int kRowGap = 10;
constexpr int kSettingsRowsTop = 102;
constexpr int kCheckerRadius = 17;
constexpr int kTipGap = 24;
constexpr uint32_t kAiStepDelayMs = 650;

bool readFileText(const char* path, const size_t cap, std::string& out) {
  out.clear();
  cp_file_t file = cp_storage_open_path(path, CP_STORAGE_READ);
  if (file == CP_FILE_INVALID) return false;
  const int32_t size = cp_storage_size(file);
  if (size <= 0 || static_cast<uint32_t>(size) > cap) {
    cp_storage_close(file);
    return false;
  }
  out.resize(static_cast<size_t>(size));
  const int32_t read = cp_storage_read(file, out.data(), static_cast<uint32_t>(size));
  cp_storage_close(file);
  return read == size;
}

bool writeFileText(const char* path, const char* text) {
  cp_file_t file = cp_storage_open_path(path, CP_STORAGE_WRITE);
  if (file == CP_FILE_INVALID) return false;
  const size_t length = std::strlen(text);
  const int32_t written = cp_storage_write(file, text, static_cast<uint32_t>(length));
  cp_storage_close(file);
  return written == static_cast<int32_t>(length);
}

void writeChunk(cp_file_t file, const char* text) {
  cp_storage_write(file, text, static_cast<uint32_t>(std::strlen(text)));
}

struct AiProgress {
  uint32_t startMs = 0;
  uint32_t lastYieldMs = 0;
  uint32_t budgetMs = 0;
};

bool pollAi(void* raw) {
  AiProgress* const progress = static_cast<AiProgress*>(raw);
  const uint32_t now = cp_millis();
  if (now - progress->lastYieldMs >= 20) {
    cp_delay_ms(1);
    progress->lastYieldMs = cp_millis();
  }
  if (progress->budgetMs == 0) return false;
  return static_cast<int32_t>(cp_millis() - progress->startMs) >= static_cast<int32_t>(progress->budgetMs);
}

const freeink::ui::BitmapFont& fontFor(const fui::FontId slot) {
  if (slot == fui::FONT_SLOT_TITLE) return toybox::fonts::kToybox30;
  if (slot == fui::FONT_SLOT_SMALL) return toybox::fonts::kToybox10;
  return toybox::fonts::kToybox20;
}

}  // namespace

BackgammonApp::BackgammonApp(freeink::ui::DisplayTarget& displayTarget) : target(displayTarget) {}

BackgammonApp::Geometry BackgammonApp::geometry() const {
  Geometry g;
  g.width = target.logicalWidth();
  g.height = target.logicalHeight();
  g.barTop = g.height - kBarHeight - kBarBottomMargin;
  g.barBottom = g.height - kBarBottomMargin;

  const int buttonY = g.barTop + (kBarHeight - kButtonHeight) / 2;
  g.back = fui::makeRect(12, buttonY, 44, kButtonHeight);
  g.settings = fui::makeRect(g.width - 12 - 44, buttonY, 44, kButtonHeight);
  const int contentLeft = g.back.right() + 12;
  const int contentRight = g.settings.x - 12;
  const int halfWidth = (contentRight - contentLeft) / 2;
  g.score = fui::makeRect(contentLeft, buttonY, halfWidth - 4, kButtonHeight);
  g.status = fui::makeRect(contentLeft + halfWidth + 4, buttonY, halfWidth - 4, kButtonHeight);

  g.boardX = 8;
  g.boardY = 5;
  g.boardW = g.width - 16;
  g.boardH = g.barTop - g.boardY - 4;
  const int pad = 12;
  const int innerX = g.boardX + pad;
  const int innerW = g.boardW - 2 * pad;
  g.barW = 40;
  g.colW = (innerW - g.barW) / 12;
  const int usedW = g.colW * 12 + g.barW;
  const int startX = innerX + (innerW - usedW) / 2;
  g.leftX = startX;
  g.barX = g.leftX + 6 * g.colW;
  g.rightX = g.barX + g.barW;
  g.topY = g.boardY + pad;
  g.bottomY = g.boardY + g.boardH - pad;
  g.midY = (g.topY + g.bottomY) / 2;
  return g;
}

Rect BackgammonApp::settingsRowRect(const Geometry& g, int row) const {
  const int rowW = std::min(540, g.width - 80);
  const int x = (g.width - rowW) / 2;
  const int y = kSettingsRowsTop + row * (kRowHeight + kRowGap);
  return fui::makeRect(x, y, rowW, kRowHeight);
}

bool BackgammonApp::inRect(const Rect& rect, int x, int y) const {
  return x >= rect.x && x < rect.right() && y >= rect.y && y < rect.bottom();
}

bool BackgammonApp::mapTouch(const int rawX, const int rawY, int& x, int& y) const {
  const int appWidth = target.logicalWidth();
  const int appHeight = target.logicalHeight();
  // The firmware hands apps touch coordinates in the renderer's current logical
  // frame, which is the portrait 480x800 Home/Apps frame on this fork, while
  // this app draws in the panel's native landscape 800x480 frame. Undo the
  // Portrait 90-degree rotation when the dimensions differ; if a future host
  // already hands over landscape coordinates they pass straight through.
  if (hostScreenWidth == appWidth && hostScreenHeight == appHeight) {
    x = rawX;
    y = rawY;
    return true;
  }
  if (hostScreenWidth == appHeight && hostScreenHeight == appWidth && appWidth > appHeight) {
    x = rawY;
    y = hostScreenWidth - 1 - rawX;
    return x >= 0 && x < appWidth && y >= 0 && y < appHeight;
  }
  x = rawX;
  y = rawY;
  return x >= 0 && x < appWidth && y >= 0 && y < appHeight;
}

void BackgammonApp::pointColumn(const Geometry& g, int point, int& colX, bool& top) const {
  if (point >= 12) {
    top = true;
    const int col = point - 12;
    colX = col < 6 ? g.leftX + col * g.colW : g.rightX + (col - 6) * g.colW;
  } else {
    top = false;
    const int col = 11 - point;
    colX = col < 6 ? g.leftX + col * g.colW : g.rightX + (col - 6) * g.colW;
  }
}

int BackgammonApp::pointCheckerCenterY(const Geometry& g, const bool top, const int index, const int count) const {
  const int radius = kCheckerRadius;
  const int outer = top ? g.topY + 3 : g.bottomY - 3;
  const int firstCenter = top ? outer + radius : outer - radius;
  const int limitY = top ? g.midY - kTipGap - radius : g.midY + kTipGap + radius;
  const int travel = std::max(0, top ? limitY - firstCenter : firstCenter - limitY);
  int spacing = radius * 2 - 4;
  if (count > 1) {
    const int fit = travel / (count - 1);
    if (spacing > fit) spacing = fit;
    if (spacing < 5) spacing = 5;
  }
  return top ? firstCenter + index * spacing : firstCenter - index * spacing;
}

int BackgammonApp::pointAt(const Geometry& g, int x, int y) const {
  if (y < g.topY || y > g.bottomY) return -1;
  int col = -1;
  if (x >= g.leftX && x < g.barX) {
    col = (x - g.leftX) / g.colW;
  } else if (x >= g.rightX && x < g.rightX + 6 * g.colW) {
    col = 6 + (x - g.rightX) / g.colW;
  } else {
    return -1;
  }
  if (col < 0 || col > 11) return -1;
  return y < g.midY ? 12 + col : 11 - col;
}

bool BackgammonApp::inBar(const Geometry& g, int x, int y) const {
  return x >= g.barX && x < g.barX + g.barW && y >= g.topY && y <= g.bottomY;
}

void BackgammonApp::initialize() {
  cp_storage_mkdir(kStateDir);
  hostScreenWidth = cp_screen_width();
  hostScreenHeight = cp_screen_height();
  rng = cp_millis() * 2654435761u + 1u;
  if (rng == 0) rng = 1;
  loadSettings();
  if (!loadState()) {
    startNewGame(false);
    return;
  }
  if (!gameOver) {
    if (isAiTurn()) {
      aiThinking = true;
    } else if (phase == Phase::Roll) {
      startRoll();
    } else {
      refreshAllowedMoves();
      if (allowedCount == 0) {
        passPending = true;
        passDeadlineMs = cp_millis() + 700;
      }
    }
  }
  requestUpdate();
}

int BackgammonApp::run() {
  initialize();
  while (!cp_exit_requested()) {
    if (updateRequested) {
      render();
      updateRequested = false;
    }
    if (passPending && !gameOver && static_cast<int32_t>(cp_millis() - passDeadlineMs) >= 0) {
      passPending = false;
      finishTurn();
    }
    if (aiThinking && !gameOver) playAiTurn();
    if (aiAnimating && static_cast<int32_t>(cp_millis() - aiNextStepMs) >= 0) stepAiAnimation();
    if (cp_exit_requested()) break;
    const cpapp::InputState input = cpapp::pollInput();
    handleInput(input);
    if (!updateRequested && !aiThinking && !aiAnimating && !passPending && !cp_exit_requested())
      cp_delay_ms(20);
    else if (passPending || aiThinking || aiAnimating)
      cp_delay_ms(5);
  }
  saveState();
  return 0;
}

void BackgammonApp::startNewGame(const bool keepScore) {
  if (!keepScore) {
    score[0] = 0;
    score[1] = 0;
  }
  backgammon::setStartPosition(board);
  turn = backgammon::Player::White;
  phase = Phase::Roll;
  screen = Screen::Game;
  remainingCount = 0;
  selectedSource = backgammon::kNoSelection;
  allowedCount = 0;
  gameOver = false;
  winner = -1;
  aiThinking = false;
  aiAnimating = false;
  aiPlan.from = backgammon::kNoSelection;
  aiPlan.to = backgammon::kNoSelection;
  aiPlan.count = 0;
  aiStepIndex = 0;
  passPending = false;
  maxUsableDice = 0;
  mergedPlanCount = 0;
  startRoll();
}

void BackgammonApp::resetScore() {
  score[0] = 0;
  score[1] = 0;
  saveState();
  requestUpdate();
}

void BackgammonApp::refreshAllowedMoves() {
  allowedCount = 0;
  mergedPlanCount = 0;
  maxUsableDice = 0;
  if (gameOver || remainingCount <= 0 || isAiTurn()) return;
  const backgammon::TurnOutcome outcome = backgammon::generateTurn(
      board, turn, remainingDice, remainingCount, workspace.turn, allowedMoves, backgammon::kMaxFirstMoves, nullptr, 0);
  allowedCount = outcome.firstMoveCount;
  maxUsableDice = outcome.maxUsed;
}

void BackgammonApp::consumeRemainingDie(const uint8_t value) {
  int dieIndex = -1;
  for (int d = 0; d < remainingCount; ++d) {
    if (remainingDice[d] == value) {
      dieIndex = d;
      break;
    }
  }
  if (dieIndex < 0) return;
  for (int d = dieIndex; d + 1 < remainingCount; ++d) remainingDice[d] = remainingDice[d + 1];
  --remainingCount;
  if (remainingCount > 0) remainingDice[remainingCount] = 0;
}

void BackgammonApp::refreshMergedPlans() {
  mergedPlanCount = 0;
  if (gameOver || selectedSource == backgammon::kNoSelection || remainingCount < 2 || isAiTurn()) {
    return;
  }
  mergedPlanCount =
      backgammon::generateMergedMoves(board, turn, remainingDice, remainingCount, selectedSource, mergedPlans, 32);
  int write = 0;
  for (int i = 0; i < mergedPlanCount; ++i) {
    const backgammon::MovePlan plan = mergedPlans[i];
    backgammon::Board next = board;
    uint8_t dice[4] = {};
    int diceCount = remainingCount;
    for (int d = 0; d < diceCount; ++d) dice[d] = remainingDice[d];
    for (int m = 0; m < plan.count; ++m) {
      backgammon::applyMove(next, turn, plan.moves[m]);
      int dieIndex = -1;
      for (int d = 0; d < diceCount; ++d) {
        if (dice[d] == plan.moves[m].die) {
          dieIndex = d;
          break;
        }
      }
      if (dieIndex >= 0) {
        for (int d = dieIndex; d + 1 < diceCount; ++d) dice[d] = dice[d + 1];
        --diceCount;
      }
    }
    const backgammon::TurnOutcome rest =
        backgammon::generateTurn(next, turn, dice, diceCount, workspace.turn, nullptr, 0, nullptr, 0);
    if (plan.count + rest.maxUsed == maxUsableDice) {
      mergedPlans[write++] = plan;
    }
  }
  mergedPlanCount = write;
}

bool BackgammonApp::canSelectSource(const int source) const {
  for (int i = 0; i < allowedCount; ++i) {
    if (allowedMoves[i].from == source) return true;
  }
  return false;
}

void BackgammonApp::selectSource(const int source) {
  if (canSelectSource(source)) {
    selectedSource = selectedSource == source ? backgammon::kNoSelection : source;
  } else {
    selectedSource = backgammon::kNoSelection;
  }
  refreshMergedPlans();
  requestUpdate();
}

void BackgammonApp::finishHumanMove() {
  selectedSource = backgammon::kNoSelection;
  mergedPlanCount = 0;
  if (backgammon::hasWon(board, turn)) {
    finishGame(turn);
    return;
  }
  if (remainingCount <= 0) {
    finishTurn();
    return;
  }
  refreshAllowedMoves();
  if (allowedCount == 0) {
    finishTurn();
    return;
  }
  saveState();
  requestUpdate();
}

bool BackgammonApp::tryMove(const int from, const int to) {
  for (int i = 0; i < allowedCount; ++i) {
    const backgammon::Move& move = allowedMoves[i];
    if (move.from != from || move.to != to) continue;
    backgammon::applyMove(board, turn, move);
    consumeRemainingDie(move.die);
    finishHumanMove();
    return true;
  }
  for (int i = 0; i < mergedPlanCount; ++i) {
    const backgammon::MovePlan& plan = mergedPlans[i];
    if (plan.from != from || plan.to != to) continue;
    for (int m = 0; m < plan.count; ++m) {
      backgammon::applyMove(board, turn, plan.moves[m]);
      consumeRemainingDie(plan.moves[m].die);
    }
    finishHumanMove();
    return true;
  }
  return false;
}

void BackgammonApp::finishTurn() {
  selectedSource = backgammon::kNoSelection;
  allowedCount = 0;
  mergedPlanCount = 0;
  maxUsableDice = 0;
  remainingCount = 0;
  phase = Phase::Roll;
  passPending = false;
  aiAnimating = false;
  turn = backgammon::otherPlayer(turn);
  if (!gameOver && isAiTurn()) {
    aiThinking = true;
    saveState();
    requestUpdate();
  } else if (!gameOver) {
    startRoll();
  } else {
    saveState();
    requestUpdate();
  }
}

void BackgammonApp::finishGame(const backgammon::Player winningPlayer) {
  gameOver = true;
  winner = static_cast<int>(winningPlayer);
  ++score[winner];
  phase = Phase::Roll;
  remainingCount = 0;
  allowedCount = 0;
  mergedPlanCount = 0;
  maxUsableDice = 0;
  selectedSource = backgammon::kNoSelection;
  aiThinking = false;
  aiAnimating = false;
  aiPlan.from = backgammon::kNoSelection;
  aiPlan.to = backgammon::kNoSelection;
  aiPlan.count = 0;
  aiStepIndex = 0;
  passPending = false;
  saveState();
  requestUpdate();
}

void BackgammonApp::startRoll() {
  if (gameOver || aiThinking || aiAnimating || isAiTurn() || phase != Phase::Roll) return;
  const uint8_t d1 = backgammon::rollDie(rng);
  const uint8_t d2 = backgammon::rollDie(rng);
  backgammon::makeDice(d1, d2, remainingDice, remainingCount);
  phase = Phase::Move;
  selectedSource = backgammon::kNoSelection;
  mergedPlanCount = 0;
  refreshAllowedMoves();
  if (allowedCount == 0) {
    passPending = true;
    passDeadlineMs = cp_millis() + 700;
  } else {
    passPending = false;
  }
  saveState();
  requestUpdate();
}

void BackgammonApp::playAiTurn() {
  if (!aiThinking) return;
  aiThinking = false;
  if (gameOver || !isAiTurn()) {
    requestUpdate();
    return;
  }
  if (phase == Phase::Roll) {
    const uint8_t d1 = backgammon::rollDie(rng);
    const uint8_t d2 = backgammon::rollDie(rng);
    backgammon::makeDice(d1, d2, remainingDice, remainingCount);
    phase = Phase::Move;
  }
  if (remainingCount <= 0) {
    finishTurn();
    return;
  }

  const uint32_t start = cp_millis();
  const uint32_t budget = difficulty == backgammon::Difficulty::Hard ? 1400u : 0u;
  AiProgress progress{start, start, budget};
  const backgammon::AiObserver observer{&progress, &pollAi};
  backgammon::AiChoice choice;
  const bool moved = backgammon::chooseMove(board, backgammon::Player::Black, remainingDice, remainingCount, difficulty,
                                            rng, workspace, observer, choice);
  if (moved && choice.hasMove) {
    char message[96];
    std::snprintf(message, sizeof(message), "AI %s move, used %u dice, eval %d", backgammon::difficultyName(difficulty),
                  static_cast<unsigned>(choice.usedDice), choice.score);
    cpapp::logDebug("BACKGAMMON", message);
    if (choice.plan.count > 0) {
      aiPlan = choice.plan;
      aiStepIndex = 0;
      aiAnimating = true;
      aiNextStepMs = cp_millis() + kAiStepDelayMs;
      saveState();
      requestUpdate();
      return;
    }
    board = choice.board;
    if (backgammon::hasWon(board, backgammon::Player::Black)) {
      finishGame(backgammon::Player::Black);
      return;
    }
  }
  finishTurn();
}

void BackgammonApp::stepAiAnimation() {
  if (!aiAnimating) return;
  if (aiStepIndex >= aiPlan.count) {
    aiAnimating = false;
    if (backgammon::hasWon(board, backgammon::Player::Black)) {
      finishGame(backgammon::Player::Black);
    } else {
      finishTurn();
    }
    return;
  }
  const backgammon::Move move = aiPlan.moves[aiStepIndex++];
  backgammon::applyMove(board, backgammon::Player::Black, move);
  consumeRemainingDie(move.die);
  aiNextStepMs = cp_millis() + kAiStepDelayMs;
  saveState();
  requestUpdate();
}

void BackgammonApp::openSettings() {
  screen = Screen::Settings;
  selectedSource = backgammon::kNoSelection;
  mergedPlanCount = 0;
  requestUpdate();
}

void BackgammonApp::closeSettings() {
  screen = Screen::Game;
  applyOpponentMode();
  requestUpdate();
}

void BackgammonApp::applyOpponentMode() {
  if (gameOver) return;
  if (isAiTurn()) {
    if (!aiThinking && !aiAnimating) {
      selectedSource = backgammon::kNoSelection;
      mergedPlanCount = 0;
      allowedCount = 0;
      passPending = false;
      aiThinking = true;
    }
    return;
  }
  aiThinking = false;
  aiAnimating = false;
  if (phase == Phase::Roll) {
    startRoll();
    return;
  }
  if (phase == Phase::Move) {
    selectedSource = backgammon::kNoSelection;
    mergedPlanCount = 0;
    refreshAllowedMoves();
    if (allowedCount == 0) {
      passPending = true;
      passDeadlineMs = cp_millis() + 700;
    } else {
      passPending = false;
    }
    requestUpdate();
  }
}

void BackgammonApp::saveSettings() const {
  char line[32];
  std::snprintf(line, sizeof(line), "%d %d %d\n", kSettingsVersion, static_cast<int>(difficulty),
                static_cast<int>(opponent));
  if (!writeFileText(kSettingsPath, line)) cpapp::logError("BACKGAMMON", "Could not save settings");
}

void BackgammonApp::loadSettings() {
  std::string saved;
  if (!readFileText(kSettingsPath, 32, saved) || saved.empty()) return;
  int version = 0;
  int storedDifficulty = static_cast<int>(backgammon::Difficulty::Normal);
  int storedOpponent = static_cast<int>(Opponent::Ai);
  if (std::sscanf(saved.c_str(), "%d %d", &version, &storedDifficulty) < 2) return;
  if (version == 1) {
    if (storedDifficulty < 0 || storedDifficulty >= backgammon::kDifficultyCount) return;
    difficulty = static_cast<backgammon::Difficulty>(storedDifficulty);
    opponent = Opponent::Ai;
    return;
  }
  if (version != kSettingsVersion) return;
  if (std::sscanf(saved.c_str(), "%d %d %d", &version, &storedDifficulty, &storedOpponent) < 3) return;
  if (storedDifficulty < 0 || storedDifficulty >= backgammon::kDifficultyCount) return;
  if (storedOpponent < static_cast<int>(Opponent::Ai) || storedOpponent > static_cast<int>(Opponent::TwoPlayer)) return;
  difficulty = static_cast<backgammon::Difficulty>(storedDifficulty);
  opponent = static_cast<Opponent>(storedOpponent);
}

void BackgammonApp::saveState() const {
  const cp_file_t file = cp_storage_open_path(kSavePath, CP_STORAGE_WRITE);
  if (file == CP_FILE_INVALID) {
    cpapp::logError("BACKGAMMON", "Could not open save for write");
    return;
  }
  char line[160];
  std::snprintf(line, sizeof(line), "%d\n", kSaveVersion);
  writeChunk(file, line);
  std::snprintf(line, sizeof(line), "%d %d\n", score[0], score[1]);
  writeChunk(file, line);

  int pos = 0;
  for (int i = 0; i < backgammon::kPoints; ++i) {
    const int remaining = static_cast<int>(sizeof(line)) - pos;
    const int written = std::snprintf(line + pos, static_cast<size_t>(remaining), "%d%s",
                                      static_cast<int>(board.points[i]), i + 1 == backgammon::kPoints ? "\n" : " ");
    if (written <= 0 || written >= remaining) break;
    pos += written;
  }
  writeChunk(file, line);
  std::snprintf(line, sizeof(line), "%d %d %d %d\n", board.bar[0], board.bar[1], board.off[0], board.off[1]);
  writeChunk(file, line);
  std::snprintf(line, sizeof(line), "%d %d %d %d %d %d %d %d\n", static_cast<int>(turn), phase == Phase::Roll ? 0 : 1,
                remainingCount, static_cast<int>(remainingDice[0]), static_cast<int>(remainingDice[1]),
                static_cast<int>(remainingDice[2]), static_cast<int>(remainingDice[3]), 0);
  writeChunk(file, line);
  std::snprintf(line, sizeof(line), "%d %d\n", gameOver ? 1 : 0, winner);
  writeChunk(file, line);
  cp_storage_close(file);
}

bool BackgammonApp::loadState() {
  std::string saved;
  if (!readFileText(kSavePath, 640, saved) || saved.empty()) return false;

  char* cursor = saved.data();
  const auto nextLine = [&cursor]() -> char* {
    if (cursor == nullptr || *cursor == '\0') return nullptr;
    char* start = cursor;
    while (*cursor != '\0' && *cursor != '\n') ++cursor;
    if (*cursor == '\n') *cursor++ = '\0';
    return start;
  };

  const char* versionLine = nextLine();
  if (versionLine == nullptr || std::atoi(versionLine) != kSaveVersion) return false;

  int newScore[2] = {0, 0};
  const char* scoreLine = nextLine();
  if (scoreLine == nullptr || std::sscanf(scoreLine, "%d %d", &newScore[0], &newScore[1]) != 2) return false;
  if (newScore[0] < 0 || newScore[1] < 0 || newScore[0] > 9999 || newScore[1] > 9999) return false;

  const char* pointsLine = nextLine();
  if (pointsLine == nullptr) return false;
  backgammon::Board restored{};
  {
    const char* p = pointsLine;
    for (int i = 0; i < backgammon::kPoints; ++i) {
      char* end = nullptr;
      const long value = std::strtol(p, &end, 10);
      if (end == p || value < -15 || value > 15) return false;
      restored.points[i] = static_cast<int8_t>(value);
      p = end;
    }
  }

  const char* piecesLine = nextLine();
  if (piecesLine == nullptr) return false;
  int barW = 0, barB = 0, offW = 0, offB = 0;
  if (std::sscanf(piecesLine, "%d %d %d %d", &barW, &barB, &offW, &offB) != 4) return false;
  if (barW < 0 || barW > 15 || barB < 0 || barB > 15 || offW < 0 || offW > 15 || offB < 0 || offB > 15) return false;
  restored.bar[0] = static_cast<uint8_t>(barW);
  restored.bar[1] = static_cast<uint8_t>(barB);
  restored.off[0] = static_cast<uint8_t>(offW);
  restored.off[1] = static_cast<uint8_t>(offB);

  // Validate 15 checkers per side before committing.
  int white = barW + offW;
  int black = barB + offB;
  for (int i = 0; i < backgammon::kPoints; ++i) {
    if (restored.points[i] > 0) white += restored.points[i];
    if (restored.points[i] < 0) black -= restored.points[i];
  }
  if (white != 15 || black != 15) return false;

  const char* turnLine = nextLine();
  const char* overLine = nextLine();
  if (turnLine == nullptr || overLine == nullptr) return false;
  int storedTurn = 0, storedPhase = 0, storedCount = 0;
  int storedDice[4] = {0, 0, 0, 0};
  int dummy = 0;
  if (std::sscanf(turnLine, "%d %d %d %d %d %d %d %d", &storedTurn, &storedPhase, &storedCount, &storedDice[0],
                  &storedDice[1], &storedDice[2], &storedDice[3], &dummy) < 7)
    return false;
  if (storedTurn < 0 || storedTurn > 1 || storedPhase < 0 || storedPhase > 1 || storedCount < 0 || storedCount > 4)
    return false;
  for (int i = 0; i < storedCount; ++i) {
    if (storedDice[i] < 1 || storedDice[i] > 6) return false;
  }
  if (storedCount == 0 && storedPhase == 1) storedPhase = 0;

  int storedOver = 0, storedWinner = -1;
  if (std::sscanf(overLine, "%d %d", &storedOver, &storedWinner) < 2) return false;
  if (storedOver < 0 || storedOver > 1 || storedWinner < -1 || storedWinner > 1) return false;
  if (storedOver != 0 && storedWinner < 0) return false;

  // Commit only after the whole file has validated.
  board = restored;
  score[0] = newScore[0];
  score[1] = newScore[1];
  turn = static_cast<backgammon::Player>(storedTurn);
  phase = storedPhase == 0 ? Phase::Roll : Phase::Move;
  remainingCount = storedCount;
  for (int i = 0; i < 4; ++i) remainingDice[i] = i < storedCount ? static_cast<uint8_t>(storedDice[i]) : 0;
  gameOver = storedOver != 0;
  winner = storedWinner;
  selectedSource = backgammon::kNoSelection;
  allowedCount = 0;
  mergedPlanCount = 0;
  maxUsableDice = 0;
  aiThinking = false;
  aiAnimating = false;
  aiPlan.from = backgammon::kNoSelection;
  aiPlan.to = backgammon::kNoSelection;
  aiPlan.count = 0;
  aiStepIndex = 0;
  passPending = false;
  screen = Screen::Game;
  return true;
}

void BackgammonApp::handleInput(const cpapp::InputState& input) {
  if (screen == Screen::Settings) {
    routeSettings(input);
    return;
  }
  if (input.wasReleased(CP_BUTTON_BACK)) {
    saveState();
    cp_request_exit(0);
    return;
  }
  if (aiThinking || aiAnimating) return;
  if (input.wasTapped()) routeGame(input);
}

void BackgammonApp::routeGame(const cpapp::InputState& input) {
  if (!surfaceRevealed()) return;
  const Geometry g = geometry();
  int x = 0;
  int y = 0;
  if (!mapTouch(input.touchX, input.touchY, x, y)) return;

  if (inRect(g.back, x, y)) {
    saveState();
    cp_request_exit(0);
    return;
  }
  if (inRect(g.settings, x, y)) {
    openSettings();
    return;
  }
  if (inRect(g.status, x, y)) {
    if (gameOver) startNewGame(true);
    return;
  }
  if (passPending || gameOver || isAiTurn() || phase != Phase::Move) return;
  handleBoardTap(x, y);
}

void BackgammonApp::handleBoardTap(int x, int y) {
  const Geometry g = geometry();
  if (inBar(g, x, y)) {
    if (selectedSource != backgammon::kNoSelection && tryMove(selectedSource, backgammon::kOffTarget)) return;
    if (board.bar[static_cast<int>(turn)] > 0 && canSelectSource(backgammon::kBarSource)) {
      selectSource(backgammon::kBarSource);
    } else {
      selectedSource = backgammon::kNoSelection;
      requestUpdate();
    }
    return;
  }
  const int point = pointAt(g, x, y);
  if (point < 0) {
    selectedSource = backgammon::kNoSelection;
    requestUpdate();
    return;
  }
  if (selectedSource != backgammon::kNoSelection && tryMove(selectedSource, point)) return;
  if (backgammon::checkerCount(board, point, turn) > 0 && canSelectSource(point)) {
    selectSource(point);
  } else {
    selectedSource = backgammon::kNoSelection;
    requestUpdate();
  }
}

void BackgammonApp::routeSettings(const cpapp::InputState& input) {
  if (input.wasReleased(CP_BUTTON_BACK)) {
    closeSettings();
    return;
  }
  if (!input.wasTapped() || !surfaceRevealed()) return;

  const Geometry g = geometry();
  int x = 0;
  int y = 0;
  if (!mapTouch(input.touchX, input.touchY, x, y)) return;
  if (inRect(g.back, x, y) || inRect(g.settings, x, y)) {
    closeSettings();
    return;
  }
  for (int row = 0; row < 4; ++row) {
    if (!inRect(settingsRowRect(g, row), x, y)) continue;
    if (row == 0) {
      difficulty = backgammon::nextDifficulty(difficulty);
      saveSettings();
      requestUpdate();
    } else if (row == 1) {
      opponent = opponent == Opponent::Ai ? Opponent::TwoPlayer : Opponent::Ai;
      saveSettings();
      requestUpdate();
    } else if (row == 2) {
      startNewGame(true);
    } else if (row == 3) {
      resetScore();
    }
    return;
  }
}

int BackgammonApp::textWidth(const char* text, const fui::FontId font) const {
  fui::TextStyle style;
  style.font = font;
  style.color = fui::Color::Black;
  return target.measureText(font, text, style).width;
}

void BackgammonApp::drawCentered(const Rect& rect, const char* text, const fui::FontId font, const bool black) const {
  const int width = textWidth(text, font);
  const int x = rect.x + (rect.width - width) / 2;
  toybox::drawCapsCentered(target, font, fontFor(font), x, rect.y, rect.height, text, black);
}

void BackgammonApp::drawLeftCentered(const Rect& rect, const int x, const char* text, const fui::FontId font,
                                     const bool black) const {
  toybox::drawCapsCentered(target, font, fontFor(font), x, rect.y, rect.height, text, black);
}

void BackgammonApp::drawDisc(const int cx, const int cy, const int radius, const bool black) {
  const Rect outer = fui::makeRect(cx - radius, cy - radius, radius * 2, radius * 2);
  const int innerRadius = (radius + 1) / 2;
  const Rect inner = fui::makeRect(cx - innerRadius, cy - innerRadius, innerRadius * 2, innerRadius * 2);
  if (black) {
    target.fill(outer, fui::Paint::solid(fui::Color::Black), static_cast<uint8_t>(radius));
    target.stroke(inner, fui::Paint::solid(fui::Color::White), 1, static_cast<uint8_t>(innerRadius));
  } else {
    target.fill(outer, fui::Paint::solid(fui::Color::White), static_cast<uint8_t>(radius));
    target.stroke(outer, fui::Paint::solid(fui::Color::Black), 4, static_cast<uint8_t>(radius));
    target.stroke(inner, fui::Paint::solid(fui::Color::Black), 1, static_cast<uint8_t>(innerRadius));
  }
}

void BackgammonApp::drawPoint(const Geometry& g, const int point) {
  int colX = 0;
  bool top = false;
  pointColumn(g, point, colX, top);
  const int baseY = top ? g.topY : g.bottomY;
  const int tipY = top ? g.midY - kTipGap : g.midY + kTipGap;
  const int baseW = (g.colW * 3) / 5;
  const int margin = (g.colW - baseW) / 2;
  const int left = colX + margin;
  const int right = colX + g.colW - margin;
  const int apex = colX + g.colW / 2;
  const bool filled = (((point >= 12 ? point - 12 : 11 - point) & 1) == 0);
  const fui::Paint border = fui::Paint::dither(fui::Color::DarkGray);
  if (filled) {
    target.triangle(fui::Point{static_cast<int16_t>(left), static_cast<int16_t>(baseY)},
                    fui::Point{static_cast<int16_t>(right), static_cast<int16_t>(baseY)},
                    fui::Point{static_cast<int16_t>(apex), static_cast<int16_t>(tipY)},
                    fui::Paint::dither(fui::Color::LightGray));
  }
  target.line(fui::Point{static_cast<int16_t>(left), static_cast<int16_t>(baseY)},
              fui::Point{static_cast<int16_t>(apex), static_cast<int16_t>(tipY)}, 2, border);
  target.line(fui::Point{static_cast<int16_t>(right), static_cast<int16_t>(baseY)},
              fui::Point{static_cast<int16_t>(apex), static_cast<int16_t>(tipY)}, 2, border);
  target.line(fui::Point{static_cast<int16_t>(left), static_cast<int16_t>(baseY)},
              fui::Point{static_cast<int16_t>(right), static_cast<int16_t>(baseY)}, 2, border);
}

void BackgammonApp::drawPointCheckers(const Geometry& g, const int point) {
  const int white = backgammon::checkerCount(board, point, backgammon::Player::White);
  const int black = backgammon::checkerCount(board, point, backgammon::Player::Black);
  const int count = white > 0 ? white : black;
  if (count <= 0) return;
  const bool isBlack = black > 0;
  int colX = 0;
  bool top = false;
  pointColumn(g, point, colX, top);
  const int cx = colX + g.colW / 2;
  for (int i = 0; i < count; ++i) {
    const int cy = pointCheckerCenterY(g, top, i, count);
    drawDisc(cx, cy, kCheckerRadius, isBlack);
  }
}

void BackgammonApp::drawBarCheckers(const Geometry& g) {
  const int cx = g.barX + g.barW / 2;
  const int radius = kCheckerRadius - 2;
  const int halfSpan = (g.bottomY - g.topY) / 2 - 3 * radius;
  for (int side = 0; side < 2; ++side) {
    const int count = board.bar[side];
    if (count <= 0) continue;
    const bool black = side == static_cast<int>(backgammon::Player::Black);
    const int outer = black ? g.topY + 2 : g.bottomY - 2;
    const int firstCenter = black ? outer + radius : outer - radius;
    int spacing = radius * 2 - 4;
    if (count > 1) {
      const int fit = halfSpan / (count - 1);
      if (spacing > fit) spacing = fit;
      if (spacing < 5) spacing = 5;
    }
    for (int i = 0; i < count; ++i) {
      const int cy = black ? firstCenter + i * spacing : firstCenter - i * spacing;
      drawDisc(cx, cy, radius, black);
    }
  }
}

void BackgammonApp::drawBoardDice(const Geometry& g) {
  if (phase != Phase::Move || remainingCount <= 0) return;
  const int dieSize = 30;
  const int dieGap = 8;
  const int leftCenter = (g.leftX + g.barX) / 2;
  const int rightCenter = (g.rightX + g.leftX + 12 * g.colW) / 2;
  const int centerX = turn == backgammon::Player::White ? rightCenter : leftCenter;
  const int totalW = remainingCount * dieSize + (remainingCount - 1) * dieGap;
  int x = centerX - totalW / 2;
  const int y = g.midY - dieSize / 2;
  for (int i = 0; i < remainingCount; ++i) {
    drawDie(fui::makeRect(x, y, dieSize, dieSize), remainingDice[i]);
    x += dieSize + dieGap;
  }
}

void BackgammonApp::drawSelection(const Geometry& g) {
  if (selectedSource == backgammon::kNoSelection) return;

  if (selectedSource == backgammon::kBarSource) {
    target.stroke(fui::makeRect(g.barX + 1, g.topY + 1, g.barW - 2, g.bottomY - g.topY - 2),
                  fui::Paint::solid(fui::Color::Black), 3, 5);
  } else {
    int colX = 0;
    bool top = false;
    pointColumn(g, selectedSource, colX, top);
    const int y = top ? g.topY + 2 : g.midY + kTipGap + 2;
    const int bottom = top ? g.midY - kTipGap - 2 : g.bottomY - 2;
    target.stroke(fui::makeRect(colX + 2, y, g.colW - 4, bottom - y), fui::Paint::solid(fui::Color::Black), 3, 8);
  }

  int drawnTargets[backgammon::kPoints + 1] = {};
  int drawnCount = 0;
  const auto drawDotAt = [&](const int cx, const int cy) {
    const int dotRadius = 7;
    const int haloRadius = dotRadius + 3;
    target.fill(fui::makeRect(cx - haloRadius, cy - haloRadius, haloRadius * 2, haloRadius * 2),
                fui::Paint::solid(fui::Color::White), static_cast<uint8_t>(haloRadius));
    target.fill(fui::makeRect(cx - dotRadius, cy - dotRadius, dotRadius * 2, dotRadius * 2),
                fui::Paint::solid(fui::Color::Black), static_cast<uint8_t>(dotRadius));
  };
  const auto drawTargetDot = [&](const int targetPoint) {
    if (targetPoint != backgammon::kOffTarget && (targetPoint < 0 || targetPoint >= backgammon::kPoints)) return;
    for (int i = 0; i < drawnCount; ++i) {
      if (drawnTargets[i] == targetPoint) return;
    }
    drawnTargets[drawnCount++] = targetPoint;
    if (targetPoint == backgammon::kOffTarget) {
      drawDotAt(g.barX + g.barW / 2, g.midY);
      return;
    }
    int colX = 0;
    bool top = false;
    pointColumn(g, targetPoint, colX, top);
    const int cx = colX + g.colW / 2;
    const int ownCount = backgammon::checkerCount(board, targetPoint, turn);
    const int cy = pointCheckerCenterY(g, top, ownCount, ownCount > 0 ? ownCount : 1);
    drawDotAt(cx, cy);
  };
  for (int i = 0; i < allowedCount; ++i) {
    const backgammon::Move& move = allowedMoves[i];
    if (move.from == selectedSource) drawTargetDot(move.to);
  }
  for (int i = 0; i < mergedPlanCount; ++i) {
    const backgammon::MovePlan& plan = mergedPlans[i];
    if (plan.from == selectedSource) drawTargetDot(plan.to);
  }
}

void BackgammonApp::drawDie(const Rect& rect, const int value) {
  target.fill(rect, fui::Paint::solid(fui::Color::White), 5);
  target.stroke(rect, fui::Paint::solid(fui::Color::Black), 2, 5);
  const int left = rect.x + 8;
  const int centerX = rect.x + rect.width / 2;
  const int right = rect.right() - 8;
  const int top = rect.y + 8;
  const int centerY = rect.y + rect.height / 2;
  const int bottom = rect.bottom() - 8;
  const auto pip = [&](const int cx, const int cy) {
    target.fill(fui::makeRect(cx - 2, cy - 2, 5, 5), fui::Paint::solid(fui::Color::Black), 2);
  };
  switch (value) {
    case 1:
      pip(centerX, centerY);
      break;
    case 2:
      pip(left, top);
      pip(right, bottom);
      break;
    case 3:
      pip(left, top);
      pip(centerX, centerY);
      pip(right, bottom);
      break;
    case 4:
      pip(left, top);
      pip(right, top);
      pip(left, bottom);
      pip(right, bottom);
      break;
    case 5:
      pip(left, top);
      pip(right, top);
      pip(centerX, centerY);
      pip(left, bottom);
      pip(right, bottom);
      break;
    case 6:
      pip(left, top);
      pip(right, top);
      pip(left, centerY);
      pip(right, centerY);
      pip(left, bottom);
      pip(right, bottom);
      break;
    default:
      break;
  }
}

void BackgammonApp::drawBackArrow(const Rect& box) const {
  const int cx = box.x + box.width / 2;
  const int cy = box.y + box.height / 2;
  const int left = box.x + 2;
  const int right = box.right() - 1;
  const int head = 7;
  const fui::Paint ink = fui::Paint::solid(fui::Color::Black);
  target.line(fui::Point{static_cast<int16_t>(left), static_cast<int16_t>(cy)},
              fui::Point{static_cast<int16_t>(right), static_cast<int16_t>(cy)}, 3, ink);
  target.line(fui::Point{static_cast<int16_t>(left), static_cast<int16_t>(cy)},
              fui::Point{static_cast<int16_t>(left + head), static_cast<int16_t>(cy - head)}, 3, ink);
  target.line(fui::Point{static_cast<int16_t>(left), static_cast<int16_t>(cy)},
              fui::Point{static_cast<int16_t>(left + head), static_cast<int16_t>(cy + head)}, 3, ink);
}

void BackgammonApp::drawDiceAndStatus(const Geometry& g) {
  const char* message = "YOUR MOVE";
  if (gameOver) {
    if (opponent == Opponent::TwoPlayer) {
      message =
          winner == static_cast<int>(backgammon::Player::White) ? "WHITE WINS - PLAY AGAIN" : "BLACK WINS - PLAY AGAIN";
    } else {
      message = winner == static_cast<int>(backgammon::Player::White) ? "YOU WIN - PLAY AGAIN" : "AI WINS - PLAY AGAIN";
    }
  } else if (aiAnimating) {
    message = "AI MOVE";
  } else if (aiThinking || isAiTurn()) {
    message = "AI THINKING";
  } else if (passPending) {
    message = "NO MOVES";
  } else if (phase == Phase::Move && selectedSource != backgammon::kNoSelection) {
    message = "TAP DESTINATION";
  } else if (opponent == Opponent::TwoPlayer) {
    message = turn == backgammon::Player::White ? "WHITE TURN" : "BLACK TURN";
  }
  drawCentered(g.status, message, fui::FONT_SLOT_BODY, true);
}

void BackgammonApp::drawBottomBar(const Geometry& g, const bool settingsScreen) {
  target.fill(fui::makeRect(16, g.barTop, g.width - 32, 3), fui::Paint::solid(fui::Color::Black));
  const int iconY = g.barTop + (kBarHeight - kIconSize) / 2;
  const Rect backBox = fui::makeRect(g.back.x + (g.back.width - kIconSize) / 2, iconY, kIconSize, kIconSize);
  drawBackArrow(backBox);
  char scoreText[48];
  if (opponent == Opponent::TwoPlayer) {
    std::snprintf(scoreText, sizeof(scoreText), "WHITE %d - %d BLACK", score[0], score[1]);
  } else {
    std::snprintf(scoreText, sizeof(scoreText), "YOU %d - %d AI", score[0], score[1]);
  }
  drawCentered(g.score, scoreText, fui::FONT_SLOT_BODY, true);
  if (settingsScreen) {
    drawCentered(g.status, "CHOOSE AN OPTION", fui::FONT_SLOT_BODY, true);
  } else {
    drawDiceAndStatus(g);
  }
  const Rect gearBox = fui::makeRect(g.settings.x + (g.settings.width - kIconSize) / 2, iconY, kIconSize, kIconSize);
  toybox::gear(target, gearBox, true);
}

void BackgammonApp::drawBoard(const Geometry& g) {
  target.stroke(fui::makeRect(g.boardX, g.boardY, g.boardW, g.boardH), fui::Paint::solid(fui::Color::Black), 3, 6);
  target.stroke(fui::makeRect(g.boardX + 5, g.boardY + 5, g.boardW - 10, g.boardH - 10),
                fui::Paint::dither(fui::Color::DarkGray), 1, 4);

  const Rect barRect = fui::makeRect(g.barX, g.topY, g.barW, g.bottomY - g.topY);
  target.fill(barRect, fui::Paint::dither(fui::Color::LightGray), 3);
  target.stroke(barRect, fui::Paint::dither(fui::Color::DarkGray), 2, 3);

  for (int point = 0; point < backgammon::kPoints; ++point) drawPoint(g, point);
  for (int point = 0; point < backgammon::kPoints; ++point) drawPointCheckers(g, point);
  drawBarCheckers(g);
  drawBoardDice(g);
  drawSelection(g);
}

void BackgammonApp::drawSettings() {
  const Geometry g = geometry();
  target.fill(fui::makeRect(0, 0, g.width, g.height), fui::Paint::solid(fui::Color::White));

  const Rect titleRect = fui::makeRect(0, 34, g.width, 50);
  drawCentered(titleRect, "SETTINGS", fui::FONT_SLOT_TITLE, true);

  const char* labels[4] = {"DIFFICULTY", "OPPONENT", "NEW GAME", "RESET SCORE"};
  char difficultyText[24];
  std::snprintf(difficultyText, sizeof(difficultyText), "< %s >", backgammon::difficultyName(difficulty));
  char opponentText[24];
  std::snprintf(opponentText, sizeof(opponentText), "< %s >", opponent == Opponent::Ai ? "VS AI" : "2 PLAYERS");
  char scoreText[24];
  std::snprintf(scoreText, sizeof(scoreText), "%d - %d", score[0], score[1]);
  const char* values[4] = {difficultyText, opponentText, "START", scoreText};

  for (int row = 0; row < 4; ++row) {
    const Rect rect = settingsRowRect(g, row);
    target.fill(rect, fui::Paint::solid(fui::Color::White), 12);
    target.stroke(rect, fui::Paint::solid(fui::Color::Black), 2, 12);
    drawLeftCentered(rect, rect.x + 20, labels[row], fui::FONT_SLOT_BODY, true);
    const int valueWidth = textWidth(values[row], fui::FONT_SLOT_BODY);
    const int valueX = rect.right() - 20 - valueWidth;
    drawLeftCentered(rect, valueX, values[row], fui::FONT_SLOT_BODY, true);
  }

  const Rect hintRect = fui::makeRect(0, 374, g.width, 24);
  drawCentered(hintRect, "TAP A ROW TO CHANGE IT", fui::FONT_SLOT_SMALL, true);

  drawBottomBar(g, true);
  surfaceGate.noteBuilt(surfaceMeaning());
  cpapp::present(CP_REFRESH_FAST);
}

void BackgammonApp::renderGame() {
  const Geometry g = geometry();
  target.fill(fui::makeRect(0, 0, g.width, g.height), fui::Paint::solid(fui::Color::White));
  drawBoard(g);
  drawBottomBar(g, false);
  surfaceGate.noteBuilt(surfaceMeaning());
  cpapp::present(CP_REFRESH_FAST);
}

void BackgammonApp::render() {
  if (screen == Screen::Settings) {
    drawSettings();
    return;
  }
  renderGame();
}

uint32_t BackgammonApp::surfaceMeaning() const {
  uint32_t meaning = paintclock::mixMeaning(paintclock::kMeaningSeed, static_cast<uint32_t>(screen));
  meaning = paintclock::mixMeaning(meaning, static_cast<uint32_t>(turn));
  meaning = paintclock::mixMeaning(meaning, static_cast<uint32_t>(phase));
  meaning = paintclock::mixMeaning(meaning, static_cast<uint32_t>(remainingCount));
  for (int i = 0; i < remainingCount; ++i) {
    meaning = paintclock::mixMeaning(meaning, static_cast<uint32_t>(remainingDice[i]));
  }
  meaning = paintclock::mixMeaning(meaning, backgammon::boardHash(board));
  meaning = paintclock::mixMeaning(meaning, static_cast<uint32_t>(score[0]));
  meaning = paintclock::mixMeaning(meaning, static_cast<uint32_t>(score[1]));
  meaning = paintclock::mixMeaning(meaning, gameOver ? 1u : 0u);
  meaning = paintclock::mixMeaning(meaning, static_cast<uint32_t>(winner + 2));
  meaning = paintclock::mixMeaning(meaning, aiThinking ? 1u : 0u);
  meaning = paintclock::mixMeaning(meaning, aiAnimating ? 1u : 0u);
  meaning = paintclock::mixMeaning(meaning, passPending ? 1u : 0u);
  meaning = paintclock::mixMeaning(meaning, static_cast<uint32_t>(selectedSource + 3));
  meaning = paintclock::mixMeaning(meaning, static_cast<uint32_t>(difficulty));
  meaning = paintclock::mixMeaning(meaning, static_cast<uint32_t>(opponent));
  return meaning;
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

  const fui::Orientation orientation =
      width >= height ? fui::Orientation::LandscapeCounterClockwise : fui::Orientation::Portrait;
  fui::DisplayTarget displayTarget(framebuffer, static_cast<int16_t>(width), static_cast<int16_t>(height),
                                   static_cast<int16_t>(stride), orientation);
  const fui::ThemeTokens& theme = toybox::themeTokens();
  displayTarget.setFont(theme.smallText.font, toybox::fonts::kToybox10);
  displayTarget.setFont(theme.bodyText.font, toybox::fonts::kToybox20);
  displayTarget.setFont(theme.titleText.font, toybox::fonts::kToybox30);
  toybox::verifyCutMetrics(toybox::fonts::kToybox10, toybox::kTileCut, "toybox_10");
  toybox::verifyCutMetrics(toybox::fonts::kToybox20, toybox::kUiCut, "toybox_20");
  toybox::verifyCutMetrics(toybox::fonts::kToybox30, toybox::kDisplayCut, "toybox_30");

  BackgammonApp* app = new (std::nothrow) BackgammonApp(displayTarget);
  if (app == nullptr) {
    cpapp::logError("BACKGAMMON", "Out of memory starting Backgammon");
    cp_request_exit(1);
    return 1;
  }
  const int result = app->run();
  delete app;
  return result;
}
