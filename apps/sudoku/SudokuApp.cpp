#include "SudokuApp.h"

#include <ToyboxFonts.h>
#include <ToyboxTheme.h>
#include <fonts/toybox_10.h>
#include <fonts/toybox_20.h>
#include <fonts/toybox_30.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>

#ifdef SIMULATOR
// The simulator links all bundled apps into one binary, so each app needs unique
// symbol names for its metadata and entry point.
#define cp_app_metadata sim_sudoku_metadata
#define cp_app_entry sim_sudoku_entry
// Namespace-scope const objects have internal linkage in C++; declare the
// renamed metadata extern so SimulatorApps.cpp can reference it.
extern "C" const cp_app_metadata_t sim_sudoku_metadata;
#endif

CP_APP_METADATA("sudoku", "Sudoku", 1, CP_HOST_ABI_VERSION);

namespace sk = sudoku;

namespace {

// App-private state lives below /.crosspoint/apps/<id>/. The legacy built-in
// path /.crosspoint/sudoku.sav is deliberately ignored.
constexpr char kStateDir[] = "/.crosspoint/apps/sudoku";
constexpr char kStatePath[] = "/.crosspoint/apps/sudoku/sudoku.sav";
// Bumped when the layout of the line below changes. An older file is discarded
// rather than misread.
constexpr int kStateVersion = 1;
// Eighteen small integers, then 81 + 81 digits and 81 three-digit hex masks.
constexpr int kStateBytes = 768;

// How long a finger rests on a cell before it pencils. The same 400ms
// Minesweeper uses to plant a flag, deliberately: this is the device's one
// two-gesture idiom and two apps disagreeing about its timing would make it
// feel broken in whichever one the player met second.
constexpr unsigned long kPencilHoldMs = 400;

sk::Level nextLevel(const sk::Level level) {
  return static_cast<sk::Level>((static_cast<int>(level) + 1) % sk::kLevelCount);
}

// Heap-owned parse scratch so the worker task's stack stays small. The whole
// save is validated here and committed to the app's live members only at the
// end, so a truncated file leaves a fresh app rather than half a puzzle.
struct LoadScratch {
  char buffer[kStateBytes + 1];
  char clues[sk::kCells + 1];
  char entries[sk::kCells + 1];
  char marks[sk::kCells * 3 + 1];
  long header[18];
  sk::Puzzle puzzle;
  sk::Grid grid;
  sk::Game restored;
  sk::Record record;
  int savedLevel;
  uint32_t elapsedMs;
  uint8_t hintsUsed;
  uint8_t armed;
  uint8_t hintCell;
  uint8_t hintDigit;
  uint8_t solvedFlag;
  bool savedHasGame;
};

}  // namespace

SudokuApp::SudokuApp(freeink::ui::DisplayTarget& displayTarget) : target_(displayTarget) {}

void SudokuApp::initialize() {
  cp_storage_mkdir(kStateDir);
  screen_ = sk::Screen::Menu;
  menuSelected_ = -1;
  notice_ = nullptr;
  lastTickMs_ = cpapp::millis();
  // The only entropy that differs between two boots, and it enters here and
  // nowhere deeper: the rules take a seed and never reach for a clock, which is
  // what keeps a puzzle reproducible from one.
  rng_ = static_cast<uint32_t>(cpapp::millis()) * 2654435761u + 1u;
  loadState();
  requestUpdate();
}

int SudokuApp::run() {
  initialize();
  while (!cp_exit_requested()) {
    if (updateRequested_) {
      render();
      updateRequested_ = false;
    }
    if (cp_exit_requested()) break;
    const cpapp::InputState input = cpapp::pollInput();
    handleInput(input);
    if (!updateRequested_ && !generating_ && !cp_exit_requested()) cp_delay_ms(20);
  }
  // Stops an in-flight carve from landing after the app has been dismissed,
  // then persists the state the player actually left behind.
  cancelCarve();
  saveState();
  return 0;
}

