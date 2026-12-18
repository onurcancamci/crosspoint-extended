#pragma once

// Sudoku as a standalone SD-card app. The thin layer: display target, storage,
// input snapshot and shelf.
//
// A solitaire, so there is no link layer: the rules live in SudokuCore/Game,
// navigation in SudokuFlow, and the screens are freestanding builders. This
// class adapts the former built-in activity to the app SDK framebuffer and
// host ABI, persisting under /.crosspoint/apps/sudoku/.

#include <FreeInkUIDisplayTarget.h>
#include <ToyboxScreen.h>
#include <crosspoint_apps/cp_app.h>
#include <crosspoint_apps/cp_app_support.h>

#include "SudokuFlow.h"
#include "SudokuGame.h"
#include "SudokuScreens.h"

class SudokuApp final {
 public:
  explicit SudokuApp(freeink::ui::DisplayTarget& displayTarget);
  ~SudokuApp() = default;

  int run();

 private:
  void initialize();
  void handleInput(const cpapp::InputState& input);
  void goTo(sudoku::Screen next);
  void beginGame();
  // Abandon an in-flight carve, keeping the saved game. Every route off the
  // board while `generating` is true has to call this.
  void cancelCarve();
  void takeHint();
  void recordResult();
  void loadState();
  void saveState();
  void tickClock();
  void render();
  void requestUpdate() { updateRequested_ = true; }

  // What a tap on the play surface means. See paintclock::SurfaceGate.
  uint32_t surfaceMeaning() const;
  bool surfaceRevealed() const { return surfaceGate_.routable(surfaceMeaning()); }

  sudoku::Screen screen_ = sudoku::Screen::Menu;
  sudoku::Game game_{};
  sudoku::Record record_{};
  // 1.1KB of generator scratch, owned here so the rules need no heap and keep
  // nothing in .bss.
  sudoku::Workspace work_{};

  // What the next puzzle will be, which is not the same as what the open one
  // is: changing the difficulty must not silently rewrite the grid you are
  // halfway through. Whether the two agree is asked of `game.puzzle.level`
  // through sudoku::canResume(); see SudokuGame.h for why that is not a flag.
  sudoku::Level menuLevel_ = sudoku::Level::Easy;
  bool hasGame_ = false;

  // Carving a puzzle takes tens of milliseconds and up to a few hundred at the
  // scarcer levels, so it happens one loop pass AFTER the frame that says so.
  bool generating_ = false;
  bool generateDeferred_ = false;
  sudoku::Level generatingLevel_ = sudoku::Level::Easy;
  uint32_t rng_ = 0;

  // The finger: which cell it is resting on, since when, and whether the hold
  // has already pencilled. Not a mode; there is no mode.
  int holdCell_ = sudoku::kNoCell;
  unsigned long holdSinceMs_ = 0;
  bool holdFired_ = false;

  unsigned long lastTickMs_ = 0;
  // What the status capsule says instead of the count. Cleared by the next
  // thing the player does, so it reads as an answer to a question rather than
  // as a state the board is stuck in.
  const char* notice_ = nullptr;

  int howToPage_ = 0;
  int menuSelected_ = -1;
  bool resultRecorded_ = false;
  bool newBest_ = false;
  uint32_t previousBestMs_ = 0;

  toybox::Interactions interactions_;
  bool interactionsReady_ = false;
  paintclock::SurfaceGate surfaceGate_;
  freeink::ui::DisplayTarget& target_;
  bool updateRequested_ = true;
};
