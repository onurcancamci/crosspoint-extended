#include "ChessApp.h"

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

#include "ChessPieces.h"

#ifdef SIMULATOR
// The simulator links all bundled apps into one binary, so each app needs unique
// symbol names for its metadata and entry point.
#define cp_app_metadata sim_chess_metadata
#define cp_app_entry sim_chess_entry
// Namespace-scope const objects have internal linkage in C++; declare the
// renamed metadata extern so SimulatorApps.cpp can reference it.
extern "C" const cp_app_metadata_t sim_chess_metadata;
#endif

CP_APP_METADATA("chess", "Chess", 2, CP_HOST_ABI_VERSION);

namespace {

namespace fui = freeink::ui;
using Rect = fui::Rect;

constexpr int fileOf(const int square) { return square & 7; }
constexpr int rankOf(const int square) { return square >> 3; }

// Solid silhouette for black, outline for white. Colour reads from the drawing
// itself, so no background chip is needed and the board stays uncluttered.
const uint8_t* solidFor(const uint8_t type, const bool small) {
  switch (type) {
    case chess::Pawn:
      return small ? chessart::kPawnSolidSmall : chessart::kPawnSolid;
    case chess::Knight:
      return small ? chessart::kKnightSolidSmall : chessart::kKnightSolid;
    case chess::Bishop:
      return small ? chessart::kBishopSolidSmall : chessart::kBishopSolid;
    case chess::Rook:
      return small ? chessart::kRookSolidSmall : chessart::kRookSolid;
    case chess::Queen:
      return small ? chessart::kQueenSolidSmall : chessart::kQueenSolid;
    case chess::King:
      return small ? chessart::kKingSolidSmall : chessart::kKingSolid;
    default:
      return nullptr;
  }
}

const uint8_t* outlineFor(const uint8_t type, const bool small) {
  switch (type) {
    case chess::Pawn:
      return small ? chessart::kPawnLightSmall : chessart::kPawnLight;
    case chess::Knight:
      return small ? chessart::kKnightLightSmall : chessart::kKnightLight;
    case chess::Bishop:
      return small ? chessart::kBishopLightSmall : chessart::kBishopLight;
    case chess::Rook:
      return small ? chessart::kRookLightSmall : chessart::kRookLight;
    case chess::Queen:
      return small ? chessart::kQueenLightSmall : chessart::kQueenLight;
    case chess::King:
      return small ? chessart::kKingLightSmall : chessart::kKingLight;
    default:
      return nullptr;
  }
}

// Draws a piece at `x,y`.
//
// The light pieces are the reason this exists. Drawing only their outline left
// them hollow, so on a dithered square the board's own texture showed straight
// through the piece: fine on a white square, muddy on a dark one, and wrong in
// every theme because it was never a theme problem. The fix is to knock the
// silhouette out to the page colour first and only then stroke the outline over
// it, which is what a white piece physically is.
void drawPieceAt(fui::DrawTarget& target, const uint8_t piece, const int size, const int x, const int y,
                 const bool turned = false) {
  const uint8_t type = chess::pieceType(piece);
  const bool small = size == chessart::kSmallPieceSize;
  const uint8_t* solid = solidFor(type, small);
  const uint8_t* outline = outlineFor(type, small);
  if (solid == nullptr || outline == nullptr) return;

  if (chess::isBlack(piece)) {
    toybox::blit1bpp(target, solid, size, x, y, true, turned);
    return;
  }
  toybox::blit1bpp(target, solid, size, x, y, false, turned);
  toybox::blit1bpp(target, outline, size, x, y, true, turned);
}

// Kings are never captured, so a strip only ever needs these five.
constexpr uint8_t kTrackedTypes[5] = {chess::Queen, chess::Rook, chess::Bishop, chess::Knight, chess::Pawn};
constexpr int kStartingCount[7] = {0, 8, 2, 2, 2, 1, 1};
// Optical gap between captured pieces, measured from ink to ink.
constexpr int kCapturedGap = 4;

// App-private state lives below /.crosspoint/apps/<id>/. Legacy files from the
// built-in app (/.crosspoint/chess.*) are deliberately ignored.
constexpr char kStateDir[] = "/.crosspoint/apps/chess";
constexpr char kSettingsPath[] = "/.crosspoint/apps/chess/chess.cfg";
constexpr char kSavePath[] = "/.crosspoint/apps/chess/chess.sav";
constexpr int kSaveVersion = 1;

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

int bodyTextWidth(const fui::DrawTarget& drawTarget, const char* text) {
  fui::TextStyle style;
  style.font = fui::FONT_SLOT_BODY;
  style.color = fui::Color::Black;
  return drawTarget.measureText(fui::FONT_SLOT_BODY, text, style).width;
}

struct EngineProgress {
  uint32_t startMs;
  uint32_t lastYieldMs;
  uint32_t timeLimitMs;
};

// The app worker is pinned to CPU 0, whose idle task is subscribed to the 5 s
// task watchdog. A full search easily runs longer than that on the X4 Pro, so
// poll periodically: yield to the idle task/watchdog and stop at the level's
// wall-clock cap, keeping the best move from the last completed iteration.
bool pollEngineProgress(void* raw) {
  EngineProgress* const progress = static_cast<EngineProgress*>(raw);
  const uint32_t now = cp_millis();
  if (now - progress->lastYieldMs >= 20) {
    cp_delay_ms(1);
    progress->lastYieldMs = cp_millis();
  }
  return static_cast<int32_t>(now - progress->startMs) >= static_cast<int32_t>(progress->timeLimitMs);
}

}  // namespace

void ChessApp::resetGame() {
  cp_storage_delete_path(kSavePath);
  hasSavedGame = false;
  startedOpponent = opponent;
  startedHumanWhite = humanPlaysWhite;
  saveSettings();
  chess::setStartPosition(position);
  selectedSquare = -1;
  gameOver = false;
  engineThinking = false;
  historyCount = 0;
  historyBase = 0;
  undoableFrom = 0;
  resetRepetition();
  refreshLegalMoves();
  // Playing Black means the engine opens.
  if (engineToMove() && !gameOver) engineThinking = true;
  requestUpdate();
}

ChessApp::ChessApp(fui::DisplayTarget& displayTarget) : target(displayTarget) {}