void SudokuApp::goTo(const sk::Screen next) {
  screen_ = next;
  notice_ = nullptr;
  requestUpdate();
}

void SudokuApp::beginGame() {
  generating_ = true;
  generateDeferred_ = true;
  generatingLevel_ = menuLevel_;
  resultRecorded_ = false;
  newBest_ = false;
  holdCell_ = sk::kNoCell;
  holdFired_ = false;
  goTo(sk::Screen::Board);
}

void SudokuApp::cancelCarve() {
  generating_ = false;
  generateDeferred_ = false;
  // beginGame() cleared this on the way in, so restore what the surviving game
  // actually is. Otherwise cancelling a new puzzle started over a SOLVED one
  // leaves solvedFlag set with resultRecorded false, and the board would record
  // that solve a second time. Unreachable today only because canResume()
  // refuses to re-open a solved game -- one menu row away from being live.
  resultRecorded_ = game_.solvedFlag != 0;
}

void SudokuApp::tickClock() {
  const unsigned long now = cpapp::millis();
  const unsigned long since = now - lastTickMs_;
  lastTickMs_ = now;
  if (screen_ != sk::Screen::Board || generating_ || game_.solvedFlag != 0 || !hasGame_) return;
  // No clock is drawn while solving: a running timer on a panel that takes
  // 300ms to repaint would spend the whole battery telling you what time it is.
  // It is recorded and shown once, at the end.
  game_.elapsedMs += static_cast<uint32_t>(since);
}

void SudokuApp::takeHint() {
  // A digit that disagrees with the answer but clashes with nothing yet is the
  // one thing the board deliberately will not tell you, so it is the first
  // thing the hint checks: any deduction made past a wrong digit is a lie.
  const int wrong = sk::firstWrong(game_);
  if (wrong != sk::kNoCell) {
    game_.hintCell = static_cast<uint8_t>(wrong);
    game_.hintDigit = 0;
    notice_ = "WRONG DIGIT";
    ++game_.hintsUsed;
    requestUpdate();
    return;
  }

  uint8_t board[sk::kCells];
  for (int cell = 0; cell < sk::kCells; ++cell) board[cell] = sk::valueAt(game_, cell);
  const sk::Hint hint = sk::nextHint(board, sk::ceilingFor(sk::Level::Expert));
  if (!hint.found) {
    notice_ = "NOTHING YET";
    requestUpdate();
    return;
  }
  // The cell and the rule, never the digit. Mario picked hints that name what
  // you can solve and what proves it; one that filled the cell in would be a
  // solve button wearing a different label.
  game_.hintCell = static_cast<uint8_t>(hint.cell);
  game_.hintDigit = static_cast<uint8_t>(hint.digit);
  game_.hintTechnique = static_cast<uint8_t>(hint.technique);
  ++game_.hintsUsed;
  notice_ = sk::techniqueName(hint.technique);
  requestUpdate();
}

void SudokuApp::recordResult() {
  if (resultRecorded_) return;
  resultRecorded_ = true;
  const int index = static_cast<int>(game_.puzzle.level);
  previousBestMs_ = record_.bestMs[index];
  sk::recordSolve(record_, game_.puzzle.level, game_.elapsedMs, game_.hintsUsed);
  newBest_ = game_.hintsUsed == 0 && record_.bestMs[index] == game_.elapsedMs && previousBestMs_ != game_.elapsedMs;
  saveState();
}

