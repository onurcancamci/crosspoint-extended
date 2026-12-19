#include <gtest/gtest.h>

#include <memory>

#include "BackgammonAI.h"
#include "BackgammonCore.h"

namespace bg = backgammon;

namespace {

struct BoardCounts {
  int white = 0;
  int black = 0;
};

BoardCounts totalCheckers(const bg::Board& board) {
  BoardCounts counts;
  for (int i = 0; i < bg::kPoints; ++i) {
    if (board.points[i] > 0) counts.white += board.points[i];
    if (board.points[i] < 0) counts.black -= board.points[i];
  }
  counts.white += board.bar[0] + board.off[0];
  counts.black += board.bar[1] + board.off[1];
  return counts;
}

bool containsBoard(const bg::Board* boards, int count, const bg::Board& target) {
  for (int i = 0; i < count; ++i) {
    if (bg::boardEquals(boards[i], target)) return true;
  }
  return false;
}

struct StopAfter {
  int calls = 0;
  int limit = 0;
};

bool stopWhenLimit(void* raw) {
  auto* state = static_cast<StopAfter*>(raw);
  ++state->calls;
  return state->calls > state->limit;
}

}  // namespace

TEST(BackgammonCore, StartPositionIsStandard) {
  bg::Board board;
  bg::setStartPosition(board);
  const BoardCounts counts = totalCheckers(board);
  EXPECT_EQ(counts.white, 15);
  EXPECT_EQ(counts.black, 15);
  EXPECT_EQ(bg::pipCount(board, bg::Player::White), 167);
  EXPECT_EQ(bg::pipCount(board, bg::Player::Black), 167);
  EXPECT_FALSE(bg::hasWon(board, bg::Player::White));
  EXPECT_FALSE(bg::hasWon(board, bg::Player::Black));
}

TEST(BackgammonCore, BarEntryRespectsBlocksAndHits) {
  bg::Board board{};
  board.bar[0] = 1;
  board.points[23] = -1;  // black blot on point 24
  bg::Move moves[bg::kMaxSingleMoves];
  int count = bg::generateSingleMoves(board, bg::Player::White, 1, moves, bg::kMaxSingleMoves);
  ASSERT_EQ(count, 1);
  EXPECT_EQ(moves[0].from, bg::kBarSource);
  EXPECT_EQ(moves[0].to, 23);

  bg::applyMove(board, bg::Player::White, moves[0]);
  EXPECT_EQ(board.bar[0], 0);
  EXPECT_EQ(board.bar[1], 1);
  EXPECT_EQ(board.points[23], 1);

  board.points[22] = -2;  // black block on point 23
  board.bar[0] = 1;
  count = bg::generateSingleMoves(board, bg::Player::White, 2, moves, bg::kMaxSingleMoves);
  EXPECT_EQ(count, 0);
}

TEST(BackgammonCore, HittingSendsBlotToBar) {
  bg::Board board{};
  board.points[5] = 1;
  board.points[3] = -1;
  bg::Move moves[bg::kMaxSingleMoves];
  const int count = bg::generateSingleMoves(board, bg::Player::White, 2, moves, bg::kMaxSingleMoves);
  ASSERT_EQ(count, 1);
  bg::applyMove(board, bg::Player::White, moves[0]);
  EXPECT_EQ(board.points[3], 1);
  EXPECT_EQ(board.bar[1], 1);
  EXPECT_EQ(board.points[5], 0);
}

