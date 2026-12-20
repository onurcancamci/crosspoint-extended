#pragma once

// Backgammon rules for the standalone SD-card app.
//
// One board, two players, and the standard move rules: dice, bar entry,
// hitting, blocks, bearing off, doubles, and the "use both dice if possible /
// higher die if only one" obligation. No heap allocation happens in the rules;
// the caller owns the TurnWorkspace scratch.

#include <cstdint>

namespace backgammon {

enum class Player : uint8_t { White = 0, Black = 1 };
constexpr int kPlayerCount = 2;

inline constexpr Player otherPlayer(const Player p) { return p == Player::White ? Player::Black : Player::White; }

constexpr int kPoints = 24;
constexpr int kBarSource = -1;  // Move::from when a checker leaves the bar
constexpr int kOffTarget = -1;  // Move::to when a checker bears off
constexpr int kNoSelection = -2;

struct Board {
  // Positive is White, negative is Black. Indices 0..23 are points 1..24.
  int8_t points[kPoints];
  uint8_t bar[kPlayerCount];
  uint8_t off[kPlayerCount];
};

struct Move {
  int8_t from = kBarSource;
  int8_t to = kOffTarget;
  uint8_t die = 0;
};

inline bool sameMove(const Move& a, const Move& b) { return a.from == b.from && a.to == b.to && a.die == b.die; }

constexpr int kMaxSingleMoves = 32;
constexpr int kMaxFirstMoves = 96;
constexpr int kMaxTurnStates = 4096;
constexpr int kMaxTurnResults = 2048;
constexpr int kMaxPlanMoves = 4;

struct MovePlan {
  int8_t from = kNoSelection;
  int8_t to = kNoSelection;
  uint8_t count = 0;
  Move moves[kMaxPlanMoves] = {};
};

// Scratch for one full-turn rollout. Kept out of the app stack: two state
// arrays plus the dedupe table are a few hundred KB.
struct TurnState {
  Board board{};
  uint8_t dice[4] = {};
  uint8_t diceCount = 0;
  Move firstMove{};
  Move moves[kMaxPlanMoves] = {};
  uint8_t moveCount = 0;
  uint32_t key = 0;
};

struct TurnWorkspace {
  TurnState statesA[kMaxTurnStates];
  TurnState statesB[kMaxTurnStates];
  int32_t table[kMaxTurnStates * 2];
};

struct TurnOutcome {
  uint8_t maxUsed = 0;
  int firstMoveCount = 0;
  int resultCount = 0;
  bool overflowed = false;
};

void setStartPosition(Board& board);
bool hasChecker(const Board& board, int point, Player player);
int checkerCount(const Board& board, int point, Player player);
int pipCount(const Board& board, Player player);
bool hasWon(const Board& board, Player player);
bool boardEquals(const Board& a, const Board& b);
uint32_t boardHash(const Board& board);

// Generates the legal moves with one die. Returns the number written to out.
int generateSingleMoves(const Board& board, Player player, uint8_t die, Move* out, int maxOut);
void applyMove(Board& board, Player player, const Move& move);

// Dice helpers. `makeDice` stores a roll sorted descending, expanding doubles
// to four copies. `rollDie` is a small xorshift32 source; seed must be non-zero.
void sortDice(uint8_t* dice, int count);
void makeDice(uint8_t d1, uint8_t d2, uint8_t* dice, int& count);
uint8_t rollDie(uint32_t& rng);

// Enumerates legal multi-die moves of the checker at `source` using two or
// more of the supplied dice in sequence. Each plan records the exact single
// moves (including intermediate hits/blocks) so the UI can apply it at once.
int generateMergedMoves(const Board& board, Player player, const uint8_t* dice, int diceCount, int source,
                        MovePlan* out, int maxOut);

// Enumerates the legal turn. Returns maxUsed = how many dice the player is
// obliged to play (0 means pass). `firstMoves` receives the legal first moves
// from that obligation; `results` receives unique resulting boards, and when
// `resultPlans` is supplied it receives one legal move sequence per result.
// Pass null for whichever list is not needed. `results` is only complete when
// kMaxTurnResults is not exceeded; that cap is far above real positions.
TurnOutcome generateTurn(const Board& board, Player player, const uint8_t* dice, int diceCount, TurnWorkspace& work,
                         Move* firstMoves, int maxFirstMoves, Board* results, int maxResults,
                         MovePlan* resultPlans = nullptr);

// True when the player has no legal move with the given dice.
bool hasAnyMove(const Board& board, Player player, const uint8_t* dice, int diceCount, TurnWorkspace& work);

}  // namespace backgammon
