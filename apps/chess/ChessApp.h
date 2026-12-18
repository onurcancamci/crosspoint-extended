#pragma once

#include <FreeInkUIDisplayTarget.h>
#include <Toybox.h>
#include <ToyboxFonts.h>
#include <ToyboxScreen.h>
#include <ToyboxTheme.h>
#include <crosspoint_apps/cp_app.h>
#include <crosspoint_apps/cp_app_support.h>

#include "ChessCore.h"
#include "ChessEngine.h"
#include "ChessScreens.h"

// Chess board screen. Tap a piece, then tap a destination.
//
// Touch only, and that is the device rather than a preference: the X4 Pro has
// two buttons, both side page keys. Board input is ignored while the engine is
// thinking. The gear in the header opens the settings overlay.
//
// Ported from CrossPlay's Chess with the local modes only (engine, pass and
// play, face to face). Nearby multiplayer was removed because this fork has no
// link layer; the rules and UI stay the same. This is the SD-card app version
// over the app SDK framebuffer, fonts and storage ABI.
class ChessApp final {
 public:
  explicit ChessApp(freeink::ui::DisplayTarget& target);
  ~ChessApp();

  int run();

 private:
  using Rect = freeink::ui::Rect;

  // Board placement, derived once and used by both painting and hit-testing so
  // the drawn squares and the tappable squares cannot drift apart.
  struct BoardGeometry {
    int originX;
    int originY;
    int squareSize;
  };
  BoardGeometry boardGeometry() const;

  // Board orientation. Your own pieces always sit at the bottom, so playing
  // Black mirrors the board rather than asking you to read it upside down.
  // Every square-to-screen mapping goes through these two, in both the drawing
  // and the hit test.
  int screenColumnOf(int square) const;
  int screenRowOf(int square) const;

  // Square under a point in logical screen coordinates, or -1 when outside.
  int squareAtPoint(int x, int y) const;
  void drawSquareContents(const BoardGeometry& geometry, int square) const;
  // Material one side has taken, drawn small in a strip.
  void drawCapturedStrip(int y, bool capturedFromBlack) const;
  // The running score sheet, in the band between the captures and the status
  // capsule.
  void drawMoveList(int top, int height) const;

  // --- settings overlay ---------------------------------------------------
  using MenuRow = chessui::MenuRow;
  chessui::SettingsModel settingsModel() const;
  int visibleMenuRows() const { return chessui::visibleRows(settingsModel()); }
  MenuRow menuRowAt(const int visibleIndex) const { return chessui::rowAt(settingsModel(), visibleIndex); }
  Rect gearRect() const;
  void drawSettings();
  void handleInput(const cpapp::InputState& input);
  void routeStartMenu(const cpapp::InputState& input);
  void routeSettings(const cpapp::InputState& input);
  void routeBoard(const cpapp::InputState& input);
  void requestUpdate() { updateRequested = true; }
  void initialize();
  void render();
  void activateMenuRow(MenuRow row);
  // Closes the overlay, starting a new game only if a setting that cannot apply
  // mid-game was changed while it was open.
  void closeSettings();
  bool restartPending() const;

  // Undoes the last full move pair, so a blunder against the engine is not the
  // end of the game.
  void takeBack();
  bool canTakeBack() const;

  void recordMove(const chess::Move& move);
  void applyMove(const chess::Move& move);
  void resetGame();
  // Persisted so leaving the app and coming back resumes the same game. Stored
  // as FEN plus the SAN history, on the SD card next to the reader's own state.
  void saveGame() const;
  bool loadGame();
  // Preferences outlive a game, so they live in their own file.
  void saveSettings() const;
  void loadSettings();

  void refreshLegalMoves();
  void resetRepetition();
  void pushRepetitionKey();
  int currentRepetitionCount() const;
  bool isLegalDestination(int square) const;
  bool tryMove(int from, int to);
  void handleSquareActivated(int square);
  const char* statusText() const;
  const char* resultText() const;
  int statusPillY() const;
  // True when it is the engine's turn, whichever colour it is playing.
  bool engineToMove() const;
  bool vsComputer() const { return opponent == chessui::Opponent::Computer; }
  chessui::StartModel startModel() const;
  void drawStartMenu();
  void refreshContinueDetail();
  void goToMenu();
  // Draws the saved position into the menu's art slot.
  void drawMiniBoard(const Rect& slot) const;
  void activateStartRow(chessui::StartRow row);
  void requestNewGame();
  // Leaving the board: save if solo, then the menu.
  void leaveBoard();

  // Which way up the board is drawn. Against the engine it follows your colour;
  // passing the device to a friend it follows whoever is to move, so the player
  // holding it always has their own pieces nearest them.
  bool whiteAtBottom() const;

  void playEngineMove();

  chess::Position position;
  // ~1KB. A member, not a local: ChessCore.h warns that a MoveList is far too
  // big for an ESP32-C3 stack frame, and activities are heap-allocated.
  chess::MoveList legalMoves;
  // ~33KB of per-ply move lists and transposition table. Allocated only while
  // the activity exists (freed when leaving Chess), never on the stack.
  chess::SearchBuffers searchBuffers;

  // 128 plies is a long game; beyond that the oldest are dropped and
  // historyBase keeps the printed move numbers honest.
  static constexpr int kMaxHistory = 128;
  char history[kMaxHistory][10] = {};
  chess::Move historyMove[kMaxHistory] = {};
  chess::Undo historyUndo[kMaxHistory] = {};
  int historyCount = 0;
  int historyBase = 0;
  // The first ply whose undo data is real. A resumed game restores the SAN list
  // for the move sheet but not historyMove/historyUndo, so take-back stops
  // here rather than unmaking a zero-initialised Move.
  int undoableFrom = 0;

  // 128 covers any window the fifty-move rule allows to exist (it draws at 100
  // halfmoves), so the shift below is a backstop rather than a normal path.
  static constexpr int kRepWindow = 128;
  uint64_t repKeys[kRepWindow] = {};
  int repCount = 0;
  // Why the game ended, when it ended in a draw.
  enum class DrawReason : uint8_t { None, Repetition, FiftyMove };
  DrawReason drawReason = DrawReason::None;

  int selectedSquare = -1;
  bool gameOver = false;
  uint32_t surfaceMeaning() const;
  bool surfaceRevealed() const { return surfaceGate.routable(surfaceMeaning()); }

  bool engineThinking = false;

  // Chess opens here.
  bool showingMenu = true;
  int startIndex = 0;
  bool hasSavedGame = false;
  char continueDetail[24] = {};
  // Settings has two doors -- the menu's row and the board's gear -- and closing
  // it has to return through the one you came in by.
  enum class SettingsFrom : uint8_t { Menu, Board };
  SettingsFrom settingsFrom = SettingsFrom::Board;
  bool showingSettings = false;
  int menuIndex = 0;
  // What the game was actually started with. Opponent and colour cannot change
  // mid-game, so the overlay edits the live setting and compares against these
  // to decide whether leaving needs to start a new game.
  chessui::Opponent startedOpponent = chessui::Opponent::Computer;
  bool startedHumanWhite = true;
  // 0 easy, 1 normal, 2 hard. Maps to search depth/budget in playEngineMove().
  uint8_t level = 1;
  bool humanPlaysWhite = true;
  bool showHints = true;
  chessui::Opponent opponent = chessui::Opponent::Computer;

  toybox::Interactions interactions;
  bool interactionsReady = false;
  paintclock::SurfaceGate surfaceGate;
  freeink::ui::DisplayTarget& target;
  bool updateRequested = true;
};