ChessApp::~ChessApp() = default;

void ChessApp::initialize() {
  cp_storage_mkdir(kStateDir);
  loadSettings();
  hasSavedGame = loadGame();
  if (!hasSavedGame) {
    resetGame();
  } else if (engineToMove() && !gameOver) {
    // A game saved mid-search resumes with the engine still owing a move.
    engineThinking = true;
  }
  // Always the menu, never a resumed search.
  goToMenu();
}

int ChessApp::run() {
  initialize();
  while (!cp_exit_requested()) {
    if (updateRequested) {
      render();
      updateRequested = false;
    }
    if (cp_exit_requested()) break;
    const cpapp::InputState input = cpapp::pollInput();
    handleInput(input);
    if (!updateRequested && !engineThinking) cp_delay_ms(20);
  }
  saveGame();
  return 0;
}

chessui::StartModel ChessApp::startModel() const {
  chessui::StartModel model;
  model.hasSavedGame = hasSavedGame;
  model.continueDetail = continueDetail;
  model.selected = startIndex;
  return model;
}

void ChessApp::drawStartMenu() {
  namespace fui = freeink::ui;
  target.fill(target.deviceContext().screen(), fui::Paint::solid(fui::Color::White));
  const fui::InputSnapshot noInput{};
  interactionsReady = false;
  toybox::Frame frame(target, target.deviceContext(), noInput, interactions);
  toybox::Screen screen(frame);
  const fui::Rect slot = chessui::buildStartMenu(screen, startModel());
  drawMiniBoard(slot);
  interactionsReady = true;
  toybox::reportOverflow(interactions, "Chess start");
}

void ChessApp::drawMiniBoard(const Rect& slot) const {
  // Square art comes in two cuts and this uses the small one, so the mini board
  // is the real piece set rather than a scaled-down blur -- 1-bit artwork does
  // not survive resampling, which is why the SDK ships both sizes.
  // Shrink to fit, the way type does: pick the largest cut that fits rather
  // than scaling one. 1-bit artwork does not survive resampling, which is why
  // the set ships two sizes and neither is ever stretched.
  const int margin = toybox::kGutter * 3;
  int piece = chessart::kPieceSize;
  int square = piece + 4;
  if (square * 8 > slot.width - margin || square * 8 > slot.height - margin) {
    piece = chessart::kSmallPieceSize;
    square = piece + 8;
  }
  const int side = square * 8;
  if (slot.width < side || slot.height < side) return;
  const int originX = slot.x + (slot.width - side) / 2;
  // Anchored under the header rather than centred in the slack: a block with
  // equal air above and below reads as unresolved.
  const int originY = slot.y + toybox::kGutter * 2;

  // The frame the board screen uses, so the two read as the same object seen at
  // two sizes rather than as a board and a thumbnail.
  toybox::cornerMarks(
      target,
      Rect{static_cast<int16_t>(originX - toybox::kGutter), static_cast<int16_t>(originY - toybox::kGutter),
           static_cast<int16_t>(side + toybox::kGutter * 2), static_cast<int16_t>(side + toybox::kGutter * 2)},
      toybox::kGutter * 2, toybox::kFrame);

  for (int index = 0; index < 64; ++index) {
    const int file = fileOf(index);
    const int rank = rankOf(index);
    // Always White at the bottom here. The menu is a picture of the game, not a
    // seat at it, and flipping it would make the same position look like two
    // different ones depending on which colour you happened to be.
    const int x = originX + file * square;
    const int y = originY + (7 - rank) * square;
    if (((file + rank) & 1) == 0) {
      target.fill(fui::makeRect(x, y, square, square), fui::Paint::dither(fui::Color::LightGray));
    }
    if (position.squares[index] == chess::Empty) continue;
    const int inset = (square - piece) / 2;
    drawPieceAt(target, position.squares[index], piece, x + inset, y + inset);
  }
}

void ChessApp::leaveBoard() {
  saveGame();
  hasSavedGame = !gameOver;
  goToMenu();
}

void ChessApp::requestNewGame() { resetGame(); }

void ChessApp::refreshContinueDetail() {
  std::snprintf(continueDetail, sizeof(continueDetail), "%d %s", historyCount / 2 + 1,
                gameOver ? "OVER" : (position.whiteToMove ? "WHITE" : "BLACK"));
}

void ChessApp::goToMenu() {
  refreshContinueDetail();
  showingMenu = true;
  showingSettings = false;
  startIndex = 0;
  requestUpdate();
}

void ChessApp::activateStartRow(const chessui::StartRow row) {
  switch (row) {
    case chessui::StartRow::Continue:
      showingMenu = false;
      break;
    case chessui::StartRow::NewGame:
      showingMenu = false;
      requestNewGame();
      break;
    case chessui::StartRow::Settings:
      showingMenu = false;
      showingSettings = true;
      settingsFrom = SettingsFrom::Menu;
      menuIndex = 0;
      break;
    default:
      break;
  }
  requestUpdate();
}

void ChessApp::routeStartMenu(const cpapp::InputState& inputState) {
  namespace fui = freeink::ui;

  if (inputState.wasReleased(CP_BUTTON_BACK)) {
    saveGame();
    cp_request_exit(0);
    return;
  }

  fui::InputSnapshot input;
  if (inputState.wasTapped()) {
    input.touchReleased = true;
    input.touchX = static_cast<int16_t>(inputState.touchX);
    input.touchY = static_cast<int16_t>(inputState.touchY);
  }
  // No focusNext/focusPrev/confirm. Rows are tapped. Confirm does not exist on
  // this device, so a row selection only a button could open was a dead end.

  if (!input.touchReleased || !interactionsReady) return;

  const fui::ActionEvent event = interactions.route(input);
  if (event.action == chessui::ActionStartRow) {
    startIndex = event.value;
    activateStartRow(chessui::startRowAt(startModel(), event.value));
  }
}