TEST(BackgammonCore, BearingOffObeysExactAndFurthestRules) {
  bg::Board board{};
  board.off[0] = 14;
  board.points[2] = 1;  // point 3: distance 3
  bg::Move moves[bg::kMaxSingleMoves];
  ASSERT_EQ(bg::generateSingleMoves(board, bg::Player::White, 3, moves, bg::kMaxSingleMoves), 1);
  EXPECT_EQ(moves[0].to, bg::kOffTarget);
  ASSERT_EQ(bg::generateSingleMoves(board, bg::Player::White, 5, moves, bg::kMaxSingleMoves), 1);
  EXPECT_EQ(moves[0].to, bg::kOffTarget);
  const int lowCount = bg::generateSingleMoves(board, bg::Player::White, 2, moves, bg::kMaxSingleMoves);
  for (int i = 0; i < lowCount; ++i) EXPECT_NE(moves[i].to, bg::kOffTarget);

  board.points[4] = 1;  // point 5: distance 5
  // With a checker further from the tray, die 5 cannot bear off point 3 with 5
  // but can bear off point 5 exactly.
  const int count = bg::generateSingleMoves(board, bg::Player::White, 5, moves, bg::kMaxSingleMoves);
  ASSERT_EQ(count, 1);
  EXPECT_EQ(moves[0].from, 4);
  // Die 6 cannot bear off either because point 5 is further out than point 3
  // and 6 does not equal its distance ... actually 6 > 5 and point 5 is the
  // furthest, so point 5 may bear off with 6.
  ASSERT_EQ(bg::generateSingleMoves(board, bg::Player::White, 6, moves, bg::kMaxSingleMoves), 1);
  EXPECT_EQ(moves[0].from, 4);
  EXPECT_EQ(moves[0].to, bg::kOffTarget);
}

TEST(BackgammonCore, MustUseBothDiceOrHigherDie) {
  auto workspace = std::unique_ptr<bg::TurnWorkspace>(new bg::TurnWorkspace);
  bg::Board board{};
  board.points[10] = 1;  // white checker at point 11
  board.points[4] = -2;  // black block at point 5
  board.points[8] = 0;
  uint8_t dice[4] = {};
  int diceCount = 0;
  bg::makeDice(2, 4, dice, diceCount);

  bg::Move firstMoves[bg::kMaxFirstMoves];
  const bg::TurnOutcome outcome = bg::generateTurn(board, bg::Player::White, dice, diceCount, *workspace, firstMoves,
                                                   bg::kMaxFirstMoves, nullptr, 0);
  EXPECT_EQ(outcome.maxUsed, 1);
  ASSERT_EQ(outcome.firstMoveCount, 1);
  EXPECT_EQ(firstMoves[0].die, 4);
  EXPECT_EQ(firstMoves[0].to, 6);

  // Block the higher die destination: only the lower die is playable, so it is
  // allowed even though a 4 exists in the roll.
  board.points[6] = -2;
  const bg::TurnOutcome lowerOnly = bg::generateTurn(board, bg::Player::White, dice, diceCount, *workspace, firstMoves,
                                                     bg::kMaxFirstMoves, nullptr, 0);
  EXPECT_EQ(lowerOnly.maxUsed, 1);
  ASSERT_EQ(lowerOnly.firstMoveCount, 1);
  EXPECT_EQ(firstMoves[0].die, 2);
}

TEST(BackgammonCore, DoublesPlayAllFourDice) {
  auto workspace = std::unique_ptr<bg::TurnWorkspace>(new bg::TurnWorkspace);
  bg::Board board{};
  board.points[10] = 1;
  uint8_t dice[4] = {};
  int diceCount = 0;
  bg::makeDice(2, 2, dice, diceCount);
  ASSERT_EQ(diceCount, 4);
  bg::Board results[8];
  const bg::TurnOutcome outcome =
      bg::generateTurn(board, bg::Player::White, dice, diceCount, *workspace, nullptr, 0, results, 8);
  EXPECT_EQ(outcome.maxUsed, 4);
  ASSERT_EQ(outcome.resultCount, 1);
  EXPECT_EQ(results[0].points[2], 1);
}