void SudokuApp::loadState() {
  const cp_file_t file = cp_storage_open_path(kStatePath, CP_STORAGE_READ);
  if (file == CP_FILE_INVALID) return;
  const int32_t fileSize = cp_storage_size(file);
  if (fileSize <= 0 || fileSize > kStateBytes) {
    cp_storage_close(file);
    return;
  }
  std::unique_ptr<LoadScratch> s(new (std::nothrow) LoadScratch());
  if (!s) {
    cp_storage_close(file);
    cpapp::logError("SUDOKU", "OOM loading save");
    return;
  }
  const int32_t read = cp_storage_read(file, s->buffer, static_cast<uint32_t>(fileSize));
  cp_storage_close(file);
  if (read != fileSize) return;
  if (read >= kStateBytes) {
    s->buffer[kStateBytes - 1] = '\0';
  } else {
    s->buffer[read] = '\0';
  }

  // Parsed into locals and committed only at the end: a truncated file leaves a
  // fresh app rather than half a puzzle.
  constexpr int kHeaderCount = 18;
  char* cursor = s->buffer;
  for (int i = 0; i < kHeaderCount; ++i) {
    char* next = nullptr;
    const long value = std::strtol(cursor, &next, 10);
    if (next == cursor) return;
    s->header[i] = value;
    cursor = next;
  }
  if (s->header[0] != kStateVersion) return;

  // Three fixed-width runs: the clues, the player's digits, their marks.
  auto takeRun = [&cursor](char* out, const int length) {
    while (*cursor == ' ' || *cursor == '\n' || *cursor == '\r') ++cursor;
    for (int i = 0; i < length; ++i) {
      if (cursor[i] == '\0') return false;
      out[i] = cursor[i];
    }
    cursor += length;
    return true;
  };
  if (!takeRun(s->clues, sk::kCells) || !takeRun(s->entries, sk::kCells) || !takeRun(s->marks, sk::kCells * 3)) return;

  sk::Puzzle& puzzle = s->puzzle;
  for (int cell = 0; cell < sk::kCells; ++cell) {
    const char c = s->clues[cell];
    if (c < '0' || c > '9') return;
    puzzle.given[cell] = static_cast<uint8_t>(c - '0');
  }

  // The answer is not saved, it is re-derived. The puzzle has exactly one
  // solution, so the clues determine it, and a save that cannot be solved is a
  // corrupt save rather than a puzzle with a surprising answer. This is also
  // what makes the file independent of the generator: a later generator changes
  // nothing about how an old grid reads.
  sk::Grid& grid = s->grid;
  if (!sk::load(grid, puzzle.given)) return;
  const sk::SolveReport report = sk::solve(grid, sk::ceilingFor(sk::Level::Expert));
  if (!report.solved || report.broken) return;
  for (int cell = 0; cell < sk::kCells; ++cell) puzzle.solution[cell] = grid.value[cell];
  puzzle.hardest = report.hardest;
  puzzle.level = sk::levelOf(report.hardest);
  puzzle.clues = 0;
  for (int cell = 0; cell < sk::kCells; ++cell) {
    if (puzzle.given[cell] != 0) ++puzzle.clues;
  }

  sk::Game& restored = s->restored;
  restored.puzzle = puzzle;
  for (int cell = 0; cell < sk::kCells; ++cell) {
    const char c = s->entries[cell];
    if (c < '0' || c > '9') return;
    restored.entry[cell] = puzzle.given[cell] != 0 ? 0 : static_cast<uint8_t>(c - '0');
    char hex[4] = {s->marks[cell * 3], s->marks[cell * 3 + 1], s->marks[cell * 3 + 2], '\0'};
    restored.note[cell] = static_cast<sk::Mask>(std::strtol(hex, nullptr, 16) & sk::kAllDigits);
  }

  int at = 1;
  // Range-checked rather than reduced: header[] is a long, and a negative one
  // survives `% kLevelCount` as a negative, which becomes Level(255) and indexes
  // record.bestMs[255] off the end of a four-element array when the menu draws.
  const long savedLevel = s->header[at++];
  s->savedLevel = savedLevel >= 0 && savedLevel < sk::kLevelCount ? static_cast<int>(savedLevel) : 0;
  s->elapsedMs = static_cast<uint32_t>(s->header[at++]);
  restored.elapsedMs = s->elapsedMs;
  restored.hintsUsed = static_cast<uint8_t>(s->header[at++]);
  s->hintsUsed = restored.hintsUsed;
  const long armed = s->header[at++];
  restored.armed = static_cast<uint8_t>(armed >= 1 && armed <= sk::kSize ? armed : 1);
  s->armed = restored.armed;
  const long hintCell = s->header[at++];
  restored.hintCell = static_cast<uint8_t>(hintCell >= 0 && hintCell < sk::kCells ? hintCell : sk::kNoCell);
  s->hintCell = restored.hintCell;
  restored.hintDigit = static_cast<uint8_t>(s->header[at++]);
  s->hintDigit = restored.hintDigit;
  restored.solvedFlag = s->header[at++] != 0 ? 1 : 0;
  s->solvedFlag = restored.solvedFlag;
  s->savedHasGame = s->header[at++] != 0;
  for (int i = 0; i < sk::kLevelCount; ++i) s->record.solved[i] = static_cast<uint16_t>(s->header[at++]);
  for (int i = 0; i < sk::kLevelCount; ++i) s->record.bestMs[i] = static_cast<uint32_t>(s->header[at++]);
  s->record.hintsTaken = static_cast<uint16_t>(s->header[at++]);

  record_ = s->record;
  game_ = restored;
  menuLevel_ = static_cast<sk::Level>(s->savedLevel);
  hasGame_ = s->savedHasGame;
  resultRecorded_ = game_.solvedFlag != 0;

  // The menu opens on the level of the puzzle it is offering to resume, which
  // is a repair as much as a preference. `menuLevel` is a stored field and
  // `puzzle.level` is re-derived from the clues above, so a card written while
  // the player was merely BROWSING the difficulty row holds the two disagreeing
  // -- and the door reads what they say, so it would offer NEW PUZZLE over a
  // good grid. A level picked and never played is not worth carrying across a
  // restart; a half-solved puzzle is.
  if (hasGame_ && game_.solvedFlag == 0) menuLevel_ = game_.puzzle.level;
}