void ChessApp::saveGame() const {
  // A finished game has nothing to resume; clearing the stale prep-move save
  // stops the menu offering CONTINUE into a position that is already over.
  if (gameOver) {
    cp_storage_delete_path(kSavePath);
    return;
  }
  // Written line by line rather than assembled in one buffer: a full history is
  // ~1.4KB, far past the 256-byte stack-local limit, and this is a cold path
  // where a few small writes cost nothing.
  const cp_file_t file = cp_storage_open_path(kSavePath, CP_STORAGE_WRITE);
  if (file == CP_FILE_INVALID) {
    cpapp::logError("CHESS", "Could not open save file for write");
    return;
  }
  // One buffer, three formats, so it is sized for the widest: "%s\n%d\n" with a
  // whole FEN in the %s. At 96 it held 95 of the 103 that format can print, and
  // the shortfall lands in the SAVE FILE rather than on the panel -- a cut FEN
  // is a position that will not load. Today's margin is one byte: a 89-char FEN
  // and a three-digit move number is 95.
  constexpr int kFenChars = 90;
  constexpr int kSaveLineChars = (kFenChars - 1) + toybox::kIntChars + toybox::literalChars("\n\n") + 1;
  char line[kSaveLineChars];
  std::snprintf(line, sizeof(line), "%d\n", kSaveVersion);
  cp_storage_write(file, line, static_cast<uint32_t>(std::strlen(line)));
  char fen[kFenChars];
  chess::positionToFen(position, fen);
  std::snprintf(line, sizeof(line), "%s\n%d\n", fen, historyBase);
  cp_storage_write(file, line, static_cast<uint32_t>(std::strlen(line)));
  for (int i = 0; i < historyCount; ++i) {
    std::snprintf(line, sizeof(line), "%s\n", history[i]);
    cp_storage_write(file, line, static_cast<uint32_t>(std::strlen(line)));
  }
  cp_storage_close(file);
}

void ChessApp::saveSettings() const {
  // "%d %d %d %d %d\n"
  constexpr int kSettingsLineChars = toybox::kIntChars + toybox::kIntChars + toybox::kIntChars + toybox::kIntChars +
                                     toybox::kIntChars + toybox::literalChars("    \n") + 1;
  char line[kSettingsLineChars];
  std::snprintf(line, sizeof(line), "%d %d %d %d %d\n", kSaveVersion, static_cast<int>(level), humanPlaysWhite ? 1 : 0,
                showHints ? 1 : 0, static_cast<int>(opponent));
  if (!writeFileText(kSettingsPath, line)) cpapp::logError("CHESS", "Could not save settings");
}

void ChessApp::loadSettings() {
  std::string saved;
  if (!readFileText(kSettingsPath, 48, saved) || saved.empty()) return;
  const char* buffer = saved.c_str();
  int version = 0;
  int storedLevel = 1;
  int white = 1;
  int hints = 1;
  int computer = 1;
  // Files written before the opponent setting existed simply lack the field,
  // so accept four and default the fifth rather than discarding the lot.
  const int fields = std::sscanf(buffer, "%d %d %d %d %d", &version, &storedLevel, &white, &hints, &computer);
  if (fields < 4) return;
  if (version != kSaveVersion) return;
  level = static_cast<uint8_t>(storedLevel < 0 || storedLevel > 2 ? 1 : storedLevel);
  humanPlaysWhite = white != 0;
  showHints = hints != 0;
  // Files written while NEARBY was briefly a saved value read back as COMPUTER,
  // which is the point: multiplayer must not survive a restart.
  opponent = fields >= 5 && computer > 0 && computer <= static_cast<int>(chessui::Opponent::FaceToFace)
                 ? static_cast<chessui::Opponent>(computer)
                 : chessui::Opponent::Computer;
  startedOpponent = opponent;
  startedHumanWhite = humanPlaysWhite;
}

bool ChessApp::loadGame() {
  // 2KB: version + FEN + base + up to 128 SAN lines. Heap, not stack.
  std::string saved;
  if (!readFileText(kSavePath, 2048, saved) || saved.empty()) return false;

  char* cursor = saved.data();
  const auto nextLine = [&cursor]() -> char* {
    if (cursor == nullptr || *cursor == '\0') return nullptr;
    char* start = cursor;
    while (*cursor != '\0' && *cursor != '\n') ++cursor;
    if (*cursor == '\n') *cursor++ = '\0';
    return start;
  };

  const char* version = nextLine();
  if (version == nullptr || std::atoi(version) != kSaveVersion) {
    cpapp::logInfo("CHESS", "Ignoring save with unknown version");
    return false;
  }
  const char* fen = nextLine();
  const char* base = nextLine();
  chess::Position restored;
  if (fen == nullptr || base == nullptr || !chess::parseFen(fen, restored)) {
    cpapp::logError("CHESS", "Corrupt save, starting fresh");
    return false;
  }

  position = restored;
  historyBase = std::atoi(base);
  historyCount = 0;
  for (const char* line = nextLine(); line != nullptr && historyCount < kMaxHistory; line = nextLine()) {
    if (*line == '\0') continue;
    std::snprintf(history[historyCount], sizeof(history[0]), "%s", line);
    ++historyCount;
  }

  selectedSquare = -1;
  engineThinking = false;
  // The plies just read back are notation only: the save stores the position
  // and the move sheet, never the undo data. Neither take-back nor repetition
  // may look behind this point.
  undoableFrom = historyCount;
  // Repetition starts again from the resumed position. The keys of the
  // positions before it are not recoverable from the save, and counting a
  // repetition against keys we do not have is the one outcome worth ruling
  // out: it would end a live game in a draw that never happened.
  resetRepetition();
  refreshLegalMoves();
  char message[64];
  std::snprintf(message, sizeof(message), "Resumed saved game (%d plies)", historyCount);
  cpapp::logInfo("CHESS", message);
  return true;
}

void ChessApp::applyMove(const chess::Move& move) {
  // recordMove appends and may shift the whole buffer down first, so the slot
  // to fill is only known afterwards.
  recordMove(move);
  chess::Undo undo;
  chess::makeMove(position, move, undo);
  historyMove[historyCount - 1] = move;
  historyUndo[historyCount - 1] = undo;
  // After the move, so the key is the position this ply produced. Before
  // refreshLegalMoves, which is what reads the window back.
  pushRepetitionKey();
  refreshLegalMoves();
}

bool ChessApp::canTakeBack() const {
  // undoableFrom rather than 0: a resumed game has notation for its earlier
  // plies but no way to unmake them.
  return historyCount > undoableFrom && !engineThinking;
}