TEST(BackgammonCore, TurnResultsAreValidAndUnique) {
  auto workspace = std::unique_ptr<bg::TurnWorkspace>(new bg::TurnWorkspace);
  auto results = std::unique_ptr<bg::Board[]>(new bg::Board[bg::kMaxTurnResults]);
  auto plans = std::unique_ptr<bg::MovePlan[]>(new bg::MovePlan[bg::kMaxTurnResults]);
  bg::Board board;
  bg::setStartPosition(board);
  uint8_t dice[4] = {};
  int diceCount = 0;
  bg::makeDice(6, 5, dice, diceCount);
  const bg::TurnOutcome outcome = bg::generateTurn(board, bg::Player::White, dice, diceCount, *workspace, nullptr, 0,
                                                   results.get(), bg::kMaxTurnResults, plans.get());
  EXPECT_FALSE(outcome.overflowed);
  EXPECT_EQ(outcome.maxUsed, 2);
  EXPECT_GT(outcome.resultCount, 0);
  for (int i = 0; i < outcome.resultCount; ++i) {
    const BoardCounts counts = totalCheckers(results[i]);
    EXPECT_EQ(counts.white, 15);
    EXPECT_EQ(counts.black, 15);
    ASSERT_EQ(plans[i].count, outcome.maxUsed);
    bg::Board replayed = board;
    for (int m = 0; m < plans[i].count; ++m) {
      bg::applyMove(replayed, bg::Player::White, plans[i].moves[m]);
    }
    EXPECT_TRUE(bg::boardEquals(replayed, results[i])) << "plan does not reach result " << i;
    for (int j = i + 1; j < outcome.resultCount; ++j) {
      EXPECT_FALSE(bg::boardEquals(results[i], results[j])) << "duplicate result " << i << " vs " << j;
    }
  }
}

TEST(BackgammonCore, MergedMovesCombineDiceForOneChecker) {
  bg::Board board{};
  board.points[10] = 1;  // white checker at point 11
  uint8_t dice[4] = {};
  int diceCount = 0;
  bg::makeDice(3, 1, dice, diceCount);
  bg::MovePlan plans[8];
  const int count = bg::generateMergedMoves(board, bg::Player::White, dice, diceCount, 10, plans, 8);
  const bg::MovePlan* destination = nullptr;
  for (int i = 0; i < count; ++i) {
    if (plans[i].to == 6) destination = &plans[i];
  }
  ASSERT_NE(destination, nullptr);
  EXPECT_EQ(destination->count, 2);
  for (int m = 0; m < destination->count; ++m) {
    bg::applyMove(board, bg::Player::White, destination->moves[m]);
  }
  EXPECT_EQ(board.points[10], 0);
  EXPECT_EQ(board.points[6], 1);
}

TEST(BackgammonCore, MergedMovesRespectBlocks) {
  bg::Board board{};
  board.points[10] = 1;  // white checker at point 11
  board.points[9] = -2;  // block the 1-step intermediate point
  board.points[7] = -2;  // block the 3-step intermediate point
  uint8_t dice[4] = {};
  int diceCount = 0;
  bg::makeDice(3, 1, dice, diceCount);
  bg::MovePlan plans[8];
  int count = bg::generateMergedMoves(board, bg::Player::White, dice, diceCount, 10, plans, 8);
  for (int i = 0; i < count; ++i) EXPECT_NE(plans[i].to, 6);

  board.points[9] = 0;  // only the 3-then-1 route remains open
  count = bg::generateMergedMoves(board, bg::Player::White, dice, diceCount, 10, plans, 8);
  bool found = false;
  for (int i = 0; i < count; ++i) {
    if (plans[i].to == 6) found = true;
  }
  EXPECT_TRUE(found);
}

TEST(BackgammonCore, MergedMovesCanBearOffWithBothDice) {
  bg::Board board{};
  board.off[0] = 14;
  board.points[3] = 1;  // point 4, four pips from bearing off
  uint8_t dice[4] = {};
  int diceCount = 0;
  bg::makeDice(3, 1, dice, diceCount);
  bg::MovePlan plans[8];
  const int count = bg::generateMergedMoves(board, bg::Player::White, dice, diceCount, 3, plans, 8);
  const bg::MovePlan* offPlan = nullptr;
  for (int i = 0; i < count; ++i) {
    if (plans[i].to == bg::kOffTarget) offPlan = &plans[i];
  }
  ASSERT_NE(offPlan, nullptr);
  for (int m = 0; m < offPlan->count; ++m) bg::applyMove(board, bg::Player::White, offPlan->moves[m]);
  EXPECT_EQ(board.off[0], 15);
  EXPECT_EQ(board.points[3], 0);
}

TEST(BackgammonAI, EvaluationIsSymmetric) {
  bg::Board board;
  bg::setStartPosition(board);
  EXPECT_EQ(bg::evaluateBoard(board, bg::Player::White), -bg::evaluateBoard(board, bg::Player::Black));

  board.points[23] = 0;
  board.points[0] = 0;
  board.off[0] = 2;
  EXPECT_EQ(bg::evaluateBoard(board, bg::Player::White), -bg::evaluateBoard(board, bg::Player::Black));
}

