#include "BackgammonCore.h"

#include <cstring>

namespace backgammon {
namespace {

constexpr int8_t kWhiteSign = 1;
constexpr int8_t kBlackSign = -1;

int8_t signFor(const Player p) { return p == Player::White ? kWhiteSign : kBlackSign; }

bool allCheckersInHome(const Board& board, Player player) {
  if (board.bar[static_cast<int>(player)] != 0) return false;
  const int from = player == Player::White ? 6 : 0;
  const int to = player == Player::White ? 24 : 18;
  for (int i = from; i < to; ++i) {
    if (checkerCount(board, i, player) > 0) return false;
  }
  return true;
}

bool canBearOffNow(const Board& board, Player player, int from, uint8_t die) {
  if (from < 0 || from >= kPoints) return false;
  if (checkerCount(board, from, player) <= 0) return false;
  if (player == Player::White ? from > 5 : from < 18) return false;
  if (!allCheckersInHome(board, player)) return false;

  const int distance = player == Player::White ? from + 1 : kPoints - from;
  if (die == distance) return true;
  if (die < distance) return false;
  // A die larger than the exact distance may only bear off the checker
  // furthest from the tray: no own checker may sit further back in home.
  if (player == Player::White) {
    for (int i = from + 1; i < 6; ++i) {
      if (checkerCount(board, i, player) > 0) return false;
    }
  } else {
    for (int i = 18; i < from; ++i) {
      if (checkerCount(board, i, player) > 0) return false;
    }
  }
  return true;
}

bool canLand(const Board& board, Player player, int to) {
  const int opponentCount = board.points[to] * (player == Player::White ? -1 : 1);
  return opponentCount < 2;
}

void addMove(Move* out, int& count, int maxOut, int from, int to, uint8_t die) {
  if (count >= maxOut) return;
  Move move;
  move.from = static_cast<int8_t>(from);
  move.to = static_cast<int8_t>(to);
  move.die = die;
  out[count++] = move;
}

uint32_t mixBytes(uint32_t hash, const uint8_t* bytes, int count) {
  for (int i = 0; i < count; ++i) {
    hash ^= bytes[i];
    hash *= 16777619u;
  }
  return hash;
}

uint32_t stateKey(const Board& board, const uint8_t* dice, int diceCount, const Move& first, bool includeFirst) {
  uint32_t hash = boardHash(board);
  hash = mixBytes(hash, dice, diceCount);
  hash ^= static_cast<uint32_t>(diceCount);
  hash *= 16777619u;
  if (includeFirst) {
    const uint8_t moveBytes[3] = {static_cast<uint8_t>(first.from), static_cast<uint8_t>(first.to), first.die};
    hash = mixBytes(hash, moveBytes, 3);
  }
  return hash;
}

bool equalState(const TurnState& state, const Board& board, const uint8_t* dice, int diceCount, const Move& first,
                bool includeFirst) {
  if (state.diceCount != diceCount || state.key == 0) return false;
  if (!boardEquals(state.board, board)) return false;
  for (int i = 0; i < diceCount; ++i) {
    if (state.dice[i] != dice[i]) return false;
  }
  if (includeFirst && !sameMove(state.firstMove, first)) return false;
  return true;
}

}  // namespace

void setStartPosition(Board& board) {
  std::memset(&board, 0, sizeof(board));
  // White: 2 on 24, 5 on 13, 3 on 8, 5 on 6.
  board.points[23] = 2;
  board.points[12] = 5;
  board.points[7] = 3;
  board.points[5] = 5;
  // Black: 2 on 1, 5 on 12, 3 on 17, 5 on 19.
  board.points[0] = -2;
  board.points[11] = -5;
  board.points[16] = -3;
  board.points[18] = -5;
}

int checkerCount(const Board& board, int point, Player player) {
  if (point < 0 || point >= kPoints) return 0;
  if (player == Player::White) return board.points[point] > 0 ? board.points[point] : 0;
  return board.points[point] < 0 ? -board.points[point] : 0;
}

bool hasChecker(const Board& board, int point, Player player) { return checkerCount(board, point, player) > 0; }

int pipCount(const Board& board, Player player) {
  int pips = static_cast<int>(board.bar[static_cast<int>(player)]) * 25;
  for (int i = 0; i < kPoints; ++i) {
    const int count = checkerCount(board, i, player);
    if (count == 0) continue;
    const int distance = player == Player::White ? i + 1 : kPoints - i;
    pips += count * distance;
  }
  return pips;
}

bool hasWon(const Board& board, Player player) { return board.off[static_cast<int>(player)] >= 15; }

bool boardEquals(const Board& a, const Board& b) {
  if (a.bar[0] != b.bar[0] || a.bar[1] != b.bar[1] || a.off[0] != b.off[0] || a.off[1] != b.off[1]) return false;
  for (int i = 0; i < kPoints; ++i) {
    if (a.points[i] != b.points[i]) return false;
  }
  return true;
}

uint32_t boardHash(const Board& board) {
  uint32_t hash = 2166136261u;
  hash = mixBytes(hash, reinterpret_cast<const uint8_t*>(board.points), kPoints);
  const uint8_t tail[4] = {board.bar[0], board.bar[1], board.off[0], board.off[1]};
  hash = mixBytes(hash, tail, 4);
  return hash;
}

int generateSingleMoves(const Board& board, Player player, uint8_t die, Move* out, int maxOut) {
  if (out == nullptr || maxOut <= 0 || die < 1 || die > 6) return 0;
  int count = 0;
  const int sign = signFor(player);
  const int me = static_cast<int>(player);

  if (board.bar[me] > 0) {
    const int to = player == Player::White ? kPoints - die : die - 1;
    if (to >= 0 && to < kPoints && canLand(board, player, to)) addMove(out, count, maxOut, kBarSource, to, die);
    return count;
  }

  for (int i = 0; i < kPoints; ++i) {
    if (board.points[i] * sign <= 0) continue;
    if (player == Player::White) {
      const int to = i - static_cast<int>(die);
      if (to < 0) {
        if (canBearOffNow(board, player, i, die)) addMove(out, count, maxOut, i, kOffTarget, die);
      } else if (canLand(board, player, to)) {
        addMove(out, count, maxOut, i, to, die);
      }
    } else {
      const int to = i + static_cast<int>(die);
      if (to >= kPoints) {
        if (canBearOffNow(board, player, i, die)) addMove(out, count, maxOut, i, kOffTarget, die);
      } else if (canLand(board, player, to)) {
        addMove(out, count, maxOut, i, to, die);
      }
    }
  }
  return count;
}

void applyMove(Board& board, Player player, const Move& move) {
  const int sign = signFor(player);
  const int me = static_cast<int>(player);
  const int opp = static_cast<int>(otherPlayer(player));

  if (move.from == kBarSource) {
    if (board.bar[me] > 0) --board.bar[me];
  } else if (move.from >= 0 && move.from < kPoints) {
    board.points[move.from] = static_cast<int8_t>(board.points[move.from] - sign);
  }

  if (move.to == kOffTarget) {
    ++board.off[me];
    return;
  }
  if (move.to < 0 || move.to >= kPoints) return;

  const int oppSign = -sign;
  if (board.points[move.to] * oppSign > 0) {
    if (board.points[move.to] == oppSign) {
      board.points[move.to] = 0;
      ++board.bar[opp];
    }
  }
  board.points[move.to] = static_cast<int8_t>(board.points[move.to] + sign);
}

void sortDice(uint8_t* dice, int count) {
  for (int i = 1; i < count; ++i) {
    const uint8_t value = dice[i];
    int j = i;
    while (j > 0 && dice[j - 1] < value) {
      dice[j] = dice[j - 1];
      --j;
    }
    dice[j] = value;
  }
}

void makeDice(uint8_t d1, uint8_t d2, uint8_t* dice, int& count) {
  if (d1 == d2) {
    for (int i = 0; i < 4; ++i) dice[i] = d1;
    count = 4;
  } else {
    dice[0] = d1;
    dice[1] = d2;
    count = 2;
    sortDice(dice, count);
  }
}

uint8_t rollDie(uint32_t& rng) {
  if (rng == 0) rng = 0x9E3779B9u;
  rng ^= rng << 13;
  rng ^= rng >> 17;
  rng ^= rng << 5;
  return static_cast<uint8_t>((rng % 6u) + 1u);
}

namespace {

void collectMergedMoves(const Board& board, Player player, const uint8_t* dice, int diceCount, int source,
                        int currentPos, Move* path, int depth, MovePlan* out, int& count, int maxOut) {
  if (depth >= kMaxPlanMoves) return;
  for (int i = 0; i < diceCount; ++i) {
    if (i > 0 && dice[i] == dice[i - 1]) continue;
    uint8_t remaining[4] = {};
    int remainingCount = 0;
    for (int j = 0; j < diceCount; ++j) {
      if (j != i) remaining[remainingCount++] = dice[j];
    }
    Move singles[kMaxSingleMoves];
    const int singleCount = generateSingleMoves(board, player, dice[i], singles, kMaxSingleMoves);
    for (int m = 0; m < singleCount; ++m) {
      const Move& move = singles[m];
      if (move.from != currentPos) continue;
      Board next = board;
      applyMove(next, player, move);
      path[depth] = move;
      const int nextDepth = depth + 1;
      if (nextDepth >= 2) {
        bool exists = false;
        for (int e = 0; e < count; ++e) {
          if (out[e].from == source && out[e].to == move.to) {
            exists = true;
            break;
          }
        }
        if (!exists && count < maxOut) {
          MovePlan& plan = out[count++];
          plan.from = static_cast<int8_t>(source);
          plan.to = move.to;
          plan.count = static_cast<uint8_t>(nextDepth);
          for (int k = 0; k < nextDepth; ++k) plan.moves[k] = path[k];
        }
      }
      if (move.to != kOffTarget) {
        collectMergedMoves(next, player, remaining, remainingCount, source, move.to, path, nextDepth, out, count,
                           maxOut);
      }
    }
  }
}

}  // namespace

int generateMergedMoves(const Board& board, Player player, const uint8_t* dice, int diceCount, int source,
                        MovePlan* out, int maxOut) {
  if (dice == nullptr || diceCount <= 1 || out == nullptr || maxOut <= 0) return 0;
  if (source < kBarSource || source >= kPoints) return 0;
  uint8_t sorted[4] = {};
  for (int i = 0; i < diceCount && i < 4; ++i) sorted[i] = dice[i];
  const int countToSort = diceCount > 4 ? 4 : diceCount;
  sortDice(sorted, countToSort);
  Move path[kMaxPlanMoves] = {};
  int count = 0;
  collectMergedMoves(board, player, sorted, countToSort, source, source, path, 0, out, count, maxOut);
  return count;
}

TurnOutcome generateTurn(const Board& board, Player player, const uint8_t* dice, int diceCount, TurnWorkspace& work,
                         Move* firstMoves, int maxFirstMoves, Board* results, int maxResults, MovePlan* resultPlans) {
  TurnOutcome outcome{};
  if (dice == nullptr || diceCount <= 0 || diceCount > 4) return outcome;

  uint8_t sorted[4] = {};
  for (int i = 0; i < diceCount; ++i) sorted[i] = dice[i];
  sortDice(sorted, diceCount);

  TurnState* cur = work.statesA;
  TurnState* next = work.statesB;
  int curCount = 1;
  cur[0].board = board;
  cur[0].diceCount = static_cast<uint8_t>(diceCount);
  for (int i = 0; i < 4; ++i) cur[0].dice[i] = i < diceCount ? sorted[i] : 0;
  cur[0].firstMove.from = kBarSource;
  cur[0].firstMove.to = kOffTarget;
  cur[0].firstMove.die = 0;
  cur[0].moveCount = 0;
  cur[0].key = 0;

  const bool needFirst = firstMoves != nullptr && maxFirstMoves > 0;
  const int32_t tableCapacity = static_cast<int32_t>(kMaxTurnStates * 2);
  const uint32_t tableMask = static_cast<uint32_t>(tableCapacity - 1);
  int depth = 0;

  while (depth < diceCount && curCount > 0) {
    for (int i = 0; i < tableCapacity; ++i) work.table[i] = -1;
    int nextCount = 0;

    for (int stateIndex = 0; stateIndex < curCount; ++stateIndex) {
      const TurnState& state = cur[stateIndex];
      for (int dieIndex = 0; dieIndex < state.diceCount; ++dieIndex) {
        if (dieIndex > 0 && state.dice[dieIndex] == state.dice[dieIndex - 1]) continue;
        const uint8_t die = state.dice[dieIndex];
        Move moves[kMaxSingleMoves];
        const int moveCount = generateSingleMoves(state.board, player, die, moves, kMaxSingleMoves);
        for (int m = 0; m < moveCount; ++m) {
          if (nextCount >= kMaxTurnStates) {
            outcome.overflowed = true;
            break;
          }
          Board moved = state.board;
          applyMove(moved, player, moves[m]);
          uint8_t remaining[4] = {};
          int remainingCount = 0;
          for (int j = 0; j < state.diceCount; ++j) {
            if (j != dieIndex) remaining[remainingCount++] = state.dice[j];
          }
          const Move firstMove = depth == 0 ? moves[m] : state.firstMove;
          // First moves must stay distinct even when only resulting boards are
          // wanted, so the single-die higher-number filter can see both dice.
          const bool includeFirst = needFirst || depth == 0;
          const uint32_t key = stateKey(moved, remaining, remainingCount, firstMove, includeFirst);
          uint32_t slot = key & tableMask;
          bool duplicate = false;
          while (work.table[slot] != -1) {
            const TurnState& existing = next[work.table[slot]];
            if (existing.key == key &&
                equalState(existing, moved, remaining, remainingCount, firstMove, includeFirst)) {
              duplicate = true;
              break;
            }
            slot = (slot + 1) & tableMask;
          }
          if (duplicate) continue;
          TurnState& added = next[nextCount];
          added.board = moved;
          added.diceCount = static_cast<uint8_t>(remainingCount);
          for (int j = 0; j < 4; ++j) added.dice[j] = j < remainingCount ? remaining[j] : 0;
          added.firstMove = firstMove;
          added.moveCount = state.moveCount;
          for (int j = 0; j < state.moveCount && j < kMaxPlanMoves; ++j) added.moves[j] = state.moves[j];
          if (added.moveCount < kMaxPlanMoves) added.moves[added.moveCount++] = moves[m];
          added.key = key;
          work.table[slot] = nextCount;
          ++nextCount;
        }
      }
    }

    if (nextCount == 0) break;
    TurnState* temporary = cur;
    cur = next;
    next = temporary;
    curCount = nextCount;
    ++depth;
  }

  outcome.maxUsed = static_cast<uint8_t>(depth);
  if (depth == 0) return outcome;

  bool higherDieOnly = false;
  if (depth == 1 && diceCount == 2 && sorted[0] != sorted[1]) {
    const uint8_t higher = sorted[0];
    for (int i = 0; i < curCount; ++i) {
      if (cur[i].firstMove.die == higher) {
        higherDieOnly = true;
        break;
      }
    }
  }

  if (needFirst) {
    for (int i = 0; i < curCount && outcome.firstMoveCount < maxFirstMoves; ++i) {
      const Move candidate = cur[i].firstMove;
      if (higherDieOnly && candidate.die != sorted[0]) continue;
      bool seen = false;
      for (int j = 0; j < outcome.firstMoveCount; ++j) {
        if (sameMove(firstMoves[j], candidate)) {
          seen = true;
          break;
        }
      }
      if (!seen) firstMoves[outcome.firstMoveCount++] = candidate;
    }
  }

  if (results != nullptr && maxResults > 0) {
    for (int i = 0; i < tableCapacity; ++i) work.table[i] = -1;
    for (int i = 0; i < curCount; ++i) {
      if (outcome.resultCount >= maxResults) {
        outcome.overflowed = true;
        break;
      }
      const TurnState& state = cur[i];
      if (higherDieOnly && state.firstMove.die != sorted[0]) continue;
      const uint32_t key = boardHash(state.board);
      uint32_t slot = key & tableMask;
      bool duplicate = false;
      while (work.table[slot] != -1) {
        if (boardEquals(results[work.table[slot]], state.board)) {
          duplicate = true;
          break;
        }
        slot = (slot + 1) & tableMask;
      }
      if (duplicate) continue;
      results[outcome.resultCount] = state.board;
      if (resultPlans != nullptr) {
        MovePlan& plan = resultPlans[outcome.resultCount];
        plan.from = state.moveCount > 0 ? state.moves[0].from : kNoSelection;
        plan.to = state.moveCount > 0 ? state.moves[state.moveCount - 1].to : kNoSelection;
        plan.count = state.moveCount;
        for (int j = 0; j < state.moveCount && j < kMaxPlanMoves; ++j) {
          plan.moves[j] = state.moves[j];
        }
      }
      work.table[slot] = static_cast<int32_t>(outcome.resultCount);
      ++outcome.resultCount;
    }
  }

  return outcome;
}

bool hasAnyMove(const Board& board, Player player, const uint8_t* dice, int diceCount, TurnWorkspace& work) {
  const TurnOutcome outcome = generateTurn(board, player, dice, diceCount, work, nullptr, 0, nullptr, 0);
  return outcome.maxUsed > 0;
}

}  // namespace backgammon