void ChessApp::takeBack() {
  if (!canTakeBack()) return;
  // Undo back to your own turn, which is one ply if the engine has not replied
  // yet and two if it has. Anything else hands the move straight back to it.
  // Sharing the device, one ply is a whole turn and the board simply hands back
  // to the other player. Against the engine, undoing one ply would just let it
  // move again, so it takes back the pair.
  const int plies = vsComputer() ? (engineToMove() ? 1 : 2) : 1;
  for (int i = 0; i < plies && historyCount > undoableFrom; ++i) {
    --historyCount;
    chess::unmakeMove(position, historyMove[historyCount], historyUndo[historyCount]);
    // One key per ply applied, so one key per ply undone. Never below the
    // position the window started from.
    if (repCount > 1) --repCount;
  }
  selectedSquare = -1;
  // gameOver is refreshLegalMoves()'s to set now that a draw can end the
  // game: clearing it here would have been overwritten a line later anyway.
  refreshLegalMoves();
  saveGame();
  requestUpdate();
}

void ChessApp::recordMove(const chess::Move& move) {
  if (historyCount == kMaxHistory) {
    // Drop the oldest ply and remember that we did, so printed move numbers
    // stay correct rather than restarting from 1.
    for (int i = 1; i < kMaxHistory; ++i) {
      std::memcpy(history[i - 1], history[i], sizeof(history[0]));
      historyMove[i - 1] = historyMove[i];
      historyUndo[i - 1] = historyUndo[i];
    }
    --historyCount;
    ++historyBase;
    if (undoableFrom > 0) --undoableFrom;
  }
  chess::moveToSan(position, move, history[historyCount]);
  ++historyCount;
}

ChessApp::BoardGeometry ChessApp::boardGeometry() const {
  const int screenWidth = target.logicalWidth();
  const int screenHeight = target.logicalHeight();
  // The first row below the CHROME, not below the black band: the captured
  // strip hangs off this, and measured from kHeaderHeight it sat five pixels
  // under the header rule.
  const int bandTop = toybox::kChromeHeight;
  const int bandHeight = screenHeight - bandTop;
  const int statusBlock = toybox::kGutter * 2 + toybox::kPillHeight;
  const int strips = 2 * (chessart::kSmallPieceSize + toybox::kGutter);
  // Side margins: the board was running to within 4px of the bezel, which is
  // what made the whole screen feel cramped next to the mockup.
  const int available = std::min(screenWidth - 2 * toybox::kMargin - 2 * toybox::kBoardFrame,
                                 bandHeight - strips - statusBlock - 2 * toybox::kFrame - toybox::kGutter);

  BoardGeometry geometry{};
  geometry.squareSize = std::max(8, available / 8);
  geometry.originX = (screenWidth - geometry.squareSize * 8) / 2;
  // Centre the board-and-status group in the band under the header. The board
  // is width-constrained on this screen, so without this the whole composition
  // hangs from the top and leaves a dead third of the page below it. On a
  // display that sits showing the same frame for hours, that reads as unfinished.
  const int groupHeight = geometry.squareSize * 8 + 2 * toybox::kFrame + statusBlock + strips;
  // Board sits close under the header. Mario's note was that there was too much
  // air above Black's captures and below White's; the fix is not to spread the
  // slack evenly but to spend it on something worth reading, so the top is tight
  // and everything left over becomes the move list above the capsule.
  (void)groupHeight;
  const int stripBand = chessart::kSmallPieceSize + toybox::kGutter;
  geometry.originY = bandTop + toybox::kGutter + stripBand + toybox::kBoardFrame;
  return geometry;
}

bool ChessApp::whiteAtBottom() const {
  switch (opponent) {
    case chessui::Opponent::Computer:
      // The same person holds it all game, so it stays put.
      return humanPlaysWhite;
    case chessui::Opponent::PassAndPlay:
      // The device changes hands, so it turns to face whoever is about to move
      // and nobody reads their own position upside down.
      return position.whiteToMove;
    case chessui::Opponent::FaceToFace:
      // The device does not move, so neither does the board. Black reads it
      // upside down, which is what sitting opposite somebody means.
      return true;
  }
  return true;
}

int ChessApp::screenColumnOf(const int square) const { return whiteAtBottom() ? fileOf(square) : 7 - fileOf(square); }

int ChessApp::screenRowOf(const int square) const { return whiteAtBottom() ? 7 - rankOf(square) : rankOf(square); }

bool ChessApp::engineToMove() const { return vsComputer() && position.whiteToMove != humanPlaysWhite; }

int ChessApp::squareAtPoint(const int x, const int y) const {
  const BoardGeometry geometry = boardGeometry();
  const int boardSize = geometry.squareSize * 8;
  if (x < geometry.originX || x >= geometry.originX + boardSize) return -1;
  if (y < geometry.originY || y >= geometry.originY + boardSize) return -1;
  const int column = (x - geometry.originX) / geometry.squareSize;
  const int row = (y - geometry.originY) / geometry.squareSize;
  // Inverse of screenColumnOf/screenRowOf, so the hit test follows the board
  // when it is flipped for playing Black.
  const int file = whiteAtBottom() ? column : 7 - column;
  const int rank = whiteAtBottom() ? 7 - row : row;
  return rank * 8 + file;
}

void ChessApp::refreshLegalMoves() {
  chess::generateLegalMoves(position, legalMoves);
  drawReason = DrawReason::None;
  // Mate and stalemate first. Mate on the hundredth halfmove is mate, and a
  // position repeated for the third time with no move to make is stalemate --
  // in both cases the side to move having no move is the older, stronger fact.
  if (legalMoves.count == 0) {
    gameOver = true;
    return;
  }
  if (currentRepetitionCount() >= 3) {
    drawReason = DrawReason::Repetition;
  } else if (position.halfmoveClock >= 100) {
    // 100 halfmoves, not 50: the rule counts moves by both players.
    drawReason = DrawReason::FiftyMove;
  }
  gameOver = drawReason != DrawReason::None;
}

void ChessApp::resetRepetition() {
  repCount = 0;
  pushRepetitionKey();
}

