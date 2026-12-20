#pragma once

// Backgammon opponent AI.
//
// Three levels over the same legal move generator:
//   Easy   - a random legal turn (still plays the dice legally).
//   Normal - one-ply static evaluation: race, blocks, blots and shots.
//   Hard   - static shortlist refined by an opponent reply expected over all
//            21 dice outcomes, bounded by a time budget.
//
// No heap inside the search: the caller owns AiWorkspace and hands in a yield /
// deadline callback so the app worker can keep the task watchdog happy.

#include <cstdint>

#include "BackgammonCore.h"

namespace backgammon {

enum class Difficulty : uint8_t { Easy = 0, Normal = 1, Hard = 2 };
constexpr int kDifficultyCount = 3;

inline constexpr Difficulty nextDifficulty(const Difficulty d) {
  return static_cast<Difficulty>((static_cast<int>(d) + 1) % kDifficultyCount);
}

const char* difficultyName(Difficulty difficulty);

struct AiWorkspace {
  TurnWorkspace turn;
  Board results[kMaxTurnResults];
  Board replyResults[kMaxTurnResults];
  MovePlan resultPlans[kMaxTurnResults];
};

struct AiObserver {
  void* context = nullptr;
  // Called between search steps. Returns true when the caller wants the search
  // to stop early (time budget expired). May yield to the scheduler.
  bool (*shouldStop)(void*) = nullptr;
};

struct AiChoice {
  bool hasMove = false;
  Board board{};
  MovePlan plan{};
  int score = 0;
  uint8_t usedDice = 0;
};

// Static board evaluation from `me`'s perspective. Positive is better for me.
int evaluateBoard(const Board& board, Player me);

bool chooseMove(const Board& board, Player me, const uint8_t* dice, int diceCount, Difficulty difficulty, uint32_t& rng,
                AiWorkspace& workspace, const AiObserver& observer, AiChoice& out);

}  // namespace backgammon