void SudokuApp::saveState() {
  std::unique_ptr<char[]> buffer(new (std::nothrow) char[kStateBytes]);
  if (!buffer) {
    cpapp::logError("SUDOKU", "OOM allocating save buffer");
    return;
  }
  int used = std::snprintf(buffer.get(), kStateBytes, "%d %d %u %d %d %d %d %d %d", kStateVersion,
                           static_cast<int>(menuLevel_), game_.elapsedMs, game_.hintsUsed, game_.armed,
                           game_.hintCell >= sk::kCells ? -1 : game_.hintCell, game_.hintDigit, game_.solvedFlag,
                           hasGame_ ? 1 : 0);
  for (int i = 0; i < sk::kLevelCount && used > 0 && used < kStateBytes; ++i) {
    used += std::snprintf(buffer.get() + used, static_cast<size_t>(kStateBytes - used), " %d", record_.solved[i]);
  }
  for (int i = 0; i < sk::kLevelCount && used > 0 && used < kStateBytes; ++i) {
    used += std::snprintf(buffer.get() + used, static_cast<size_t>(kStateBytes - used), " %u", record_.bestMs[i]);
  }
  if (used > 0 && used < kStateBytes) {
    used += std::snprintf(buffer.get() + used, static_cast<size_t>(kStateBytes - used), " %d\n", record_.hintsTaken);
  }
  if (used <= 0 || used + 2 * sk::kCells + 3 * sk::kCells + 4 >= kStateBytes) {
    char message[64];
    std::snprintf(message, sizeof(message), "Save did not fit %d bytes", kStateBytes);
    cpapp::logError("SUDOKU", message);
    return;
  }

  for (int cell = 0; cell < sk::kCells; ++cell) {
    buffer[used++] = static_cast<char>('0' + game_.puzzle.given[cell]);
  }
  buffer[used++] = '\n';
  for (int cell = 0; cell < sk::kCells; ++cell) {
    buffer[used++] = static_cast<char>('0' + (game_.entry[cell] <= 9 ? game_.entry[cell] : 0));
  }
  buffer[used++] = '\n';
  for (int cell = 0; cell < sk::kCells; ++cell) {
    static const char kHex[] = "0123456789ABCDEF";
    const sk::Mask mask = game_.note[cell];
    buffer[used++] = kHex[(mask >> 8) & 0xF];
    buffer[used++] = kHex[(mask >> 4) & 0xF];
    buffer[used++] = kHex[mask & 0xF];
  }
  buffer[used++] = '\n';
  buffer[used] = '\0';

  const cp_file_t file = cp_storage_open_path(kStatePath, CP_STORAGE_WRITE);
  if (file == CP_FILE_INVALID) {
    cpapp::logError("SUDOKU", "Could not open save file for write");
    return;
  }
  const int32_t written = cp_storage_write(file, buffer.get(), static_cast<uint32_t>(used));
  cp_storage_close(file);
  if (written != used) cpapp::logError("SUDOKU", "Could not write save file");
}

