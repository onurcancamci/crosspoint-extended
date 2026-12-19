#include "ChessEngine.h"

namespace chess {
namespace {

// Material values. The king is not counted: both sides always have one, mate is
// scored separately, and leaving it out keeps the tapered arithmetic smaller.
constexpr int kPieceValue[7] = {0, 100, 320, 330, 500, 900, 0};
constexpr int kPhaseWeight[7] = {0, 0, 1, 1, 2, 4, 0};

// Piece-square tables, written from White's point of view with rank 1 first, so
// index == square index. Black reads the same table from the mirrored rank.
// clang-format off
constexpr int8_t kPawnTable[64] = {
   0,  0,  0,  0,  0,  0,  0,  0,
   5, 10, 10,-20,-20, 10, 10,  5,
   5, -5,-10,  0,  0,-10, -5,  5,
   0,  0,  0, 20, 20,  0,  0,  0,
   5,  5, 10, 25, 25, 10,  5,  5,
  10, 10, 20, 30, 30, 20, 10, 10,
  50, 50, 50, 50, 50, 50, 50, 50,
   0,  0,  0,  0,  0,  0,  0,  0,
};
constexpr int8_t kKnightTable[64] = {
 -50,-40,-30,-30,-30,-30,-40,-50,
 -40,-20,  0,  5,  5,  0,-20,-40,
 -30,  5, 10, 15, 15, 10,  5,-30,
 -30,  0, 15, 20, 20, 15,  0,-30,
 -30,  5, 15, 20, 20, 15,  5,-30,
 -30,  0, 10, 15, 15, 10,  0,-30,
 -40,-20,  0,  0,  0,  0,-20,-40,
 -50,-40,-30,-30,-30,-30,-40,-50,
};
constexpr int8_t kBishopTable[64] = {
 -20,-10,-10,-10,-10,-10,-10,-20,
 -10,  5,  0,  0,  0,  0,  5,-10,
 -10, 10, 10, 10, 10, 10, 10,-10,
 -10,  0, 10, 10, 10, 10,  0,-10,
 -10,  5,  5, 10, 10,  5,  5,-10,
 -10,  0,  5, 10, 10,  5,  0,-10,
 -10,  0,  0,  0,  0,  0,  0,-10,
 -20,-10,-10,-10,-10,-10,-10,-20,
};
constexpr int8_t kRookTable[64] = {
   0,  0,  0,  5,  5,  0,  0,  0,
  -5,  0,  0,  0,  0,  0,  0, -5,
  -5,  0,  0,  0,  0,  0,  0, -5,
  -5,  0,  0,  0,  0,  0,  0, -5,
  -5,  0,  0,  0,  0,  0,  0, -5,
  -5,  0,  0,  0,  0,  0,  0, -5,
   5, 10, 10, 10, 10, 10, 10,  5,
   0,  0,  0,  0,  0,  0,  0,  0,
};
constexpr int8_t kQueenTable[64] = {
 -20,-10,-10, -5, -5,-10,-10,-20,
 -10,  0,  5,  0,  0,  0,  0,-10,
 -10,  5,  5,  5,  5,  5,  0,-10,
   0,  0,  5,  5,  5,  5,  0, -5,
  -5,  0,  5,  5,  5,  5,  0, -5,
 -10,  0,  5,  5,  5,  5,  0,-10,
 -10,  0,  0,  0,  0,  0,  0,-10,
 -20,-10,-10, -5, -5,-10,-10,-20,
};
// Midgame king table: rewards castling and staying behind pawns.
constexpr int8_t kKingTable[64] = {
  20, 30, 10,  0,  0, 10, 30, 20,
  20, 20,  0,  0,  0,  0, 20, 20,
 -10,-20,-20,-20,-20,-20,-20,-10,
 -20,-30,-30,-40,-40,-30,-30,-20,
 -30,-40,-40,-50,-50,-40,-40,-30,
 -30,-40,-40,-50,-50,-40,-40,-30,
 -30,-40,-40,-50,-50,-40,-40,-30,
 -30,-40,-40,-50,-50,-40,-40,-30,
};
// Endgame king table: walk the king in and stand in front of the pawns.
constexpr int8_t kKingEndgameTable[64] = {
 -50,-30,-30,-30,-30,-30,-30,-50,
 -30,-30,  0,  0,  0,  0,-30,-30,
 -30,-10, 20, 30, 30, 20,-10,-30,
 -30,-10, 30, 40, 40, 30,-10,-30,
 -30,-10, 30, 40, 40, 30,-10,-30,
 -30,-10, 20, 30, 30, 20,-10,-30,
 -30,-20,-10,  0,  0,-10,-20,-30,
 -50,-40,-30,-20,-20,-30,-40,-50,
};
// clang-format on

constexpr int16_t kPawnPassedMg[8] = {0, 5, 10, 20, 35, 60, 100, 150};
constexpr int16_t kPawnPassedEg[8] = {0, 10, 20, 35, 60, 100, 160, 220};

const int8_t* tableFor(const uint8_t type) {
  switch (type) {
    case Pawn:
      return kPawnTable;
    case Knight:
      return kKnightTable;
    case Bishop:
      return kBishopTable;
    case Rook:
      return kRookTable;
    case Queen:
      return kQueenTable;
    case King:
      return kKingTable;
    default:
      return nullptr;
  }
}

// Most Valuable Victim minus Least Valuable Attacker. Trying PxQ before QxP
// prunes far more of the tree, which matters much more than the ordering being
// clever: alpha-beta's whole benefit depends on searching good moves first.
int tacticalScore(const Position& position, const Move& move) {
  int score = 0;
  if ((move.flags & FlagCapture) != 0) {
    const uint8_t victim =
        (move.flags & FlagEnPassant) != 0 ? static_cast<uint8_t>(Pawn) : pieceType(position.squares[move.to]);
    const uint8_t attacker = pieceType(position.squares[move.from]);
    score += 100000 + kPieceValue[victim] * 16 - kPieceValue[attacker];
  }
  if ((move.flags & FlagPromotion) != 0) score += 90000 + kPieceValue[move.promotion];
  return score;
}

int moveScore(const Position& position, const Move& move, const Move* ttMove, const Move* killer1,
              const Move* killer2) {
  if (ttMove != nullptr && move == *ttMove) return 1000000;
  const int tactical = tacticalScore(position, move);
  if (tactical != 0) return tactical;
  if (killer1 != nullptr && move == *killer1) return 80000;
  if (killer2 != nullptr && move == *killer2) return 79000;
  return 0;
}

// Selection sort of the single best remaining move. Cheaper than sorting the
// whole list, because a beta cutoff usually happens in the first few moves.
// Returns the score of the move it put at `index`.
int pickBestMoveTo(const Position& position, MoveList& list, const int index, const Move* ttMove, const Move* killer1,
                   const Move* killer2) {
  int bestIndex = index;
  int bestScore = moveScore(position, list.moves[index], ttMove, killer1, killer2);
  for (int i = index + 1; i < list.count; ++i) {
    const int score = moveScore(position, list.moves[i], ttMove, killer1, killer2);
    if (score > bestScore) {
      bestScore = score;
      bestIndex = i;
    }
  }
  if (bestIndex != index) {
    const Move temp = list.moves[index];
    list.moves[index] = list.moves[bestIndex];
    list.moves[bestIndex] = temp;
  }
  return bestScore;
}

// Long enough for the main search plus the longest quiescence line, indexed by
// total ply from the root.
constexpr int kMaxPathPly = kMaxSearchDepth + kMaxQuiesceDepth + 2;

constexpr uint32_t kObserverPollInterval = 64;

struct SearchContext {
  SearchBuffers* buffers;
  const SearchObserver* observer;
  uint32_t nodes;
  uint32_t nodeBudget;
  bool budgetExhausted;
  Move killers[kMaxSearchDepth + 2][2];
  uint64_t path[kMaxPathPly];

