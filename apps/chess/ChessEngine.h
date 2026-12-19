#pragma once

// Chess opponent: iterative-deepening alpha-beta search over ChessCore.
//
// Freestanding like ChessCore, so the whole thing is host-testable. No heap, no
// clock, no RTOS. Search is bounded by a node budget rather than a wall-clock
// deadline: node counts are deterministic, so a test can assert on them and the
// same budget behaves identically on the C3 and the S3.
//
// The engine is deliberately stronger than a plain fixed-depth negamax:
//   * iterative deepening, so a small budget still yields a finished depth;
//   * quiescence search, so the horizon does not cut off mid-trade;
//   * a small transposition table (hash maintained by ChessCore);
//   * MVV-LVA, killer moves and the previous iteration's best move ordering.
// Evaluation uses tapered piece-square tables plus pawn structure terms.

#include <cstdint>

#include "ChessCore.h"

namespace chess {

// Scores are centipawns from the side-to-move's point of view.
constexpr int kMateScore = 30000;
// Beyond any plausible material score, so "mate in n" always beats material.
constexpr int kMateThreshold = kMateScore - 1000;

// Each ply costs a ~1KB MoveList that must live in SearchBuffers, not on the
// stack. The UI's hardest level asks for depth 5; the node budget is what keeps
// a slow position from running long, and iterative deepening guarantees the
// result is the best move from a completed shallower pass.
constexpr int kMaxSearchDepth = 5;
// Quiescence only walks captures, promotions and check evasions, so it needs
// fewer plies than the main search; the cap bounds worst-case capture chains.
constexpr int kMaxQuiesceDepth = 10;

// Small table: enough to make iterative deepening pay for itself on a device
// without spending a large part of the C3 heap on an optional game.
constexpr int kTranspositionEntries = 1024;

enum TtFlag : uint8_t { TtEmpty = 0, TtExact = 1, TtLower = 2, TtUpper = 3 };

struct TtEntry {
  uint64_t key;
  int16_t score;
  Move move;
  int8_t depth;
  uint8_t flag;
};

// One MoveList per main-search ply and per quiescence ply, plus the
// transposition table. Far too big for a stack frame, so the caller owns it:
// the activity holds one as a member. Handing the search pre-allocated buffers
// is also what keeps the engine allocation-free.
struct SearchBuffers {
  MoveList plies[kMaxSearchDepth + 1];
  MoveList quiesce[kMaxQuiesceDepth + 1];
  TtEntry table[kTranspositionEntries];
};

struct SearchResult {
  Move best{};
  int score = 0;
  uint32_t nodes = 0;
  // True when the node budget or the caller's search observer stopped the
  // search early. The move is still legal and still the best found so far,
  // just less considered.
  bool budgetExhausted = false;
  bool hasMove = false;
};

// Optional cooperative hook for callers running search on a constrained task.
// poll() is called periodically during the search; it can yield to the RTOS,
// service a watchdog, and return true to stop the search early (treated like
// exhausting the node budget, so the best completed-iteration move is kept).
struct SearchObserver {
  void* context = nullptr;
  bool (*poll)(void* context) = nullptr;
};

// Static evaluation in centipawns, positive when the side to move is better.
int evaluate(const Position& position);

// Searches up to `depth` (clamped to kMaxSearchDepth) and returns the best move
// for the side to move. `nodeBudget` caps the work; pass 0 for no cap. The
// optional observer is polled periodically and may stop the search early.
// Returns hasMove == false only when the position has no legal moves
// (checkmate or stalemate).
SearchResult search(Position& position, int depth, SearchBuffers& buffers, uint32_t nodeBudget = 0,
                    const SearchObserver* observer = nullptr);

}  // namespace chess