void ChessApp::pushRepetitionKey() {
  const uint64_t key = chess::positionKey(position);
  // Two consecutive positions can never share a key: the side to move flips
  // every ply, and it is hashed. So an equal key is the same state offered
  // twice -- a retransmit from the other device -- and counting it would
  // manufacture a repetition out of the radio.
  if (repCount > 0 && repKeys[repCount - 1] == key) return;
  if (repCount == kRepWindow) {
    // Unreachable while the fifty-move draw above fires at 100 halfmoves, and
    // here anyway: dropping the oldest key is the one safe way to lose
    // information, because a shorter window can only miss a repetition.
    for (int i = 1; i < kRepWindow; ++i) repKeys[i - 1] = repKeys[i];
    --repCount;
  }
  repKeys[repCount++] = key;
}

int ChessApp::currentRepetitionCount() const {
  return chess::repetitionCount(repKeys, repCount, position.halfmoveClock);
}

bool ChessApp::isLegalDestination(const int square) const {
  if (selectedSquare < 0) return false;
  for (int i = 0; i < legalMoves.count; ++i) {
    if (legalMoves.moves[i].from == selectedSquare && legalMoves.moves[i].to == square) return true;
  }
  return false;
}

bool ChessApp::tryMove(const int from, const int to) {
  for (int i = 0; i < legalMoves.count; ++i) {
    const chess::Move& move = legalMoves.moves[i];
    if (move.from != from || move.to != to) continue;
    // Several entries share from/to when promoting; take the queen.
    if ((move.flags & chess::FlagPromotion) != 0 && move.promotion != chess::Queen) continue;
    applyMove(move);
    return true;
  }
  return false;
}

void ChessApp::handleSquareActivated(const int square) {
  if (engineThinking) return;
  if (!gameOver && engineToMove()) return;
  // Confirm still restarts without aiming, for the button-only devices.
  if (gameOver) {
    resetGame();
    return;
  }
  if (square < 0) return;

  if (selectedSquare >= 0 && tryMove(selectedSquare, square)) {
    selectedSquare = -1;
    // Hand off to the engine on the next pass rather than searching here, so
    // this repaint shows the played move and "Thinking" before the search runs.
    // engineToMove() is the guard, not just !gameOver: without it the engine
    // answered in two-player mode too, which is what the first friend-mode
    // screenshot caught.
    if (!gameOver && engineToMove()) engineThinking = true;
    requestUpdate();
    return;
  }

  // Tapping your own piece selects it (and re-tapping deselects); tapping
  // anything else with a selection active clears it.
  const uint8_t piece = position.squares[square];
  if (chess::isColour(piece, position.whiteToMove)) {
    selectedSquare = selectedSquare == square ? -1 : square;
  } else {
    selectedSquare = -1;
  }
  requestUpdate();
}

void ChessApp::playEngineMove() {
  engineThinking = false;
  // Iterative deepening up to a per-level depth, with a node cap as the safety
  // net: a combinatorial position stops early and still returns the best move
  // from the last completed pass rather than stalling the loop.
  static constexpr int kDepthForLevel[3] = {2, 4, 5};
  static constexpr uint32_t kNodeBudgetForLevel[3] = {4000, 20000, 60000};
  // Wall-clock cap per level, keeping the UI responsive while the search still
  // returns the best move from its last completed iterative-deepening pass.
  static constexpr uint32_t kThinkTimeMsForLevel[3] = {800, 1500, 2500};
  // A COPY, and this is the whole of the flicker fix. search() makes and
  // unmakes thousands of moves on whatever position it is handed, and the
  // render task reads `position` straight out of this object while the main
  // task is inside the search. Handed the live board, a repaint drew the
  // middle of the search: a wrong position on screen for as long as the search
  // took, then the real one when the move landed.
  //
  // The one-pass deferral in handleSquareActivated() was written to prevent
  // exactly this and cannot, because requestUpdate() only NOTIFIES the render
  // task. The repaint it asks for is still in flight when the search starts,
  // so deferring by a pass moved the race rather than closing it.
  chess::Position scratch = position;
  const uint32_t now = cp_millis();
  EngineProgress progress{now, now, kThinkTimeMsForLevel[level]};
  const chess::SearchObserver observer{&progress, &pollEngineProgress};
  const chess::SearchResult result =
      chess::search(scratch, kDepthForLevel[level], searchBuffers, kNodeBudgetForLevel[level], &observer);
  char message[80];
  std::snprintf(message, sizeof(message), "engine: %u nodes, score %d%s", static_cast<unsigned>(result.nodes),
                result.score, result.budgetExhausted ? " (capped)" : "");
  cpapp::logDebug("CHESS", message);
  if (!result.hasMove) {
    gameOver = true;
    requestUpdate();
    return;
  }
  applyMove(result.best);
  // Save on the completed pair rather than on every ply: it is the natural
  // resume point, and auto-sleep never runs onExit().
  saveGame();
  requestUpdate();
}

const char* ChessApp::resultText() const {
  if (!gameOver) return "";
  // Named rather than a bare "DRAW". A game that stops on its own needs to say
  // why, or it reads as the app having given up: both of these arrive with no
  // move played and nothing on the board to point at.
  if (drawReason == DrawReason::Repetition) return "DRAW: REPETITION";
  if (drawReason == DrawReason::FiftyMove) return "DRAW: 50 MOVES";
  if (chess::isInCheck(position)) return position.whiteToMove ? "BLACK WINS" : "WHITE WINS";
  return "STALEMATE";
}

const char* ChessApp::statusText() const {
  // At game over the capsule stops reporting and starts acting: the result
  // moves to its own line and the capsule becomes the button.
  if (gameOver) return "PLAY AGAIN";
  if (engineThinking) return "THINKING";
  // Whose check it is does not need saying: the board already shows the turn.
  if (chess::isInCheck(position)) return "CHECK";
  if (!vsComputer()) return position.whiteToMove ? "WHITE TO MOVE" : "BLACK TO MOVE";
  return engineToMove() ? "THINKING" : "YOUR MOVE";
}

