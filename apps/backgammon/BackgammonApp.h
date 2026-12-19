#pragma once

#include <FreeInkUIDisplayTarget.h>
#include <Toybox.h>
#include <ToyboxFonts.h>
#include <ToyboxTheme.h>
#include <crosspoint_apps/cp_app.h>
#include <crosspoint_apps/cp_app_support.h>

#include "BackgammonAI.h"
#include "BackgammonCore.h"

namespace fui = freeink::ui;

// Backgammon board screen.
//
// Landscape native (800x480) with no header: the board fills the page above a
// single bottom line carrying a back arrow, the match score, status and a
// settings gear. Only the active player's dice are shown in the middle gap on
// their own half of the board. Touch selects a source point (or the bar), shows
// destination dots for legal single and merged multi-die moves, then applies
// the tap; bearing off uses a dot on the middle bar. Rolls are automatic and
// the AI's moves are animated one die at a time. Settings also offer a local
// two-player mode where both sides are played by people. State is saved after
// every roll, move and turn change under /.crosspoint/apps/backgammon/.
class BackgammonApp final {
 public:
  explicit BackgammonApp(freeink::ui::DisplayTarget& target);
  ~BackgammonApp() = default;

  int run();

 private:
  using Rect = fui::Rect;

  enum class Screen : uint8_t { Game, Settings };
  enum class Phase : uint8_t { Roll, Move };
  enum class Opponent : uint8_t { Ai = 0, TwoPlayer = 1 };

  struct Geometry {
    int width = 0;
    int height = 0;
    int barTop = 0;
    int barBottom = 0;
    Rect back{};
    Rect score{};
    Rect status{};
    Rect settings{};
    int boardX = 0;
    int boardY = 0;
    int boardW = 0;
    int boardH = 0;
    int topY = 0;
    int bottomY = 0;
    int midY = 0;
    int leftX = 0;
    int rightX = 0;
    int barX = 0;
    int barW = 0;
    int colW = 0;
  };

  void initialize();
  void requestUpdate() { updateRequested = true; }

  Geometry geometry() const;
  Rect settingsRowRect(const Geometry& g, int row) const;
  bool inRect(const Rect& rect, int x, int y) const;
  bool mapTouch(int rawX, int rawY, int& x, int& y) const;
  int pointAt(const Geometry& g, int x, int y) const;
  bool inBar(const Geometry& g, int x, int y) const;
  void pointColumn(const Geometry& g, int point, int& colX, bool& top) const;
  int pointCheckerCenterY(const Geometry& g, bool top, int index, int count) const;

  void handleInput(const cpapp::InputState& input);
  void routeGame(const cpapp::InputState& input);
  void routeSettings(const cpapp::InputState& input);
  void handleBoardTap(int x, int y);
  void openSettings();
  void closeSettings();

  void startRoll();
  void refreshAllowedMoves();
  void refreshMergedPlans();
  void consumeRemainingDie(uint8_t value);
  void finishHumanMove();
  bool canSelectSource(int source) const;
  bool tryMove(int from, int to);
  void selectSource(int source);
  void finishTurn();
  void finishGame(backgammon::Player winner);
  void playAiTurn();
  void stepAiAnimation();
  void startNewGame(bool keepScore);
  void resetScore();

  void saveState() const;
  bool loadState();
  void saveSettings() const;
  void loadSettings();
  void applyOpponentMode();

  void render();
  void renderGame();
  void renderSettings();
  void drawBoard(const Geometry& g);
  void drawPoint(const Geometry& g, int point);
  void drawPointCheckers(const Geometry& g, int point);
  void drawBarCheckers(const Geometry& g);
  void drawBoardDice(const Geometry& g);
  void drawSelection(const Geometry& g);
  void drawBottomBar(const Geometry& g, bool settingsScreen);
  void drawDiceAndStatus(const Geometry& g);
  void drawDie(const Rect& rect, int value);
  void drawDisc(int cx, int cy, int radius, bool black);
  void drawBackArrow(const Rect& box) const;
  void drawSettings();

  int textWidth(const char* text, fui::FontId font) const;
  void drawCentered(const Rect& rect, const char* text, fui::FontId font, bool black) const;
  void drawLeftCentered(const Rect& rect, int x, const char* text, fui::FontId font, bool black) const;
  bool isAiTurn() const { return opponent == Opponent::Ai && turn == backgammon::Player::Black; }
  uint32_t surfaceMeaning() const;
  bool surfaceRevealed() const { return surfaceGate.routable(surfaceMeaning()); }

  freeink::ui::DisplayTarget& target;
  backgammon::AiWorkspace workspace;

  backgammon::Board board{};
  backgammon::Player turn = backgammon::Player::White;
  Phase phase = Phase::Roll;
  Screen screen = Screen::Game;
  backgammon::Difficulty difficulty = backgammon::Difficulty::Normal;
  Opponent opponent = Opponent::Ai;
  int score[backgammon::kPlayerCount] = {0, 0};

  uint8_t remainingDice[4] = {};
  int remainingCount = 0;
  int maxUsableDice = 0;
  backgammon::Move allowedMoves[backgammon::kMaxFirstMoves];
  int allowedCount = 0;
  backgammon::MovePlan mergedPlans[32];
  int mergedPlanCount = 0;
  int selectedSource = backgammon::kNoSelection;
  bool gameOver = false;
  int winner = -1;  // 0 White, 1 Black
  bool aiThinking = false;
  bool aiAnimating = false;
  backgammon::MovePlan aiPlan{};
  int aiStepIndex = 0;
  uint32_t aiNextStepMs = 0;
  bool passPending = false;
  uint32_t passDeadlineMs = 0;
  uint32_t rng = 1;
  int hostScreenWidth = 0;
  int hostScreenHeight = 0;

  paintclock::SurfaceGate surfaceGate;
  bool updateRequested = true;
};