TEST(BackgammonAI, NormalTakesWinningBearOff) {
  auto workspace = std::unique_ptr<bg::AiWorkspace>(new bg::AiWorkspace);
  bg::Board board{};
  board.off[0] = 14;
  board.points[2] = 1;
  uint8_t dice[4] = {};
  int diceCount = 0;
  bg::makeDice(3, 2, dice, diceCount);
  uint32_t rng = 12345;
  bg::AiChoice choice;
  ASSERT_TRUE(
      bg::chooseMove(board, bg::Player::White, dice, diceCount, bg::Difficulty::Normal, rng, *workspace, {}, choice));
  EXPECT_TRUE(choice.hasMove);
  EXPECT_TRUE(bg::hasWon(choice.board, bg::Player::White));
  ASSERT_EQ(choice.plan.count, 2);
  bg::Board replayed = board;
  for (int m = 0; m < choice.plan.count; ++m) {
    bg::applyMove(replayed, bg::Player::White, choice.plan.moves[m]);
  }
  EXPECT_TRUE(bg::boardEquals(replayed, choice.board));
}

TEST(BackgammonAI, AllDifficultiesReturnLegalMoves) {
  auto workspace = std::unique_ptr<bg::AiWorkspace>(new bg::AiWorkspace);
  auto resultSet = std::unique_ptr<bg::Board[]>(new bg::Board[bg::kMaxTurnResults]);
  bg::Board board;
  bg::setStartPosition(board);
  uint8_t dice[4] = {};
  int diceCount = 0;
  bg::makeDice(4, 4, dice, diceCount);
  const bg::TurnOutcome legal = bg::generateTurn(board, bg::Player::White, dice, diceCount, workspace->turn, nullptr, 0,
                                                 resultSet.get(), bg::kMaxTurnResults);
  ASSERT_GT(legal.resultCount, 0);

  for (const bg::Difficulty difficulty : {bg::Difficulty::Easy, bg::Difficulty::Normal, bg::Difficulty::Hard}) {
    uint32_t rng = 0xC0FFEEu + static_cast<uint32_t>(difficulty);
    bg::AiChoice choice;
    bg::AiObserver noStop{};
    StopAfter after{0, 2};
    bg::AiObserver stopEarly{&after, &stopWhenLimit};
    const bg::AiObserver& observer = difficulty == bg::Difficulty::Hard ? stopEarly : noStop;
    ASSERT_TRUE(
        bg::chooseMove(board, bg::Player::White, dice, diceCount, difficulty, rng, *workspace, observer, choice))
        << "difficulty " << static_cast<int>(difficulty);
    EXPECT_TRUE(choice.hasMove);
    EXPECT_TRUE(containsBoard(resultSet.get(), legal.resultCount, choice.board));
    EXPECT_EQ(totalCheckers(choice.board).white, 15);
    EXPECT_EQ(totalCheckers(choice.board).black, 15);
    ASSERT_GT(choice.plan.count, 0);
    EXPECT_EQ(choice.plan.count, choice.usedDice);
    bg::Board replayed = board;
    for (int m = 0; m < choice.plan.count; ++m) {
      bg::applyMove(replayed, bg::Player::White, choice.plan.moves[m]);
    }
    EXPECT_TRUE(bg::boardEquals(replayed, choice.board)) << "difficulty " << static_cast<int>(difficulty);
  }
}

TEST(BackgammonAI, HardEvaluatesSmallPositionWithoutStopping) {
  auto workspace = std::unique_ptr<bg::AiWorkspace>(new bg::AiWorkspace);
  bg::Board board{};
  board.points[10] = 1;
  board.points[4] = -2;
  uint8_t dice[4] = {};
  int diceCount = 0;
  bg::makeDice(2, 4, dice, diceCount);
  uint32_t rng = 7;
  bg::AiChoice choice;
  bg::AiObserver noStop{};
  ASSERT_TRUE(
      bg::chooseMove(board, bg::Player::White, dice, diceCount, bg::Difficulty::Hard, rng, *workspace, noStop, choice));
  EXPECT_TRUE(choice.hasMove);
  EXPECT_EQ(choice.board.points[6], 1);
}