// whiteAtBottom() is the reason this app cannot get away with a mode bit. In
// Pass-and-Play it is position.whiteToMove, so the board turns 180 degrees on
// every half-move and every pixel becomes a different square; a rematch flips
// the player's colour and does the same. That is the pixel-to-square map, and
// nothing else in the fork remaps this completely.
//
// The live/dead bit covers the change that arrives without a tap: the engine
// replying on a later pass after your move.
//
// selectedSquare is deliberately absent: select-then-move is every move in the
// game, the select repaints, and hashing it would drop the destination tap.
// The position is absent for the same reason -- it changes on every move and
// does not move which square a pixel is, except through whiteAtBottom(), which
// is hashed above precisely because it does.
uint32_t ChessApp::surfaceMeaning() const {
  uint32_t meaning = paintclock::mixMeaning(paintclock::kMeaningSeed, showingMenu ? 1u : 0u);
  meaning = paintclock::mixMeaning(meaning, showingSettings ? 1u : 0u);
  meaning = paintclock::mixMeaning(meaning, whiteAtBottom() ? 1u : 0u);
  const bool live = !gameOver && !engineThinking && !engineToMove();
  return paintclock::mixMeaning(meaning, live ? 1u : 0u);
}

void ChessApp::handleInput(const cpapp::InputState& input) {
  if (showingMenu) {
    routeStartMenu(input);
    return;
  }

  if (showingSettings) {
    routeSettings(input);
    return;
  }

  if (input.wasReleased(CP_BUTTON_BACK)) {
    leaveBoard();
    return;
  }

  // Deferred by one pass from the move that triggered it, so "THINKING" is on
  // screen before the search starts.
  if (engineThinking) {
    playEngineMove();
    return;
  }

  if (input.wasTapped()) routeBoard(input);
  // No button navigation. The board is pointing, and pointing is fingers.
  // Up and Down are the two side page keys and they page; they do not push
  // things around a board.
}

void ChessApp::routeBoard(const cpapp::InputState& inputState) {
  const int touchX = inputState.touchX;
  const int touchY = inputState.touchY;
  // Chrome first, from the table the last paint filled in. The board's own
  // squares are not components: 64 of them would be 64 interactions, and
  // squareAtPoint() already derives them from the geometry that drew them.
  if (interactionsReady) {
    freeink::ui::InputSnapshot tap;
    tap.touchReleased = true;
    tap.touchX = static_cast<int16_t>(touchX);
    tap.touchY = static_cast<int16_t>(touchY);
    const freeink::ui::ActionEvent event = interactions.route(tap);
    if (event.action == chessui::ActionOpenSettings) {
      showingSettings = true;
      settingsFrom = SettingsFrom::Board;
      menuIndex = 0;
      requestUpdate();
      return;
    }
    if (event.action == chessui::ActionPlayAgain) {
      requestNewGame();
      return;
    }
  }
  // Everything below the chrome is the board. A stray tap on a finished game
  // does nothing, because only the button restarts it.
  if (!gameOver) {
    const int square = squareAtPoint(touchX, touchY);
    if (square >= 0) {
      // Sixty-four squares do not fit the interaction table, so this never
      // reaches route().
      if (!surfaceRevealed()) return;
      handleSquareActivated(square);
    }
  }
}

void ChessApp::drawSquareContents(const BoardGeometry& geometry, const int square) const {
  const int x = geometry.originX + screenColumnOf(square) * geometry.squareSize;
  const int y = geometry.originY + screenRowOf(square) * geometry.squareSize;
  const int size = geometry.squareSize;

  // Dark squares are dithered, never solid. The board repaints on every move,
  // and solid fills at this area are exactly what makes e-ink ghost. This is
  // the ink-budget rule from Toybox.h in its most literal form.
  // The light dither, not the heavy one: at 50% the squares carry nearly as much
  // ink as the pieces, and the board reads as texture competing with the
  // position instead of a surface it sits on.
  const bool darkSquare = ((fileOf(square) + rankOf(square)) & 1) == 0;
  if (darkSquare) target.fill(fui::makeRect(x, y, size, size), fui::Paint::dither(fui::Color::LightGray));

  const uint8_t piece = position.squares[square];
  if (piece != chess::Empty) {
    const int inset = (size - chessart::kPieceSize) / 2;
    // Face to face, the far player is reading the screen from the other end, so
    // their pieces are turned to be upright from where they are sitting. Only
    // there: every other mode has one person looking at it at a time.
    const bool turned = opponent == chessui::Opponent::FaceToFace && chess::isBlack(piece);
    drawPieceAt(target, piece, chessart::kPieceSize, x + inset, y + inset, turned);
  }

  if (showHints && isLegalDestination(square)) {
    if (piece == chess::Empty) {
      // Empty square: a solid dot in the middle. Nothing to hide behind it.
      const int diameter = std::max(8, size / 4);
      target.fill(fui::makeRect(x + (size - diameter) / 2, y + (size - diameter) / 2, diameter, diameter),
                  fui::Paint::solid(fui::Color::Black), static_cast<uint8_t>(diameter / 2));
    } else {
      // Occupied square: mark the corners instead. A dot in the middle of a
      // capture sits on top of the piece, where it vanishes into a solid black
      // silhouette and looks like a blemish on a light one. The corners are
      // free of piece art at every size, so the mark reads on either colour and
      // you can still see what you are taking.
      toybox::cornerMarks(target, fui::makeRect(x, y, size, size), std::max(10, size / 4), toybox::kFrame);
    }
  }
}

void ChessApp::drawCapturedStrip(const int y, const bool capturedFromBlack) const {
  int x = toybox::kMargin;
  for (const uint8_t type : kTrackedTypes) {
    int present = 0;
    for (int square = 0; square < 64; ++square) {
      const uint8_t piece = position.squares[square];
      if (piece != chess::Empty && chess::pieceType(piece) == type && chess::isBlack(piece) == capturedFromBlack) {
        ++present;
      }
    }
    if (type == chess::King) continue;
    const uint8_t piece = static_cast<uint8_t>(type | (capturedFromBlack ? chess::BlackFlag : 0));
    // Pack by real ink width, not by bitmap width. Every small bitmap is 24px
    // but the ink inside ranges from 13px (pawn) to 22px (queen), so a fixed
    // stride that suited pawns made a queen collide with the rook beside it.
    const chessart::SmallInk ink = chessart::kSmallInk[type];
    for (int i = kStartingCount[type] - present; i > 0; --i) {
      drawPieceAt(target, piece, chessart::kSmallPieceSize, x - ink.left, y);
      x += ink.width + kCapturedGap;
    }
  }
}

