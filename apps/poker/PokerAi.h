#pragma once

// Deterministic, bounded Texas Hold'em opponent.
//
// The AI sees only PublicState plus its own two hole cards. It never receives
// the deck, muck or any opponent's cards, so hidden-card independence is a
// property of the type signature as well as of the implementation.
//
// Decisions are a pure function of (state, seat, hole cards, difficulty, seed):
// the same inputs produce the same legal action. Computation is fixed-size,
// allocation-free and calls the optional yield hook periodically so a worker
// task can keep the device watchdog happy.

#include "PokerCore.h"
#include "PokerTournament.h"

namespace poker {

using AiYieldFn = void (*)();

// Returns 0..1000. Exposed for host tests and tuning.
int estimatePreflopStrength(const Card hole[2]);
int estimatePostflopStrength(const Card hole[2], const Card* board, int boardCount);

Action chooseAiAction(const PublicState& state, int seat, const Card hole[2], AiDifficulty difficulty, uint64_t seed,
                      AiYieldFn yield = nullptr);

}  // namespace poker
