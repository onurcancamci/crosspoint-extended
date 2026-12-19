#include "PokerAi.h"

namespace poker {

namespace {

struct YieldGate {
  AiYieldFn yield = nullptr;
  uint32_t ticks = 0;
  bool yielded = false;

  void tick() {
    ++ticks;
    if (yield != nullptr && ticks >= 24) {
      ticks = 0;
      yield();
      yielded = true;
    }
  }
  void finish() {
    if (yield != nullptr && !yielded) {
      yield();
      yielded = true;
    }
  }
};

int clamp1000(const int value) { return value < 0 ? 0 : (value > 1000 ? 1000 : value); }

int rankStrengthBase(const HandCategory category) {
  switch (category) {
    case HandCategory::HighCard:
      return 90;
    case HandCategory::OnePair:
      return 300;
    case HandCategory::TwoPair:
      return 540;
    case HandCategory::ThreeOfKind:
      return 700;
    case HandCategory::Straight:
      return 810;
    case HandCategory::Flush:
      return 860;
    case HandCategory::FullHouse:
      return 910;
    case HandCategory::FourOfKind:
      return 955;
    case HandCategory::StraightFlush:
      return 990;
    default:
      return 0;
  }
}

int countStraightOuts(const Card hole[2], const Card* board, const int boardCount, YieldGate& gate) {
  bool present[15] = {};
  for (int i = 0; i < 2; ++i) present[cardRank(hole[i])] = true;
  for (int i = 0; i < boardCount; ++i) present[cardRank(board[i])] = true;
  bool outRanks[15] = {};
  for (int high = 14; high >= 5; --high) {
    gate.tick();
    int missing = 0;
    int missingRank = 0;
    for (int offset = 0; offset < 5; ++offset) {
      int rank = high - offset;
      if (high == 5 && offset == 4) rank = 14;  // wheel: 5,4,3,2,A
      if (!present[rank]) {
        ++missing;
        missingRank = rank;
      }
    }
    if (missing == 1) outRanks[missingRank] = true;
  }
  int outs = 0;
  for (int rank = 2; rank <= 14; ++rank) {
    if (outRanks[rank] && !present[rank]) ++outs;
  }
  return outs;
}

int drawBonus(const Card hole[2], const Card* board, const int boardCount, const HandCategory category,
              YieldGate& gate) {
  if (boardCount < 3 || boardCount >= 5) return 0;
  if (static_cast<uint8_t>(category) >= static_cast<uint8_t>(HandCategory::Straight)) return 0;
  int bonus = 0;
  uint8_t suitCounts[4] = {};
  for (int i = 0; i < 2; ++i) ++suitCounts[cardSuit(hole[i])];
  for (int i = 0; i < boardCount; ++i) ++suitCounts[cardSuit(board[i])];
  bool flushDraw = false;
  for (int suit = 0; suit < 4; ++suit) {
    gate.tick();
    if (suitCounts[suit] == 4) flushDraw = true;
  }
  if (flushDraw) bonus += boardCount == 3 ? 150 : 190;
  const int outs = countStraightOuts(hole, board, boardCount, gate);
  if (outs >= 2) {
    bonus += boardCount == 3 ? 115 : 145;
  } else if (outs == 1) {
    bonus += boardCount == 3 ? 55 : 75;
  }
  return bonus > 320 ? 320 : bonus;
}

int playersBehind(const PublicState& state, const int seat, YieldGate& gate) {
  int behind = 0;
  for (int step = 1; step < kPlayers; ++step) {
    gate.tick();
    const int other = (seat + step) % kPlayers;
    const uint8_t bit = seatBit(other);
    if ((state.dealtMask & bit) == 0) continue;
    if (state.foldedMask & bit) continue;
    if (state.allInMask & bit) continue;
    if (state.stacks[other] <= 0) continue;
    ++behind;
  }
  return behind;
}

Action safeFallback(const LegalActions& legal) {
  if (legal.canCheck) return checkAction();
  if (legal.canCall) return callAction();
  if (legal.canFold) return foldAction();
  if (legal.canAllIn) return allInAction();
  return foldAction();
}

int computeRaiseTo(const PublicState& state, const LegalActions& legal, const AiDifficulty difficulty,
                   const int strength, const int pot, Rng& rng, YieldGate& gate) {
  int numerator = 1;
  int denominator = 2;
  switch (difficulty) {
    case AiDifficulty::Easy:
      numerator = 1;
      denominator = 3;
      break;
    case AiDifficulty::Normal:
      numerator = 1;
      denominator = 2;
      if (strength >= 760) numerator = 2, denominator = 3;
      break;
    case AiDifficulty::Hard:
      numerator = 3;
      denominator = 4;
      if (strength >= 820)
        numerator = 1, denominator = 1;
      else if (strength < 520)
        numerator = 2, denominator = 3;
      break;
  }
  gate.tick();
  int target = state.currentBet + ((pot + legal.toCall) * numerator) / denominator;
  // A small seeded variation keeps repeated hands from being identical while
  // never stepping outside the legal range.
  if (difficulty == AiDifficulty::Easy && rng.below(3) == 0) target -= legal.minRaiseTo / 5;
  if (difficulty == AiDifficulty::Hard && rng.below(5) == 0) target += legal.minRaiseTo / 6;
  if (target < legal.minRaiseTo) target = legal.minRaiseTo;
  if (target > legal.maxRaiseTo) target = legal.maxRaiseTo;
  return target;
}

bool shouldBluff(const PublicState& state, const int seat, const AiDifficulty difficulty, const int behind, Rng& rng,
                 YieldGate& gate) {
  (void)seat;
  gate.tick();
  const int roll = static_cast<int>(rng.below(100));
  switch (difficulty) {
    case AiDifficulty::Easy:
      // Loose and unselective: bluffs regardless of position, more often than
      // Hard's carefully chosen spots.
      return roll < 22;
    case AiDifficulty::Normal:
      return roll < (behind <= 1 ? 16 : 8);
    case AiDifficulty::Hard:
      // Selective: late position in a small pot, nearly never multiway.
      if (behind == 0 && totalPot(state) <= state.bigBlind * 8) return roll < 18;
      return roll < 4;
  }
  return false;
}

}  // namespace

int estimatePreflopStrength(const Card hole[2]) {
  if (!cardValid(hole[0]) || !cardValid(hole[1])) return 0;
  int high = cardRank(hole[0]);
  int low = cardRank(hole[1]);
  if (high < low) {
    const int tmp = high;
    high = low;
    low = tmp;
  }
  const bool pair = high == low;
  const bool suited = cardSuit(hole[0]) == cardSuit(hole[1]);
  if (pair) {
    return clamp1000(520 + (high - 2) * 40);
  }
  int strength = (high - 2) * 26 + (low - 2) * 16;
  if (suited) strength += 55;
  const int gap = high - low;
  if (gap == 1) {
    strength += suited ? 42 : 30;
  } else if (gap == 2) {
    strength += 16;
  } else if (gap == 3) {
    strength += 6;
  }
  // High cards with a weak kicker are still playable, low offsuit junk is not.
  if (high >= 12) strength += 20;
  return clamp1000(strength);
}

int estimatePostflopStrength(const Card hole[2], const Card* board, const int boardCount) {
  if (!cardValid(hole[0]) || !cardValid(hole[1]) || board == nullptr || boardCount < 3 || boardCount > 5) return 0;
  Card cards[7];
  cards[0] = hole[0];
  cards[1] = hole[1];
  for (int i = 0; i < boardCount; ++i) cards[2 + i] = board[i];
  const HandValue value = evaluateBest(cards, 2 + boardCount);
  const HandCategory category = static_cast<HandCategory>(value.score.category);
  int strength = rankStrengthBase(category);
  const int top = value.valid ? value.score.ranks[0] : 0;
  switch (category) {
    case HandCategory::HighCard:
      strength += (top - 2) * 9;
      break;
    case HandCategory::OnePair:
      strength += (top - 2) * 10;
      break;
    case HandCategory::TwoPair:
      strength += (value.score.ranks[0] - 2) * 7 + (value.score.ranks[1] - 2) * 3;
      break;
    case HandCategory::ThreeOfKind:
      strength += (top - 2) * 8;
      break;
    case HandCategory::Straight:
    case HandCategory::Flush:
      strength += (top - 5) * 5;
      break;
    default:
      break;
  }
  return clamp1000(strength);
}

Action chooseAiAction(const PublicState& state, const int seat, const Card hole[2], const AiDifficulty difficulty,
                      const uint64_t seed, const AiYieldFn yield) {
  if (seat < 0 || seat >= kPlayers) return foldAction();
  const LegalActions legal = legalActions(state, seat);
  if (state.complete) return safeFallback(legal);
  if (!legal.canFold && !legal.canCheck && !legal.canCall && !legal.canBetOrRaise && !legal.canAllIn) {
    return foldAction();
  }
  if (!cardValid(hole[0]) || !cardValid(hole[1])) return safeFallback(legal);

  YieldGate gate;
  gate.yield = yield;
  Rng rng = makeRng(seed);
  gate.tick();

  const int behind = playersBehind(state, seat, gate);
  int positionBonus = 0;
  if (behind == 0)
    positionBonus = 85;
  else if (behind == 1)
    positionBonus = 45;
  else if (behind == 2)
    positionBonus = 10;
  if (difficulty == AiDifficulty::Hard)
    positionBonus = positionBonus * 3 / 2;
  else if (difficulty == AiDifficulty::Easy)
    positionBonus = positionBonus / 2;

  const bool preflop = state.boardCount < 3;
  int made = 0;
  int draws = 0;
  if (preflop) {
    made = estimatePreflopStrength(hole);
  } else {
    made = estimatePostflopStrength(hole, state.board, state.boardCount);
    // Reuse evaluateBest for the category so draw detection matches made hands.
    Card cards[7];
    cards[0] = hole[0];
    cards[1] = hole[1];
    for (int i = 0; i < state.boardCount; ++i) cards[2 + i] = state.board[i];
    const HandValue value = evaluateBest(cards, 2 + state.boardCount);
    draws = drawBonus(hole, state.board, state.boardCount, static_cast<HandCategory>(value.score.category), gate);
  }
  int drawWeight = 0;
  switch (difficulty) {
    case AiDifficulty::Easy:
      drawWeight = 350;
      break;
    case AiDifficulty::Normal:
      drawWeight = 750;
      break;
    case AiDifficulty::Hard:
      drawWeight = 1000;
      break;
  }
  const int drawEquity = draws * drawWeight / 1000;
  const int equity = clamp1000(made + drawEquity + positionBonus / 2);
  const int pot = totalPot(state);
  const int stack = state.stacks[seat];
  const int bigBlind = state.bigBlind > 0 ? state.bigBlind : 1;
  const bool shortStack = stack <= bigBlind * 5;

  auto finish = [&](const Action& action) {
    gate.finish();
    if (actionIsLegal(state, seat, action)) return action;
    return safeFallback(legal);
  };

  if (legal.toCall == 0) {
    // No bet to face. Value bet, pressure shove, or occasionally bluff/check.
    int valueThreshold = 520;
    if (difficulty == AiDifficulty::Easy)
      valueThreshold = 650;
    else if (difficulty == AiDifficulty::Hard)
      valueThreshold = 470;

    bool wantValue = equity >= valueThreshold;
    bool wantPressure = shortStack && (difficulty == AiDifficulty::Hard || difficulty == AiDifficulty::Normal) &&
                        equity >= (difficulty == AiDifficulty::Hard ? 430 : 560);
    bool wantBluff = !wantValue && !wantPressure && shouldBluff(state, seat, difficulty, behind, rng, gate);

    if ((wantValue || wantPressure) && legal.canAllIn && shortStack && difficulty == AiDifficulty::Hard &&
        equity >= 520) {
      return finish(allInAction());
    }
    if (wantValue && legal.canBetOrRaise) {
      const int target = computeRaiseTo(state, legal, difficulty, equity, pot, rng, gate);
      return finish(state.currentBet == 0 ? betAction(target) : raiseAction(target));
    }
    if (wantPressure && legal.canAllIn && !legal.canBetOrRaise) return finish(allInAction());
    if (wantBluff && legal.canBetOrRaise && rng.below(100) < (difficulty == AiDifficulty::Hard ? 70 : 85)) {
      int target = computeRaiseTo(state, legal, difficulty, equity, pot, rng, gate);
      // Keep bluffs on the smaller side unless Hard has chosen the spot.
      if (difficulty == AiDifficulty::Easy)
        target = legal.minRaiseTo;
      else if (difficulty == AiDifficulty::Normal) {
        target = state.currentBet + ((pot + legal.toCall) / 3);
      }
      if (target < legal.minRaiseTo) target = legal.minRaiseTo;
      if (target > legal.maxRaiseTo) target = legal.maxRaiseTo;
      return finish(state.currentBet == 0 ? betAction(target) : raiseAction(target));
    }
    if (legal.canCheck) return finish(checkAction());
    if (legal.canFold) return finish(foldAction());
    return finish(safeFallback(legal));
  }

  // Facing a bet.
  const int callCost = legal.callAmount;
  const int potOdds = (callCost * 1000) / (pot + callCost > 0 ? pot + callCost : 1);
  int threshold = 0;
  switch (difficulty) {
    case AiDifficulty::Easy:
      // Very loose, largely ignores pot odds; even weak hands call small bets.
      threshold = potOdds * 55 / 100;
      if (callCost <= bigBlind) threshold -= 80;
      break;
    case AiDifficulty::Normal:
      threshold = potOdds + 25;
      break;
    case AiDifficulty::Hard:
      threshold = potOdds + 10;
      // A deep stack with a real draw has implied odds; Hard uses them.
      if (!preflop && draws >= 100 && stack > bigBlind * 12) threshold -= 60;
      break;
  }
  if (threshold < 0) threshold = 0;

  const bool strongValue =
      equity >= (difficulty == AiDifficulty::Easy ? 720 : (difficulty == AiDifficulty::Hard ? 560 : 640));
  const bool canRaise = legal.canBetOrRaise;
  const bool wantBluffRaise = !strongValue && canRaise && shouldBluff(state, seat, difficulty, behind, rng, gate) &&
                              rng.below(100) < (difficulty == AiDifficulty::Hard ? 55 : 70);

  if (strongValue && legal.canAllIn && shortStack && difficulty != AiDifficulty::Easy && equity >= 620) {
    return finish(allInAction());
  }
  if (strongValue && canRaise) {
    const int target = computeRaiseTo(state, legal, difficulty, equity, pot, rng, gate);
    return finish(state.currentBet == 0 ? betAction(target) : raiseAction(target));
  }
  if (wantBluffRaise) {
    int target = legal.minRaiseTo;
    if (difficulty == AiDifficulty::Hard) target = computeRaiseTo(state, legal, difficulty, equity, pot, rng, gate);
    return finish(state.currentBet == 0 ? betAction(target) : raiseAction(target));
  }
  if (legal.canAllIn && shortStack && difficulty == AiDifficulty::Hard && equity >= threshold + 160 &&
      legal.maxRaiseTo > state.currentBet) {
    return finish(allInAction());
  }
  if (equity >= threshold && legal.canCall) return finish(callAction());
  if (legal.canFold) return finish(foldAction());
  return finish(safeFallback(legal));
}

}  // namespace poker