int ChessApp::statusPillY() const { return target.logicalHeight() - toybox::kMargin - toybox::kPillHeight; }

void ChessApp::drawMoveList(const int top, const int height) const {
  const toybox::FontMetrics metrics = toybox::metricsFor(toybox::fonts::kToybox20);
  const int lineHeight = metrics.capHeight + 16;
  const int lines = height / lineHeight;
  if (lines <= 0) return;

  if (gameOver) {
    // At game over the one thing you need to know is how to start again, and
    // that matters more than reviewing the score sheet.
    toybox::drawCapsCentered(target, fui::FONT_SLOT_BODY, toybox::fonts::kToybox20,
                             (target.logicalWidth() - bodyTextWidth(target, resultText())) / 2,
                             top + height - lineHeight, lineHeight, resultText(), true);
    if (historyCount == 0) return;
  }

  const int usable = gameOver ? lines - 1 : lines;
  if (usable <= 0 || historyCount == 0) return;

  // Show the most recent full moves that fit, starting on a White ply so the
  // columns line up.
  int firstPly = historyCount - usable * 2;
  if (firstPly < 0) firstPly = 0;
  firstPly -= (firstPly + historyBase) % 2;
  if (firstPly < 0) firstPly = 0;

  for (int line = 0; line < usable; ++line) {
    const int ply = firstPly + line * 2;
    if (ply >= historyCount) break;
    char text[40];
    const int moveNumber = (historyBase + ply) / 2 + 1;
    if (ply + 1 < historyCount) {
      snprintf(text, sizeof(text), "%d. %s  %s", moveNumber, history[ply], history[ply + 1]);
    } else {
      snprintf(text, sizeof(text), "%d. %s", moveNumber, history[ply]);
    }
    const int width = bodyTextWidth(target, text);
    toybox::drawCapsCentered(target, fui::FONT_SLOT_BODY, toybox::fonts::kToybox20, (target.logicalWidth() - width) / 2,
                             top + line * lineHeight, lineHeight, text, true);
  }
}

Rect ChessApp::gearRect() const {
  const int size = 40;
  // Centred in the VISIBLE part of the band, the same rule toybox::bandCenterY
  // gives the shelf's folder mark and toy battle's medals: the bezel covers the
  // band's top rows, so centring over the whole band rides high on the panel.
  // Asked for rather than open-coded: the band's height belongs to the chrome.
  return Rect{static_cast<int16_t>(target.logicalWidth() - toybox::kMargin - size),
              static_cast<int16_t>(toybox::bandCenterY(target.deviceContext(), size)), static_cast<int16_t>(size),
              static_cast<int16_t>(size)};
}

void ChessApp::activateMenuRow(const MenuRow row) {
  switch (row) {
    case MenuRow::NewGame:
      showingSettings = false;
      requestNewGame();
      return;
    case MenuRow::TakeBack:
      if (!canTakeBack()) return;
      showingSettings = false;
      takeBack();
      return;
    case MenuRow::Level:
      level = static_cast<uint8_t>((level + 1) % 3);
      break;
    case MenuRow::PlayAs:
      // Edited in place. Closing the overlay is what starts the new game, and
      // the button down there says so, because a tap that silently threw away
      // your game and jumped back to the board left you wondering whether
      // anything had happened at all.
      humanPlaysWhite = !humanPlaysWhite;
      break;
    case MenuRow::Opponent:
      // Three values, cycling. Multiplayer is not one of them: making it a saved
      // preference is what made chess resume a search on every entry.
      opponent = static_cast<chessui::Opponent>((static_cast<int>(opponent) + 1) %
                                                (static_cast<int>(chessui::Opponent::FaceToFace) + 1));
      // The visible row set shrinks against a person, so a selection sitting on
      // a row that just disappeared has to come back into range.
      if (menuIndex >= visibleMenuRows()) menuIndex = visibleMenuRows() - 1;
      break;
    case MenuRow::Hints:
      showHints = !showHints;
      break;
    default:
      return;
  }
  saveSettings();
  requestUpdate();
}

void ChessApp::routeSettings(const cpapp::InputState& inputState) {
  namespace fui = freeink::ui;

  if (inputState.wasReleased(CP_BUTTON_BACK)) {
    closeSettings();
    return;
  }

  // One snapshot, one table, one dispatch: touch, focus and Confirm all arrive
  // as the same semantic action, so a row cannot behave differently depending
  // on which input reached it.
  fui::InputSnapshot input;
  if (inputState.wasTapped()) {
    input.touchReleased = true;
    input.touchX = static_cast<int16_t>(inputState.touchX);
    input.touchY = static_cast<int16_t>(inputState.touchY);
  }
  // No focusNext/focusPrev/confirm. Rows are tapped. Confirm does not exist on
  // this device, so a row selection only a button could open was a dead end.

  if (!input.touchReleased || !interactionsReady) return;

  const fui::ActionEvent event = interactions.route(input);
  if (event.action == chessui::ActionMenuRow) {
    menuIndex = event.value;
    activateMenuRow(menuRowAt(event.value));
    return;
  }
  // The close button, and any tap that hit nothing: off-target taps close, the
  // same as they did before there was a button to hit.
  closeSettings();
}

bool ChessApp::restartPending() const {
  return opponent != startedOpponent || (vsComputer() && humanPlaysWhite != startedHumanWhite);
}

void ChessApp::closeSettings() {
  showingSettings = false;
  // A setting that cannot apply mid-game restarts it, which is what the close
  // button has been saying it would do.
  if (restartPending()) requestNewGame();
  if (settingsFrom == SettingsFrom::Menu) {
    goToMenu();
    return;
  }
  requestUpdate();
}

chessui::SettingsModel ChessApp::settingsModel() const {
  chessui::SettingsModel model;
  model.fromMenu = settingsFrom == SettingsFrom::Menu;
  model.opponent = opponent;
  model.humanPlaysWhite = humanPlaysWhite;
  model.showHints = showHints;
  model.level = level;
  model.canTakeBack = canTakeBack();
  model.restartPending = restartPending();
  model.selected = menuIndex;
  return model;
}