  // True when the position has already appeared twice on the current line
  // inside the irreversible window, i.e. this is the third occurrence.
  bool isThreefold(const int ply, const uint64_t key, const uint8_t halfmoveClock) const {
    int window = ply < static_cast<int>(halfmoveClock) ? ply : static_cast<int>(halfmoveClock);
    int seen = 0;
    for (int back = 1; back <= window; ++back) {
      if (path[ply - back] == key && ++seen >= 2) return true;
    }
    return false;
  }
};

constexpr Move kNoMove{255, 255, Empty, 0};

bool chargeNode(SearchContext& context) {
  if (context.nodeBudget != 0 && context.nodes >= context.nodeBudget) {
    context.budgetExhausted = true;
    return false;
  }
  if ((context.nodes % kObserverPollInterval) == 0 && context.observer != nullptr &&
      context.observer->poll != nullptr && context.observer->poll(context.observer->context)) {
    context.budgetExhausted = true;
    return false;
  }
  ++context.nodes;
  return true;
}

int scoreToTable(const int score, const int ply) {
  if (score > kMateThreshold) return score + ply;
  if (score < -kMateThreshold) return score - ply;
  return score;
}

int scoreFromTable(const int score, const int ply) {
  if (score > kMateThreshold) return score - ply;
  if (score < -kMateThreshold) return score + ply;
  return score;
}

void storeTt(TtEntry& entry, const uint64_t key, const int depth, const int score, const uint8_t flag, const Move& move,
             const int ply) {
  // Keep a deeper entry from this same search unless the new one is close, so
  // shallow nodes in a new iteration do not evict the cuts that made it cheap.
  if (entry.key != 0 && entry.key != key && entry.depth > depth + 2) return;
  entry.key = key;
  entry.score = static_cast<int16_t>(scoreToTable(score, ply));
  entry.move = move;
  entry.depth = static_cast<int8_t>(depth);
  entry.flag = flag;
}

// Quiescence: only captures, promotions and (when in check) evasions. Standing
// pat is the score if the side to move is not in check. Without this the search
// stops in the middle of a trade and believes it is a pawn up.
int quiesce(Position& position, int alpha, const int beta, const int ply, const int qply, SearchContext& context) {
  if (!chargeNode(context)) return 0;
  context.path[ply] = position.hash;
  const bool inCheck = isInCheck(position);
  if (qply >= kMaxQuiesceDepth) return evaluate(position);

  MoveList& list = context.buffers->quiesce[qply];
  generateLegalMoves(position, list);
  if (list.count == 0) return inCheck ? -kMateScore + ply : 0;
  if (position.halfmoveClock >= 100) return 0;
  if (context.isThreefold(ply, position.hash, position.halfmoveClock)) return 0;

  int best = -kMateScore * 2;
  if (!inCheck) {
    const int standPat = evaluate(position);
    if (standPat >= beta) return standPat;
    if (standPat > alpha) alpha = standPat;
    best = standPat;
  }

  const int count = list.count;
  for (int i = 0; i < count; ++i) {
    const int score = pickBestMoveTo(position, list, i, nullptr, nullptr, nullptr);
    // Non-check quiescence only considers tactical moves, and they sort first.
    if (!inCheck && score <= 0) break;
    const Move move = list.moves[i];
    Undo undo;
    makeMove(position, move, undo);
    const int value = -quiesce(position, -beta, -alpha, ply + 1, qply + 1, context);
    unmakeMove(position, move, undo);
    if (context.budgetExhausted) return best;
    if (value > best) best = value;
    if (best > alpha) alpha = best;
    if (alpha >= beta) break;
  }
  return best;
}

int negamax(Position& position, const int depth, int alpha, const int beta, const int ply, SearchContext& context) {
  if (!chargeNode(context)) return 0;
  if (depth <= 0) return quiesce(position, alpha, beta, ply, 0, context);
  context.path[ply] = position.hash;
  const uint64_t key = position.hash;
  if (ply < kMaxPathPly && context.isThreefold(ply, key, position.halfmoveClock)) return 0;
  TtEntry* entry = key != 0 ? &context.buffers->table[key % kTranspositionEntries] : nullptr;
  Move ttMove = kNoMove;
  const int alphaOrig = alpha;
  if (entry != nullptr && entry->key == key) {
    ttMove = entry->move;
    if (entry->depth >= depth) {
      const int score = scoreFromTable(entry->score, ply);
      if (entry->flag == TtExact) return score;
      if (entry->flag == TtLower && score >= beta) return score;
      if (entry->flag == TtUpper && score <= alpha) return score;
    }
  }

  MoveList& list = context.buffers->plies[ply];
  generateLegalMoves(position, list);
  if (list.count == 0) {
    return isInCheck(position) ? -kMateScore + ply : 0;
  }
  if (position.halfmoveClock >= 100) return 0;

  const Move* killer1 = context.killers[ply][0].from != 255 ? &context.killers[ply][0] : nullptr;
  const Move* killer2 = context.killers[ply][1].from != 255 ? &context.killers[ply][1] : nullptr;
  const Move* ttPtr = ttMove.from != 255 ? &ttMove : nullptr;

  int best = -kMateScore * 2;
  Move bestMove = list.moves[0];
  const int count = list.count;
  for (int i = 0; i < count; ++i) {
    pickBestMoveTo(position, list, i, ttPtr, killer1, killer2);
    const Move move = list.moves[i];
    Undo undo;
    makeMove(position, move, undo);
    const int score = -negamax(position, depth - 1, -beta, -alpha, ply + 1, context);
    unmakeMove(position, move, undo);
    if (context.budgetExhausted) return best;

    if (score > best) {
      best = score;
      bestMove = move;
      if (score > alpha) alpha = score;
    }
    if (alpha >= beta) {
      if ((move.flags & (FlagCapture | FlagPromotion)) == 0) {
        Move& first = context.killers[ply][0];
        if (first.from != move.from || first.to != move.to || first.promotion != move.promotion) {
          context.killers[ply][1] = first;
          first = move;
        }
      }
      break;
    }
  }

  if (entry != nullptr && !context.budgetExhausted) {
    const uint8_t flag = best <= alphaOrig ? TtUpper : (best >= beta ? TtLower : TtExact);
    storeTt(*entry, key, depth, best, flag, bestMove, ply);
  }
  return best;
}

}  // namespace

int evaluate(const Position& position) {
  int mg[2] = {0, 0};
  int eg[2] = {0, 0};
  int phase = 0;
  int bishops[2] = {0, 0};
  uint8_t pawnFiles[2][8] = {};
  uint8_t pawnSquares[2][16] = {};
  int pawnCount[2] = {0, 0};

  for (int square = 0; square < 64; ++square) {
    const uint8_t piece = position.squares[square];
    if (piece == Empty) continue;
    const uint8_t type = pieceType(piece);
    const bool white = !isBlack(piece);
    const int side = white ? 0 : 1;
    const int file = square & 7;
    const int rank = square >> 3;
    const int relativeRank = white ? rank : 7 - rank;
    const int tableIndex = relativeRank * 8 + file;
    const int8_t* table = tableFor(type);
    const int mgPst = table != nullptr ? table[tableIndex] : 0;
    const int egPst = type == King ? kKingEndgameTable[tableIndex] : mgPst;
    const int value = kPieceValue[type];
    mg[side] += value + mgPst;
    eg[side] += value + egPst;
    phase += kPhaseWeight[type];
    if (type == Bishop) ++bishops[side];
    if (type == Pawn) {
      ++pawnFiles[side][file];
      if (pawnCount[side] < 16) pawnSquares[side][pawnCount[side]++] = static_cast<uint8_t>(square);
    }
  }
  if (phase > 24) phase = 24;

  for (int side = 0; side < 2; ++side) {
    if (bishops[side] >= 2) {
      mg[side] += 25;
      eg[side] += 40;
    }
    for (int file = 0; file < 8; ++file) {
      const int count = pawnFiles[side][file];
      if (count > 1) {
        mg[side] -= (count - 1) * 12;
        eg[side] -= (count - 1) * 18;
      }
      const bool hasLeft = file > 0 && pawnFiles[side][file - 1] > 0;
      const bool hasRight = file < 7 && pawnFiles[side][file + 1] > 0;
      if (count > 0 && !hasLeft && !hasRight) {
        mg[side] -= count * 14;
        eg[side] -= count * 18;
      }
    }
    for (int i = 0; i < pawnCount[side]; ++i) {
      const int square = pawnSquares[side][i];
      const int file = square & 7;
      const int rank = square >> 3;
      const int relativeRank = side == 0 ? rank : 7 - rank;
      bool passed = true;
      for (int j = 0; j < pawnCount[1 - side] && passed; ++j) {
        const int enemySquare = pawnSquares[1 - side][j];
        const int enemyFile = enemySquare & 7;
        if (enemyFile < file - 1 || enemyFile > file + 1) continue;
        const int enemyRank = enemySquare >> 3;
        if (side == 0 ? enemyRank > rank : enemyRank < rank) passed = false;
      }
      if (passed) {
        mg[side] += kPawnPassedMg[relativeRank];
        eg[side] += kPawnPassedEg[relativeRank];
      }
    }
  }

  const int whiteScore = (mg[0] * phase + eg[0] * (24 - phase)) / 24;
  const int blackScore = (mg[1] * phase + eg[1] * (24 - phase)) / 24;
  const int score = whiteScore - blackScore;
  return position.whiteToMove ? score : -score;
}

SearchResult search(Position& position, int depth, SearchBuffers& buffers, const uint32_t nodeBudget,
                    const SearchObserver* observer) {
  SearchResult result{};
  if (depth < 1) depth = 1;
  if (depth > kMaxSearchDepth) depth = kMaxSearchDepth;

  for (int i = 0; i < kTranspositionEntries; ++i) buffers.table[i].key = 0;

  MoveList& root = buffers.plies[0];
  generateLegalMoves(position, root);
  if (root.count == 0) return result;

  result.best = root.moves[0];
  result.hasMove = true;

  SearchContext context{};
  context.buffers = &buffers;
  context.observer = observer;
  context.path[0] = position.hash;
  context.nodeBudget = nodeBudget;
  for (int ply = 0; ply < kMaxSearchDepth + 2; ++ply) {
    context.killers[ply][0] = kNoMove;
    context.killers[ply][1] = kNoMove;
  }

  Move previousBest = kNoMove;
  bool havePrevious = false;
  const int count = root.count;

  for (int limit = 1; limit <= depth; ++limit) {
    const int alphaStart = -kMateScore * 2;
    const int beta = kMateScore * 2;
    int alpha = alphaStart;
    Move iterationBest = root.moves[0];
    int iterationScore = -kMateScore * 2;
    bool iterationHasMove = false;

    for (int i = 0; i < count; ++i) {
      // The previous iteration's best move leads the list, then captures and
      // promotions: the ordering makes each extra ply cheaper than the last.
      pickBestMoveTo(position, root, i, havePrevious ? &previousBest : nullptr, nullptr, nullptr);
      const Move move = root.moves[i];
      Undo undo;
      makeMove(position, move, undo);
      const int score = -negamax(position, limit - 1, -beta, -alpha, 1, context);
      unmakeMove(position, move, undo);
      if (context.budgetExhausted) break;
      iterationHasMove = true;
      if (score > iterationScore) {
        iterationScore = score;
        iterationBest = move;
      }
      if (score > alpha) alpha = score;
    }

    if (iterationHasMove) {
      result.best = iterationBest;
      result.score = iterationScore;
      previousBest = iterationBest;
      havePrevious = true;
    }
    if (context.budgetExhausted) {
      result.budgetExhausted = true;
      break;
    }
  }

  result.nodes = context.nodes;
  return result;
}

}  // namespace chess