// Only two things move the pixel-to-effect map of the grid and the pad.
//
// `screen`, because the geometry is live only on the board while the panel may
// still be showing the menu underneath it, and `generating`, because a puzzle
// arriving an arbitrary number of passes later (see the generator poll in
// handleInput()) makes a live grid appear with no tap at all -- the one change
// here the player did not cause.
//
// `game.armed` is deliberately absent, and it is the whole reason this is not
// simply "everything the hit-test reads". Picking a digit off the pad and
// placing it in six cells is the app's core loop; the pad tap changes `armed`,
// so hashing it would drop the very next cell tap every time -- including the
// second half of picking a digit up off a clue. The cell contents are absent
// for the same reason: they change on every entry, and gating consecutive
// entries is the frozen-device failure. Neither moves which cell a pixel is.
uint32_t SudokuApp::surfaceMeaning() const {
  const uint32_t withScreen = paintclock::mixMeaning(paintclock::kMeaningSeed, static_cast<uint32_t>(screen_));
  return paintclock::mixMeaning(withScreen, generating_ ? 1u : 0u);
}

void SudokuApp::handleInput(const cpapp::InputState& input) {
  namespace fui = freeink::ui;

  tickClock();

  if (input.wasReleased(CP_BUTTON_BACK)) {
    if (sk::leavesApp(screen_)) {
      saveState();
      cp_request_exit(0);
      return;
    }
    if (screen_ == sk::Screen::Board) {
      // Back off a board that is still being carved CANCELS the carve, and that
      // is not tidiness. The poll below does not look at `screen`, so an
      // abandoned carve kept running on the menu and landed through
      // startGame() -- replacing the saved game and rewriting the card from a
      // screen the player was only reading, with no tap at all. The window is
      // not a frame either: 24 attempts a pass carries roughly even odds at the
      // scarcer levels, so MAKING ONE can sit there for several passes.
      cancelCarve();
      saveState();
    }
    goTo(sk::back(screen_));
    return;
  }

  // Carving runs one pass after the frame that announced it, so MAKING ONE is
  // on the panel before the main loop disappears for a while. The budget is per
  // pass rather than per puzzle: at the scarcer levels this can take a few
  // dozen attempts, and spending them all in one pass is what a freeze is.
  if (generating_) {
    if (generateDeferred_) {
      generateDeferred_ = false;
      return;
    }
    sk::Puzzle puzzle;
    if (sk::generate(puzzle, generatingLevel_, work_, rng_, 24)) {
      sk::startGame(game_, puzzle);
      hasGame_ = true;
      generating_ = false;
      saveState();
      requestUpdate();
    }
    return;
  }

  // The rules decide when it is over and the record is written the moment they
  // do. The SCREEN does not change: the finished grid stays, wearing SOLVED as
  // its capsule, and that capsule is the door to the stats.
  if (screen_ == sk::Screen::Board && game_.solvedFlag != 0) recordResult();

  // Hold to pencil, tap to write.
  //
  // Neither the grid nor the pad is in the interaction buffer -- ninety
  // regions against twenty-four slots -- so both are hit-tested here against
  // the same geometry that drew them. swallowCurrentTouch() is what makes a
  // hold usable: it exists so a long press can fire while the finger is still
  // down without the lift arriving as a tap as well, which would otherwise
  // write a digit into the cell you just pencilled.
  if (screen_ == sk::Screen::Board && !generating_) {
    const fui::DeviceContext device = target_.deviceContext();
    int cell = 0;
    if (input.isTouched() &&
        sudokuui::cellAt(device, static_cast<int>(input.touchX), static_cast<int>(input.touchY), cell)) {
      if (!surfaceRevealed()) {
        // Void the contact rather than leave its timer running against a grid
        // the panel has not shown: the hold would otherwise fire the instant
        // the gate opens, pencilling a cell the player never rested on.
        holdCell_ = sk::kNoCell;
        holdFired_ = false;
        return;
      }
      const unsigned long now = cpapp::millis();
      if (cell != holdCell_) {
        // Moved to another cell, so the hold restarts there: dragging a finger
        // across the grid never pencils a cell you did not mean.
        holdCell_ = cell;
        holdSinceMs_ = now;
        holdFired_ = false;
        requestUpdate();
      } else if (!holdFired_ && now - holdSinceMs_ >= kPencilHoldMs) {
        holdFired_ = true;
        notice_ = nullptr;
        sk::holdCell(game_, cell);
        requestUpdate();
        cp_input_swallow_touch();
      }
      return;
    }
    if (holdCell_ != sk::kNoCell) {
      holdCell_ = sk::kNoCell;
      requestUpdate();
    }
  }

  fui::InputSnapshot snapshot;
  if (input.wasTapped()) {
    snapshot.touchReleased = true;
    snapshot.touchX = static_cast<int16_t>(input.touchX);
    snapshot.touchY = static_cast<int16_t>(input.touchY);
  }
  if (!snapshot.touchReleased || !interactionsReady_) return;

  if (screen_ == sk::Screen::Board) {
    const fui::DeviceContext device = target_.deviceContext();
    int cell = 0;
    int digit = 0;
    if (sudokuui::cellAt(device, static_cast<int>(input.touchX), static_cast<int>(input.touchY), cell)) {
      // Guarded inside the branch, so a tap that misses grid and pad still
      // reaches route() and its own digest gate for the chrome.
      if (!surfaceRevealed()) return;
      notice_ = nullptr;
      sk::tapCell(game_, cell);
      requestUpdate();
      return;
    }
    if (sudokuui::padKeyAt(device, static_cast<int>(input.touchX), static_cast<int>(input.touchY), digit)) {
      if (!surfaceRevealed()) return;
      notice_ = nullptr;
      game_.armed = static_cast<uint8_t>(digit);
      requestUpdate();
      return;
    }
  }

  const fui::ActionEvent event = interactions_.route(snapshot);
  switch (event.action) {
    case sudokuui::ActionPlay:
      // Resuming and starting are the same door, because the difference is a
      // fact about the save rather than a choice the player should have to make.
      // Which one it is has exactly one definition, shared with the label the
      // player read before tapping: a second copy of it here is how a door does
      // something other than what it says.
      if (sk::canResume(game_, hasGame_, menuLevel_)) {
        goTo(sk::Screen::Board);
        return;
      }
      beginGame();
      return;

    case sudokuui::ActionMenuRow:
      switch (static_cast<sudokuui::MenuRow>(event.value)) {
        case sudokuui::MenuRow::Level:
          // The row changes in place and the headline relabels itself. A
          // setting that threw the grid away and jumped to a new one would
          // apply before the player had seen it change.
          menuLevel_ = nextLevel(menuLevel_);
          menuSelected_ = static_cast<int>(sudokuui::MenuRow::Level);
          requestUpdate();
          return;
        case sudokuui::MenuRow::HowTo:
          howToPage_ = 0;
          goTo(sk::Screen::HowTo);
          return;
        case sudokuui::MenuRow::Count:
          return;
      }
      return;

    case sudokuui::ActionHowToNext:
      if (howToPage_ + 1 < sudokuui::howToPages()) {
        ++howToPage_;
        requestUpdate();
        return;
      }
      goTo(sk::Screen::Menu);
      return;

    case sudokuui::ActionUndo:
      if (sk::undoOnce(game_)) {
        notice_ = nullptr;
        requestUpdate();
      }
      return;

    case sudokuui::ActionHint:
      if (game_.solvedFlag == 0) takeHint();
      return;

    case sudokuui::ActionSeeResult:
      goTo(sk::Screen::Result);
      return;

    case sudokuui::ActionAgain:
      beginGame();
      return;

    case sudokuui::ActionDone:
      goTo(sk::Screen::Board);
      return;

    default:
      return;
  }
}