void ChessApp::drawSettings() {
  namespace fui = freeink::ui;

  target.fill(target.deviceContext().screen(), fui::Paint::solid(fui::Color::White));
  const fui::InputSnapshot noInput{};
  interactionsReady = false;
  toybox::Frame frame(target, target.deviceContext(), noInput, interactions);
  toybox::Screen screen(frame);
  chessui::buildSettings(screen, settingsModel());
  interactionsReady = true;
  toybox::reportOverflow(interactions, "Chess settings");
}

void ChessApp::render() {
  namespace fui = freeink::ui;
  if (showingMenu) {
    drawStartMenu();
    cpapp::present(CP_REFRESH_FAST);
    return;
  }

  if (showingSettings) {
    drawSettings();
    cpapp::present(CP_REFRESH_FAST);
    return;
  }

  target.fill(target.deviceContext().screen(), fui::Paint::solid(fui::Color::White));

  const fui::InputSnapshot noInput{};
  interactionsReady = false;
  toybox::Frame frame(target, target.deviceContext(), noInput, interactions);
  toybox::Screen screen(frame);

  chessui::BoardModel chrome;
  chrome.status = statusText();
  chrome.gameOver = gameOver;
  // Everything the SDK can own: the header band, the status capsule, and the
  // rect left over. The board itself is drawn into that rect below, which is
  // the split FreeInkUI documents for app-specific surfaces.
  chessui::buildBoardChrome(screen, chrome);

  // The move number used to live here, but it is already in the move list, and
  // a way into settings is worth more than repeating it. The gear stays
  // procedural (no asset to keep in step with the piece set), so it draws
  // itself and registers its own target from the same rect: a 40px gear is
  // smaller than a fingertip, so the target is that rect grown to the corner,
  // not the icon inflated.
  const Rect gearBox = gearRect();
  toybox::gear(target, gearBox, false);
  const int gearHitX = gearBox.x - toybox::kGutter;
  const fui::Rect band = toybox::headerBandRect(screen);
  frame.hit(fui::makeRect(gearHitX, band.y, band.width - gearHitX, band.height), chessui::ActionOpenSettings);

  const BoardGeometry geometry = boardGeometry();
  const int boardSize = geometry.squareSize * 8;
  for (int square = 0; square < 64; ++square) {
    drawSquareContents(geometry, square);
  }
  {
    // Corner brackets: the cartridge look is doubled lines and hard corners.
    const int outer = toybox::kBoardFrame + 8;
    const int arm = 34;
    const int bx = geometry.originX - outer;
    const int by = geometry.originY - outer;
    const int bw = boardSize + 2 * outer;
    for (int corner = 0; corner < 4; ++corner) {
      const int cx = (corner & 1) ? bx + bw - arm : bx;
      const int cy = (corner & 2) ? by + bw - 3 : by;
      target.fill(fui::makeRect(cx, cy, arm, 3), fui::Paint::solid(fui::Color::Black));
      target.fill(fui::makeRect((corner & 1) ? bx + bw - 3 : bx, (corner & 2) ? by + bw - arm : by, 3, arm),
                  fui::Paint::solid(fui::Color::Black));
    }
  }

  // The selection frame is drawn OUTSIDE its square, so it overlaps the
  // neighbours. That means it has to come after every square is painted:
  // drawn inside drawSquareContents it was overdrawn by whichever adjacent
  // square happened to be rendered later, leaving a broken rectangle.
  if (selectedSquare >= 0) {
    const int sx = geometry.originX + screenColumnOf(selectedSquare) * geometry.squareSize;
    const int sy = geometry.originY + screenRowOf(selectedSquare) * geometry.squareSize;
    target.stroke(fui::makeRect(sx - toybox::kFrame, sy - toybox::kFrame, geometry.squareSize + 2 * toybox::kFrame,
                                geometry.squareSize + 2 * toybox::kFrame),
                  fui::Paint::solid(fui::Color::Black), static_cast<uint8_t>(toybox::kFrame));
  }

  // The frame sits outside the squares so it never eats a rank.
  target.stroke(fui::makeRect(geometry.originX - toybox::kBoardFrame, geometry.originY - toybox::kBoardFrame,
                              boardSize + 2 * toybox::kBoardFrame, boardSize + 2 * toybox::kBoardFrame),
                fui::Paint::solid(fui::Color::Black), static_cast<uint8_t>(toybox::kBoardFrame));

  // Black's losses sit above the board and White's below, so each side's spoils
  // appear on the side that took them.
  drawCapturedStrip(geometry.originY - toybox::kBoardFrame - toybox::kGutter - chessart::kSmallPieceSize, true);
  drawCapturedStrip(geometry.originY + boardSize + toybox::kBoardFrame + toybox::kGutter, false);

  // Solid only when the game is over: that transition warrants a full refresh
  // anyway, so the ink is free and the contrast is the payoff.
  const int statusY = statusPillY();
  const int listTop =
      geometry.originY + boardSize + toybox::kFrame + toybox::kGutter + chessart::kSmallPieceSize + toybox::kGutter;
  drawMoveList(listTop, statusY - listTop - toybox::kGutter);
  interactionsReady = true;
  toybox::reportOverflow(interactions, "Chess board");
  surfaceGate.noteBuilt(surfaceMeaning());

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

  fui::DisplayTarget displayTarget(framebuffer, static_cast<int16_t>(width), static_cast<int16_t>(height),
                                   static_cast<int16_t>(stride));
  displayTarget.setFont(fui::FONT_SLOT_SMALL, toybox::fonts::kToybox10);
  displayTarget.setFont(fui::FONT_SLOT_BODY, toybox::fonts::kToybox20);
  displayTarget.setFont(fui::FONT_SLOT_TITLE, toybox::fonts::kToybox30);
  // Preserve the built-in app's startup check of the three Jersey cuts.
  toybox::verifyCutMetrics(toybox::fonts::kToybox10, toybox::kTileCut, "toybox_10");
  toybox::verifyCutMetrics(toybox::fonts::kToybox20, toybox::kUiCut, "toybox_20");
  toybox::verifyCutMetrics(toybox::fonts::kToybox30, toybox::kDisplayCut, "toybox_30");

  ChessApp* app = new (std::nothrow) ChessApp(displayTarget);
  if (app == nullptr) {
    cpapp::logError("CHESS", "Out of memory starting Chess");
    cp_request_exit(1);
    return 1;
  }
  const int result = app->run();
  delete app;
  return result;
}
