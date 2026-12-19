#include "BackgammonAI.h"

namespace backgammon {
namespace {

constexpr int kWinScore = 100000;

bool stopped(const AiObserver& observer) {
  return observer.shouldStop != nullptr && observer.shouldStop(observer.context);
}

int shotsAt(const Board& board, Player owner, int point) {
  const Player hunter = otherPlayer(owner);
  int shots = 0;
  if (owner == Player::White) {
    // Black moves up the board toward 24 (increasing indices).
    for (int die = 1; die <= 6; ++die) {
      const int source = point - die;
      if (source >= 0 && source < kPoints) shots += checkerCount(board, source, hunter);
    }
    // Black enters from the bar into White's home board (points 1..6).
    if (point >= 0 && point < 6 && board.bar[static_cast<int>(hunter)] > 0) {
      shots += board.bar[static_cast<int>(hunter)];
    }
  } else {
    // White moves down the board toward 1 (decreasing indices).
    for (int die = 1; die <= 6; ++die) {
      const int source = point + die;
      if (source >= 0 && source < kPoints) shots += checkerCount(board, source, hunter);
    }
    // White enters from the bar into Black's home board (points 19..24).
    if (point >= 18 && point < kPoints && board.bar[static_cast<int>(hunter)] > 0) {
      shots += board.bar[static_cast<int>(hunter)];
    }
  }
  return shots > 6 ? 6 : shots;
}

bool isHomePoint(Player player, int point) {
  return player == Player::White ? (point >= 0 && point < 6) : (point >= 18 && point < kPoints);
}

bool isOpponentHomePoint(Player player, int point) { return isHomePoint(otherPlayer(player), point); }

int staticEval(const Board& board, Player me) {
  if (hasWon(board, me)) return kWinScore;
  if (hasWon(board, otherPlayer(me))) return -kWinScore;

  const Player opponent = otherPlayer(me);
  int score = (pipCount(board, opponent) - pipCount(board, me)) * 12;
  score +=
      (static_cast<int>(board.off[static_cast<int>(me)]) - static_cast<int>(board.off[static_cast<int>(opponent)])) *
      60;
  score +=
      (static_cast<int>(board.bar[static_cast<int>(opponent)]) - static_cast<int>(board.bar[static_cast<int>(me)])) *
      180;

  int ownMade = 0;
  int oppMade = 0;
  for (int i = 0; i < kPoints; ++i) {
    const int white = checkerCount(board, i, Player::White);
    const int black = checkerCount(board, i, Player::Black);
    if (white >= 2) ++ownMade;
    if (black >= 2) ++oppMade;

    for (int side = 0; side < kPlayerCount; ++side) {
      const Player player = static_cast<Player>(side);
      const int count = player == Player::White ? white : black;
      if (count == 0) continue;
      const int sign = player == me ? 1 : -1;
      if (count >= 2) {
        score += sign * 18;
        if (isHomePoint(player, i)) score += sign * 12;
        if (isOpponentHomePoint(player, i)) score += sign * 8;
      }
      if (count > 5) score -= sign * (count - 5) * 8;
      if (count == 1) {
        const int shots = shotsAt(board, player, i);
        int danger = 20 + shots * 15;
        if (isOpponentHomePoint(player, i)) danger += 10;
        if (isHomePoint(player, i)) danger -= 4;
        score -= sign * danger;
      }
    }
  }

  // Adjacent made points form blocks; only count them for the side that owns
  // them so the evaluation stays symmetric.
  for (int side = 0; side < kPlayerCount; ++side) {
    const Player player = static_cast<Player>(side);
    const int sign = player == me ? 1 : -1;
    for (int i = 0; i < kPoints - 1; ++i) {
      if (checkerCount(board, i, player) >= 2 && checkerCount(board, i + 1, player) >= 2) score += sign * 7;
    }
  }

  // A checker in the opponent's home board is an anchor, worth keeping when it
  // is not exposed; a checker still deep in the opponent's board is not a
  // problem yet, so no extra term for that.
  (void)ownMade;
  (void)oppMade;
  return score;
}

void sortByScoreDesc(int* indices, int* scores, int count) {
  for (int i = 1; i < count; ++i) {
    const int index = indices[i];
    const int score = scores[i];
    int j = i;
    while (j > 0 && scores[j - 1] < score) {
      indices[j] = indices[j - 1];
      scores[j] = scores[j - 1];
      --j;
    }
    indices[j] = index;
    scores[j] = score;
  }
}

}  // namespace

const char* difficultyName(Difficulty difficulty) {
  switch (difficulty) {
    case Difficulty::Easy:
      return "EASY";
    case Difficulty::Normal:
      return "NORMAL";
    case Difficulty::Hard:
      return "HARD";
  }
  return "NORMAL";
}

int evaluateBoard(const Board& board, Player me) { return staticEval(board, me); }

bool chooseMove(const Board& board, Player me, const uint8_t* dice, int diceCount, Difficulty difficulty, uint32_t& rng,
                AiWorkspace& workspace, const AiObserver& observer, AiChoice& out) {
  out.hasMove = false;
  out.board = Board{};
  out.plan.from = kNoSelection;
  out.plan.to = kNoSelection;
  out.plan.count = 0;
  out.score = 0;
  out.usedDice = 0;
  const TurnOutcome outcome = generateTurn(board, me, dice, diceCount, workspace.turn, nullptr, 0, workspace.results,
                                           kMaxTurnResults, workspace.resultPlans);
  if (outcome.maxUsed == 0 || outcome.resultCount <= 0) return false;

  out.hasMove = true;
  out.usedDice = outcome.maxUsed;
  const int count = outcome.resultCount;

  if (difficulty == Difficulty::Easy) {
    if (rng == 0) rng = 0x9E3779B9u;
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    const int pick = static_cast<int>(rng % static_cast<uint32_t>(count));
    out.board = workspace.results[pick];
    out.plan = workspace.resultPlans[pick];
    out.score = evaluateBoard(out.board, me);
    return true;
  }

  int bestIndex = 0;
  int bestScore = -2000000000;
  for (int i = 0; i < count; ++i) {
    const int score = evaluateBoard(workspace.results[i], me);
    if (score > bestScore) {
      bestScore = score;
      bestIndex = i;
    }
  }
  out.board = workspace.results[bestIndex];
  out.plan = workspace.resultPlans[bestIndex];
  out.score = bestScore;

  if (difficulty != Difficulty::Hard) return true;
  if (bestScore >= kWinScore) return true;
  if (stopped(observer)) return true;

  // Shortlist the static leaders, then score each against the opponent's best
  // reply averaged over the 21 distinct rolls.
  constexpr int kMaxCandidates = 5;
  int candidateIndices[kMaxCandidates] = {};
  int candidateScores[kMaxCandidates] = {};
  int candidateCount = 0;
  for (int i = 0; i < count; ++i) {
    const int score = evaluateBoard(workspace.results[i], me);
    if (candidateCount < kMaxCandidates) {
      candidateIndices[candidateCount] = i;
      candidateScores[candidateCount] = score;
      ++candidateCount;
      sortByScoreDesc(candidateIndices, candidateScores, candidateCount);
    } else if (score > candidateScores[kMaxCandidates - 1]) {
      candidateIndices[kMaxCandidates - 1] = i;
      candidateScores[kMaxCandidates - 1] = score;
      sortByScoreDesc(candidateIndices, candidateScores, kMaxCandidates);
    }
  }

  const Player opponent = otherPlayer(me);
  int bestHardScore = -2000000000;
  bool haveHardResult = false;
  int hardBestIndex = bestIndex;
  for (int candidate = 0; candidate < candidateCount; ++candidate) {
    if (stopped(observer)) break;
    const Board candidateBoard = workspace.results[candidateIndices[candidate]];
    int total = 0;
    int rolls = 0;
    bool aborted = false;
    for (int d1 = 1; d1 <= 6 && !aborted; ++d1) {
      for (int d2 = d1; d2 <= 6; ++d2) {
        if (stopped(observer)) {
          aborted = true;
          break;
        }
        uint8_t replyDice[4] = {};
        int replyCount = 0;
        makeDice(static_cast<uint8_t>(d1), static_cast<uint8_t>(d2), replyDice, replyCount);
        const TurnOutcome replyOutcome = generateTurn(candidateBoard, opponent, replyDice, replyCount, workspace.turn,
                                                      nullptr, 0, workspace.replyResults, kMaxTurnResults);
        int value = staticEval(candidateBoard, me);
        if (replyOutcome.maxUsed > 0 && replyOutcome.resultCount > 0) {
          value = 2000000000;
          for (int r = 0; r < replyOutcome.resultCount; ++r) {
            const int opponentValue = staticEval(workspace.replyResults[r], me);
            if (opponentValue < value) value = opponentValue;
          }
        }
        total += value;
        ++rolls;
      }
    }
    if (aborted || rolls != 21) continue;
    const int expected = total / rolls;
    if (!haveHardResult || expected > bestHardScore) {
      haveHardResult = true;
      bestHardScore = expected;
      hardBestIndex = candidateIndices[candidate];
    }
  }
  if (haveHardResult) {
    out.board = workspace.results[hardBestIndex];
    out.plan = workspace.resultPlans[hardBestIndex];
    out.score = bestHardScore;
  }
  return true;
}

}  // namespace backgammon