void SudokuApp::render() {
  namespace fui = freeink::ui;

  target_.fill(target_.deviceContext().screen(), fui::Paint::solid(fui::Color::White));
  const fui::DeviceContext device = target_.deviceContext();
  const fui::InputSnapshot noInput{};
  interactionsReady_ = false;
  toybox::Frame frame(target_, device, noInput, interactions_);
  toybox::Screen surface(frame);

  switch (screen_) {
    case sk::Screen::Menu: {
      sudokuui::MenuModel model;
      model.level = menuLevel_;
      model.hasGame = hasGame_;
      model.game = game_;
      model.record = record_;
      model.selected = menuSelected_;
      sudokuui::buildMenu(surface, model);
      break;
    }
    case sk::Screen::HowTo: {
      sudokuui::HowToModel model;
      model.page = howToPage_;
      sudokuui::buildHowTo(surface, model);
      break;
    }
    case sk::Screen::Board: {
      sudokuui::BoardModel model;
      model.game = game_;
      model.holdCell = holdCell_;
      model.generating = generating_;
      model.notice = notice_;
      sudokuui::buildBoard(surface, model);
      break;
    }
    case sk::Screen::Result: {
      sudokuui::ResultModel model;
      model.game = game_;
      model.level = game_.puzzle.level;
      model.hardest = game_.puzzle.hardest;
      model.elapsedMs = game_.elapsedMs;
      model.bestMs = record_.bestMs[static_cast<int>(game_.puzzle.level)];
      model.newBest = newBest_;
      model.hintsUsed = game_.hintsUsed;
      model.clues = game_.puzzle.clues;
      model.solvedAtThisLevel = record_.solved[static_cast<int>(game_.puzzle.level)];
      sudokuui::buildResult(surface, model);
      break;
    }
  }

  interactionsReady_ = true;
  toybox::reportOverflow(interactions_, "Sudoku");
  surfaceGate_.noteBuilt(surfaceMeaning());
  cpapp::present(CP_REFRESH_FAST);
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
  // Preserve the built-in app's startup check of the three Jersey cuts.
  toybox::verifyCutMetrics(toybox::fonts::kToybox10, toybox::kTileCut, "toybox_10");
  toybox::verifyCutMetrics(toybox::fonts::kToybox20, toybox::kUiCut, "toybox_20");
  toybox::verifyCutMetrics(toybox::fonts::kToybox30, toybox::kDisplayCut, "toybox_30");

  SudokuApp* app = new (std::nothrow) SudokuApp(displayTarget);
  if (app == nullptr) {
    cpapp::logError("SUDOKU", "Out of memory starting Sudoku");
    cp_request_exit(1);
    return 1;
  }
  const int result = app->run();
  delete app;
  return result;
}
