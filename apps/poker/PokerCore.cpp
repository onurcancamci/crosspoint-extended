#include "PokerCore.h"

#include <cstdio>
#include <cstring>

namespace poker {

namespace {

void sortRanksDesc(uint8_t* ranks, int count) {
  for (int i = 1; i < count; ++i) {
    const uint8_t value = ranks[i];
    int j = i - 1;
    while (j >= 0 && ranks[j] < value) {
      ranks[j + 1] = ranks[j];
      --j;
    }
    ranks[j + 1] = value;
  }
}

int popcount8(uint8_t mask) {
  int count = 0;
  while (mask != 0) {
    count += mask & 1u;
    mask = static_cast<uint8_t>(mask >> 1);
  }
  return count;
}

int straightHighFromRanks(const uint8_t sorted[5]) {
  // sorted is descending, unique. Check 5-card straight including the wheel.
  if (sorted[0] - sorted[4] == 4 && sorted[0] + sorted[1] + sorted[2] + sorted[3] + sorted[4] == 5 * sorted[2]) {
    return sorted[0];
  }
  // Wheel: A,5,4,3,2
  if (sorted[0] == 14 && sorted[1] == 5 && sorted[2] == 4 && sorted[3] == 3 && sorted[4] == 2) return 5;
  return 0;
}

HandScore scoreOfFive(const Card cards[5]) {
  HandScore score{};
  uint8_t ranks[5];
  uint8_t countByRank[15] = {};
  uint8_t suitCounts[4] = {};
  for (int i = 0; i < 5; ++i) {
    const uint8_t rank = cardRank(cards[i]);
    const uint8_t suit = cardSuit(cards[i]);
    ranks[i] = rank;
    ++countByRank[rank];
    ++suitCounts[suit];
  }
  sortRanksDesc(ranks, 5);
  bool flush = false;
  for (int suit = 0; suit < 4; ++suit) {
    if (suitCounts[suit] == 5) flush = true;
  }

  uint8_t uniqueRanks[5];
  int uniqueCount = 0;
  for (int i = 0; i < 5; ++i) {
    if (i == 0 || ranks[i] != ranks[i - 1]) uniqueRanks[uniqueCount++] = ranks[i];
  }
  int straightHigh = 0;
  if (uniqueCount == 5) straightHigh = straightHighFromRanks(uniqueRanks);

  if (flush && straightHigh > 0) {
    score.category = static_cast<uint8_t>(HandCategory::StraightFlush);
    score.ranks[0] = static_cast<uint8_t>(straightHigh);
    return score;
  }

  int quadRank = 0;
  int tripRank = 0;
  int pairRankHigh = 0;
  int pairRankLow = 0;
  for (int rank = 14; rank >= 2; --rank) {
    if (countByRank[rank] == 4) {
      quadRank = rank;
    } else if (countByRank[rank] == 3) {
      if (tripRank == 0) tripRank = rank;
    } else if (countByRank[rank] == 2) {
      if (pairRankHigh == 0) {
        pairRankHigh = rank;
      } else if (pairRankLow == 0) {
        pairRankLow = rank;
      }
    }
  }

  if (quadRank != 0) {
    score.category = static_cast<uint8_t>(HandCategory::FourOfKind);
    score.ranks[0] = static_cast<uint8_t>(quadRank);
    for (int i = 0; i < 5; ++i) {
      if (ranks[i] != quadRank) {
        score.ranks[1] = ranks[i];
        break;
      }
    }
    return score;
  }

  if (tripRank != 0 && pairRankHigh != 0) {
    score.category = static_cast<uint8_t>(HandCategory::FullHouse);
    score.ranks[0] = static_cast<uint8_t>(tripRank);
    score.ranks[1] = static_cast<uint8_t>(pairRankHigh);
    return score;
  }

  if (flush) {
    score.category = static_cast<uint8_t>(HandCategory::Flush);
    for (int i = 0; i < 5; ++i) score.ranks[i] = ranks[i];
    return score;
  }

  if (straightHigh > 0) {
    score.category = static_cast<uint8_t>(HandCategory::Straight);
    score.ranks[0] = static_cast<uint8_t>(straightHigh);
    return score;
  }

  if (tripRank != 0) {
    score.category = static_cast<uint8_t>(HandCategory::ThreeOfKind);
    score.ranks[0] = static_cast<uint8_t>(tripRank);
    int out = 1;
    for (int i = 0; i < 5 && out < 3; ++i) {
      if (ranks[i] != tripRank) score.ranks[out++] = ranks[i];
    }
    return score;
  }

  if (pairRankHigh != 0 && pairRankLow != 0) {
    score.category = static_cast<uint8_t>(HandCategory::TwoPair);
    score.ranks[0] = static_cast<uint8_t>(pairRankHigh);
    score.ranks[1] = static_cast<uint8_t>(pairRankLow);
    for (int i = 0; i < 5; ++i) {
      if (ranks[i] != pairRankHigh && ranks[i] != pairRankLow) {
        score.ranks[2] = ranks[i];
        break;
      }
    }
    return score;
  }

  if (pairRankHigh != 0) {
    score.category = static_cast<uint8_t>(HandCategory::OnePair);
    score.ranks[0] = static_cast<uint8_t>(pairRankHigh);
    int out = 1;
    for (int i = 0; i < 5 && out < 4; ++i) {
      if (ranks[i] != pairRankHigh) score.ranks[out++] = ranks[i];
    }
    return score;
  }

  score.category = static_cast<uint8_t>(HandCategory::HighCard);
  for (int i = 0; i < 5; ++i) score.ranks[i] = ranks[i];
  return score;
}

void sortHandCardsDesc(Card cards[5]) {
  for (int i = 1; i < 5; ++i) {
    const Card value = cards[i];
    int j = i - 1;
    while (j >= 0) {
      const uint8_t rankA = cardRank(cards[j]);
      const uint8_t rankB = cardRank(value);
      if (rankA > rankB || (rankA == rankB && cards[j].id >= value.id)) break;
      cards[j + 1] = cards[j];
      --j;
    }
    cards[j + 1] = value;
  }
}

}  // namespace

char rankChar(const uint8_t rank) {
  static constexpr char kChars[] = "23456789TJQKA";
  if (rank < 2 || rank > 14) return '?';
  return kChars[rank - 2];
}

const char* rankName(const uint8_t rank) {
  static constexpr const char* kNames[] = {"Two",  "Three", "Four", "Five",  "Six",  "Seven", "Eight",
                                           "Nine", "Ten",   "Jack", "Queen", "King", "Ace"};
  if (rank < 2 || rank > 14) return "?";
  return kNames[rank - 2];
}

const char* rankPluralName(const uint8_t rank) {
  static constexpr const char* kNames[] = {"Twos",  "Threes", "Fours", "Fives",  "Sixes", "Sevens", "Eights",
                                           "Nines", "Tens",   "Jacks", "Queens", "Kings", "Aces"};
  if (rank < 2 || rank > 14) return "?";
  return kNames[rank - 2];
}

char suitLetter(const uint8_t suit) {
  static constexpr char kLetters[] = "CDHS";
  return suit < 4 ? kLetters[suit] : '?';
}

const char* suitName(const uint8_t suit) {
  static constexpr const char* kNames[] = {"Clubs", "Diamonds", "Hearts", "Spades"};
  return suit < 4 ? kNames[suit] : "?";
}

void Rng::seed(uint64_t value) { state = value == 0 ? 0x9E3779B97F4A7C15ULL : value; }

uint64_t Rng::next() {
  uint64_t x = state;
  x ^= x >> 12;
  x ^= x << 25;
  x ^= x >> 27;
  state = x;
  return x * 2685821657736338717ULL;
}

uint32_t Rng::below(const uint32_t bound) {
  if (bound == 0) return 0;
  return static_cast<uint32_t>(next() % bound);
}

Rng makeRng(const uint64_t seed) {
  Rng rng;
  rng.seed(seed);
  return rng;
}

void makeOrderedDeck(Card out[52]) {
  for (int id = 0; id < 52; ++id) out[id] = Card{static_cast<uint8_t>(id)};
}

bool isDeckPermutation(const Card deck[52]) {
  uint64_t seen = 0;
  for (int i = 0; i < 52; ++i) {
    if (!cardValid(deck[i])) return false;
    const uint64_t bit = 1ULL << deck[i].id;
    if (seen & bit) return false;
    seen |= bit;
  }
  return seen == ((1ULL << 52) - 1ULL);
}

void shuffleDeck(Card deck[52], Rng& rng) {
  for (int i = 51; i > 0; --i) {
    const int j = static_cast<int>(rng.below(static_cast<uint32_t>(i + 1)));
    const Card tmp = deck[i];
    deck[i] = deck[j];
    deck[j] = tmp;
  }
}

Card drawCard(Card deck[52], uint8_t& next) {
  if (next >= 52) return Card{};
  return deck[next++];
}

void Deck::resetOrdered() {
  makeOrderedDeck(cards);
  next = 0;
}

void Deck::shuffle(Rng& rng) {
  resetOrdered();
  shuffleDeck(cards, rng);
}

Card Deck::draw() {
  if (next >= 52) return Card{};
  return cards[next++];
}

int compareHandScore(const HandScore& a, const HandScore& b) {
  if (a.category != b.category) return a.category < b.category ? -1 : 1;
  for (int i = 0; i < 5; ++i) {
    if (a.ranks[i] != b.ranks[i]) return a.ranks[i] < b.ranks[i] ? -1 : 1;
  }
  return 0;
}

bool handScoreBetter(const HandScore& a, const HandScore& b) { return compareHandScore(a, b) > 0; }

HandScore evaluateFive(const Card cards[5]) { return scoreOfFive(cards); }

HandValue evaluateBest(const Card* cards, const int count) {
  HandValue best{};
  if (cards == nullptr || count < 5) return best;
  if (count == 5) {
    for (int i = 0; i < 5; ++i) best.cards[i] = cards[i];
    best.score = evaluateFive(best.cards);
    best.valid = true;
    sortHandCardsDesc(best.cards);
    return best;
  }
  // Choose 5 of `count` (at most 21 combinations for 7 cards).
  Card chosen[5];
  for (int a = 0; a < count - 4; ++a) {
    for (int b = a + 1; b < count - 3; ++b) {
      for (int c = b + 1; c < count - 2; ++c) {
        for (int d = c + 1; d < count - 1; ++d) {
          for (int e = d + 1; e < count; ++e) {
            chosen[0] = cards[a];
            chosen[1] = cards[b];
            chosen[2] = cards[c];
            chosen[3] = cards[d];
            chosen[4] = cards[e];
            const HandScore score = evaluateFive(chosen);
            if (!best.valid || handScoreBetter(score, best.score)) {
              best.score = score;
              for (int i = 0; i < 5; ++i) best.cards[i] = chosen[i];
              best.valid = true;
            }
          }
        }
      }
    }
  }
  if (best.valid) sortHandCardsDesc(best.cards);
  return best;
}

bool handValueBetter(const HandValue& a, const HandValue& b) {
  if (!a.valid) return false;
  if (!b.valid) return true;
  return handScoreBetter(a.score, b.score);
}

const char* handCategoryName(const HandCategory category) {
  switch (category) {
    case HandCategory::HighCard:
      return "High Card";
    case HandCategory::OnePair:
      return "Pair";
    case HandCategory::TwoPair:
      return "Two Pair";
    case HandCategory::ThreeOfKind:
      return "Three of a Kind";
    case HandCategory::Straight:
      return "Straight";
    case HandCategory::Flush:
      return "Flush";
    case HandCategory::FullHouse:
      return "Full House";
    case HandCategory::FourOfKind:
      return "Four of a Kind";
    case HandCategory::StraightFlush:
      return "Straight Flush";
    default:
      return "";
  }
}

void formatHandName(const HandValue& value, char* out, const int cap) {
  if (out == nullptr || cap <= 0) return;
  out[0] = '\0';
  if (!value.valid) return;
  const HandScore& score = value.score;
  const HandCategory category = static_cast<HandCategory>(score.category);
  switch (category) {
    case HandCategory::HighCard:
      std::snprintf(out, static_cast<size_t>(cap), "High Card, %s", rankName(score.ranks[0]));
      return;
    case HandCategory::OnePair:
      std::snprintf(out, static_cast<size_t>(cap), "Pair, %s", rankPluralName(score.ranks[0]));
      return;
    case HandCategory::TwoPair:
      std::snprintf(out, static_cast<size_t>(cap), "Two Pair, %s and %s", rankPluralName(score.ranks[0]),
                    rankPluralName(score.ranks[1]));
      return;
    case HandCategory::ThreeOfKind:
      std::snprintf(out, static_cast<size_t>(cap), "Three of a Kind, %s", rankPluralName(score.ranks[0]));
      return;
    case HandCategory::Straight:
      std::snprintf(out, static_cast<size_t>(cap), "Straight, %s high", rankName(score.ranks[0]));
      return;
    case HandCategory::Flush:
      std::snprintf(out, static_cast<size_t>(cap), "Flush, %s high", rankName(score.ranks[0]));
      return;
    case HandCategory::FullHouse:
      std::snprintf(out, static_cast<size_t>(cap), "Full House, %s over %s", rankPluralName(score.ranks[0]),
                    rankPluralName(score.ranks[1]));
      return;
    case HandCategory::FourOfKind:
      std::snprintf(out, static_cast<size_t>(cap), "Four of a Kind, %s", rankPluralName(score.ranks[0]));
      return;
    case HandCategory::StraightFlush:
      std::snprintf(out, static_cast<size_t>(cap), "Straight Flush, %s high", rankName(score.ranks[0]));
      return;
    default:
      return;
  }
}

bool cardInHandValue(const HandValue& value, Card card) {
  if (!value.valid || !cardValid(card)) return false;
  for (int i = 0; i < 5; ++i) {
    if (sameCard(value.cards[i], card)) return true;
  }
  return false;
}

bool buildPots(const int contributions[kPlayers], const uint8_t foldedMask, PotResult& out) {
  out = PotResult{};
  if (contributions == nullptr) return false;
  int total = 0;
  int maxContrib = 0;
  int secondContrib = 0;
  int maxSeat = -1;
  int maxCount = 0;
  for (int seat = 0; seat < kPlayers; ++seat) {
    const int value = contributions[seat];
    if (value < 0) return false;
    total += value;
    if (value > maxContrib) {
      secondContrib = maxContrib;
      maxContrib = value;
      maxSeat = seat;
      maxCount = 1;
    } else if (value == maxContrib) {
      ++maxCount;
    } else if (value > secondContrib) {
      secondContrib = value;
    }
  }
  out.contributedTotal = total;
  if (maxCount == 1 && maxContrib > secondContrib && maxSeat >= 0) {
    out.uncalledSeat = maxSeat;
    out.uncalledAmount = maxContrib - secondContrib;
  }
  int adjusted[kPlayers];
  for (int seat = 0; seat < kPlayers; ++seat) adjusted[seat] = contributions[seat];
  if (out.uncalledSeat >= 0) adjusted[out.uncalledSeat] -= out.uncalledAmount;
  out.totalPot = total - out.uncalledAmount;

  int levels[kPlayers];
  int levelCount = 0;
  for (int seat = 0; seat < kPlayers; ++seat) {
    const int value = adjusted[seat];
    if (value <= 0) continue;
    bool exists = false;
    for (int i = 0; i < levelCount; ++i) {
      if (levels[i] == value) {
        exists = true;
        break;
      }
    }
    if (!exists) levels[levelCount++] = value;
  }
  for (int i = 1; i < levelCount; ++i) {
    const int value = levels[i];
    int j = i - 1;
    while (j >= 0 && levels[j] > value) {
      levels[j + 1] = levels[j];
      --j;
    }
    levels[j + 1] = value;
  }

  uint8_t nonFoldedMask = 0;
  for (int seat = 0; seat < kPlayers; ++seat) {
    if ((foldedMask & seatBit(seat)) == 0) nonFoldedMask |= seatBit(seat);
  }

  int prev = 0;
  for (int li = 0; li < levelCount; ++li) {
    const int level = levels[li];
    const int width = level - prev;
    int amount = 0;
    uint8_t contributors = 0;
    uint8_t eligible = 0;
    for (int seat = 0; seat < kPlayers; ++seat) {
      if (adjusted[seat] >= level) {
        amount += width;
        contributors |= seatBit(seat);
        if ((foldedMask & seatBit(seat)) == 0) eligible |= seatBit(seat);
      }
    }
    prev = level;
    if (amount <= 0) continue;
    if ((eligible & nonFoldedMask) == 0) {
      if (out.count > 0) {
        out.pots[out.count - 1].amount += amount;
        out.pots[out.count - 1].contributorMask |= contributors;
        continue;
      }
      eligible = nonFoldedMask;
    }
    if (out.count < kMaxPots) {
      out.pots[out.count].amount = amount;
      out.pots[out.count].eligibleMask = eligible;
      out.pots[out.count].contributorMask = contributors;
      ++out.count;
    } else {
      out.pots[kMaxPots - 1].amount += amount;
      out.pots[kMaxPots - 1].eligibleMask |= eligible;
      out.pots[kMaxPots - 1].contributorMask |= contributors;
    }
  }
  return true;
}

int nextSeatWithMask(const uint8_t mask, const int from) {
  if (mask == 0) return -1;
  for (int step = 1; step <= kPlayers; ++step) {
    const int seat = (from + step) % kPlayers;
    if (mask & seatBit(seat)) return seat;
  }
  return -1;
}

int nextLiveSeat(const int stacks[kPlayers], const int from) {
  uint8_t mask = 0;
  for (int seat = 0; seat < kPlayers; ++seat) {
    if (stacks[seat] > 0) mask |= seatBit(seat);
  }
  return nextSeatWithMask(mask, from);
}

const char* actionTypeName(const ActionType type) {
  switch (type) {
    case ActionType::Fold:
      return "FOLD";
    case ActionType::Check:
      return "CHECK";
    case ActionType::Call:
      return "CALL";
    case ActionType::Bet:
      return "BET";
    case ActionType::Raise:
      return "RAISE";
    case ActionType::AllIn:
      return "ALL-IN";
    default:
      return "";
  }
}

LegalActions legalActions(const PublicState& state, const int seat) {
  LegalActions out;
  if (seat < 0 || seat >= kPlayers) return out;
  if (state.complete) return out;
  if ((state.dealtMask & seatBit(seat)) == 0) return out;
  if ((state.foldedMask & seatBit(seat)) != 0) return out;
  if ((state.allInMask & seatBit(seat)) != 0) return out;
  if (state.stacks[seat] <= 0) return out;

  out.toCall = state.currentBet > state.bets[seat] ? state.currentBet - state.bets[seat] : 0;
  out.canFold = true;
  out.canCheck = out.toCall == 0;
  out.canCall = out.toCall > 0;
  out.callAmount = out.canCall ? (out.toCall < state.stacks[seat] ? out.toCall : state.stacks[seat]) : 0;

  int minRaise = 0;
  if (!state.fullBet) {
    minRaise = state.currentBet < state.bigBlind ? state.bigBlind : state.currentBet + state.minRaiseIncrement;
  } else {
    minRaise = state.currentBet + state.minRaiseIncrement;
  }
  out.minRaiseTo = minRaise;
  out.maxRaiseTo = state.bets[seat] + state.stacks[seat];

  const bool locked = (state.raiseLockedMask & seatBit(seat)) != 0;
  out.canBetOrRaise =
      !locked && state.stacks[seat] > out.toCall && out.maxRaiseTo > state.currentBet && out.maxRaiseTo >= minRaise;
  out.canAllIn = state.stacks[seat] > 0 && (out.maxRaiseTo <= state.currentBet || !locked);
  return out;
}

bool actionIsLegal(const PublicState& state, const int seat, const Action& action, LegalActions* out) {
  const LegalActions legal = legalActions(state, seat);
  if (out != nullptr) *out = legal;
  switch (action.type) {
    case ActionType::Fold:
      return legal.canFold;
    case ActionType::Check:
      return legal.canCheck;
    case ActionType::Call:
      return legal.canCall;
    case ActionType::Bet:
      if (state.currentBet != 0 || !legal.canBetOrRaise) return false;
      return action.amount >= legal.minRaiseTo && action.amount <= legal.maxRaiseTo && action.amount > state.bets[seat];
    case ActionType::Raise:
      if (state.currentBet == 0 || !legal.canBetOrRaise) return false;
      return action.amount >= legal.minRaiseTo && action.amount <= legal.maxRaiseTo && action.amount > state.bets[seat];
    case ActionType::AllIn:
      return legal.canAllIn;
  }
  return false;
}

bool HandState::needsToAct(const int seat) const {
  if (seat < 0 || seat >= kPlayers) return false;
  const uint8_t bit = seatBit(seat);
  if ((dealtMask & bit) == 0) return false;
  if ((foldedMask & bit) != 0) return false;
  if ((allInMask & bit) != 0) return false;
  if (stacks[seat] <= 0) return false;
  if ((actedMask & bit) == 0) return true;
  return bets[seat] < currentBet;
}

int HandState::findNeedsFromInclusive(const int startSeat) const {
  if (startSeat < 0 || startSeat >= kPlayers) return -1;
  for (int step = 0; step < kPlayers; ++step) {
    const int seat = (startSeat + step) % kPlayers;
    if (needsToAct(seat)) return seat;
  }
  return -1;
}

int HandState::findNextNeedsAfter(const int seat) const {
  for (int step = 1; step <= kPlayers; ++step) {
    const int candidate = (seat + step) % kPlayers;
    if (needsToAct(candidate)) return candidate;
  }
  return -1;
}

int HandState::nonFoldedCount() const { return popcount8(static_cast<uint8_t>(dealtMask & ~foldedMask)); }

int HandState::activeNonAllInCount() const {
  return popcount8(static_cast<uint8_t>(dealtMask & ~foldedMask & ~allInMask));
}

int HandState::onlyActiveNonAllIn() const {
  for (int seat = 0; seat < kPlayers; ++seat) {
    const uint8_t bit = seatBit(seat);
    if ((dealtMask & bit) != 0 && (foldedMask & bit) == 0 && (allInMask & bit) == 0 && stacks[seat] > 0) return seat;
  }
  return -1;
}

void HandState::postBlind(const int seat, const int amount) {
  const int pay = stacks[seat] < amount ? stacks[seat] : amount;
  if (pay <= 0) return;
  stacks[seat] -= pay;
  bets[seat] += pay;
  committed[seat] += pay;
  if (stacks[seat] == 0) allInMask |= seatBit(seat);
}

bool HandState::start(const int startStacks[kPlayers], const int button, const int sb, const int bb,
                      const Card deckOrder[52]) {
  if (startStacks == nullptr || deckOrder == nullptr) return false;
  if (button < 0 || button >= kPlayers) return false;
  if (sb <= 0 || bb < sb) return false;
  if (!isDeckPermutation(deckOrder)) return false;
  uint8_t live = 0;
  for (int seat = 0; seat < kPlayers; ++seat) {
    if (startStacks[seat] < 0) return false;
    if (startStacks[seat] > 0) live |= seatBit(seat);
  }
  if (popcount8(live) < 2) return false;
  if ((live & seatBit(button)) == 0) return false;

  *this = HandState{};
  result = HandResult{};
  dealtMask = live;
  buttonSeat = static_cast<uint8_t>(button);
  smallBlind = sb;
  bigBlind = bb;
  for (int seat = 0; seat < kPlayers; ++seat) {
    stacks[seat] = startStacks[seat];
    hole[seat][0] = Card{};
    hole[seat][1] = Card{};
  }
  for (int i = 0; i < 52; ++i) deck.cards[i] = deckOrder[i];
  deck.next = 0;

  const int liveCount = popcount8(live);
  if (liveCount == 2) {
    smallBlindSeat = buttonSeat;
    bigBlindSeat = static_cast<uint8_t>(nextSeatWithMask(live, buttonSeat));
  } else {
    smallBlindSeat = static_cast<uint8_t>(nextSeatWithMask(live, buttonSeat));
    bigBlindSeat = static_cast<uint8_t>(nextSeatWithMask(live, smallBlindSeat));
  }

  // Two cards each, one at a time clockwise starting left of the button.
  const int first = nextSeatWithMask(live, buttonSeat);
  for (int round = 0; round < kHoleCards; ++round) {
    int seat = first;
    for (int n = 0; n < liveCount; ++n) {
      hole[seat][round] = deck.draw();
      seat = nextSeatWithMask(live, seat);
    }
  }

  postBlind(smallBlindSeat, smallBlind);
  postBlind(bigBlindSeat, bigBlind);

  street = Street::Preflop;
  currentBet = bigBlind;
  minRaiseIncrement = bigBlind;
  fullBet = true;
  setupPreflopAction();
  return true;
}

bool HandState::startWithRng(const int startStacks[kPlayers], const int button, const int sb, const int bb, Rng& rng) {
  if (startStacks == nullptr) return false;
  Card deckOrder[52];
  makeOrderedDeck(deckOrder);
  shuffleDeck(deckOrder, rng);
  return start(startStacks, button, sb, bb, deckOrder);
}

void HandState::setupPreflopAction() {
  actingSeat = kNoSeat;
  const int active = activeNonAllInCount();
  if (active == 0) {
    runOutAndShowdown();
    return;
  }
  if (active == 1) {
    const int lone = onlyActiveNonAllIn();
    if (lone >= 0 && bets[lone] >= currentBet) {
      runOutAndShowdown();
      return;
    }
  }
  const int start = nextSeatWithMask(dealtMask, bigBlindSeat);
  const int actorSeat = findNeedsFromInclusive(start);
  if (actorSeat >= 0) {
    actingSeat = static_cast<uint8_t>(actorSeat);
    return;
  }
  if (nonFoldedCount() <= 1) {
    finishFoldWin();
  } else if (street == Street::River) {
    finishShowdown();
  } else {
    runOutAndShowdown();
  }
}

PublicState HandState::publicState() const {
  PublicState state;
  for (int seat = 0; seat < kPlayers; ++seat) {
    state.stacks[seat] = stacks[seat];
    state.bets[seat] = bets[seat];
    state.committed[seat] = committed[seat];
  }
  for (int i = 0; i < kBoardCards; ++i) state.board[i] = board[i];
  state.boardCount = boardCount;
  state.dealtMask = dealtMask;
  state.foldedMask = foldedMask;
  state.allInMask = allInMask;
  state.buttonSeat = buttonSeat;
  state.smallBlindSeat = smallBlindSeat;
  state.bigBlindSeat = bigBlindSeat;
  state.smallBlind = smallBlind;
  state.bigBlind = bigBlind;
  state.street = street;
  state.currentBet = currentBet;
  state.minRaiseIncrement = minRaiseIncrement;
  state.actingSeat = actingSeat;
  state.actedMask = actedMask;
  state.raiseLockedMask = raiseLockedMask;
  state.fullBet = fullBet;
  state.complete = complete;
  state.showdown = showdown;
  return state;
}

bool HandState::applyAction(const int seat, const Action& action) {
  if (complete || actingSeat == kNoSeat || actingSeat != seat) return false;
  const PublicState before = publicState();
  LegalActions legal;
  if (!actionIsLegal(before, seat, action, &legal)) return false;

  const uint8_t bit = seatBit(seat);
  switch (action.type) {
    case ActionType::Fold:
      foldedMask |= bit;
      actedMask |= bit;
      raiseLockedMask |= bit;
      break;
    case ActionType::Check:
      actedMask |= bit;
      raiseLockedMask |= bit;
      break;
    case ActionType::Call: {
      const int pay = legal.callAmount;
      stacks[seat] -= pay;
      bets[seat] += pay;
      committed[seat] += pay;
      if (stacks[seat] == 0) allInMask |= bit;
      actedMask |= bit;
      raiseLockedMask |= bit;
      break;
    }
    case ActionType::Bet:
    case ActionType::Raise: {
      const int target = action.amount;
      const int add = target - bets[seat];
      if (add <= 0 || add > stacks[seat]) return false;
      const int oldCurrent = currentBet;
      stacks[seat] -= add;
      bets[seat] += add;
      committed[seat] += add;
      if (stacks[seat] == 0) allInMask |= bit;
      currentBet = target;
      minRaiseIncrement = target - oldCurrent;
      fullBet = true;
      actedMask |= bit;
      raiseLockedMask = bit;
      break;
    }
    case ActionType::AllIn: {
      const int total = bets[seat] + stacks[seat];
      const int pay = stacks[seat];
      stacks[seat] = 0;
      bets[seat] += pay;
      committed[seat] += pay;
      allInMask |= bit;
      actedMask |= bit;
      if (total > currentBet) {
        const int increase = total - currentBet;
        const int oldCurrent = currentBet;
        currentBet = total;
        (void)oldCurrent;
        if (increase >= minRaiseIncrement) {
          minRaiseIncrement = increase;
          fullBet = true;
          raiseLockedMask = bit;
        } else {
          raiseLockedMask |= bit;
        }
      } else {
        raiseLockedMask |= bit;
      }
      break;
    }
  }
  settleAfterAction(seat);
  return true;
}

void HandState::settleAfterAction(const int actorSeat) {
  if (nonFoldedCount() <= 1) {
    finishFoldWin();
    return;
  }
  const int next = findNextNeedsAfter(actorSeat);
  if (next >= 0) {
    actingSeat = static_cast<uint8_t>(next);
    return;
  }
  // Betting is complete for this street.
  if (street == Street::River) {
    finishShowdown();
    return;
  }
  if (activeNonAllInCount() <= 1) {
    runOutAndShowdown();
    return;
  }
  advanceStreet();
  const int first = nextSeatWithMask(dealtMask, buttonSeat);
  const int firstActor = findNeedsFromInclusive(first);
  if (firstActor >= 0) {
    actingSeat = static_cast<uint8_t>(firstActor);
  } else if (nonFoldedCount() <= 1) {
    finishFoldWin();
  } else if (street == Street::River) {
    finishShowdown();
  } else {
    runOutAndShowdown();
  }
}

void HandState::advanceStreet() {
  if (street == Street::River) return;
  Street next = static_cast<Street>(static_cast<uint8_t>(street) + 1);
  if (next > Street::River) next = Street::River;
  street = next;
  for (int seat = 0; seat < kPlayers; ++seat) bets[seat] = 0;
  currentBet = 0;
  minRaiseIncrement = bigBlind;
  fullBet = false;
  actedMask = 0;
  raiseLockedMask = 0;
  actingSeat = kNoSeat;

  if (burnCount < 3) burn[burnCount++] = deck.draw();
  int count = 1;
  if (street == Street::Flop) count = 3;
  for (int i = 0; i < count && boardCount < kBoardCards; ++i) {
    board[boardCount++] = deck.draw();
  }
}

void HandState::runOutAndShowdown() {
  wentRunout = true;
  while (street < Street::River) advanceStreet();
  finishShowdown();
}

void HandState::finishFoldWin() {
  int winner = -1;
  for (int seat = 0; seat < kPlayers; ++seat) {
    const uint8_t bit = seatBit(seat);
    if ((dealtMask & bit) != 0 && (foldedMask & bit) == 0) {
      winner = seat;
      break;
    }
  }
  PotResult potResult;
  buildPots(committed, foldedMask, potResult);
  if (potResult.uncalledSeat >= 0 && potResult.uncalledAmount > 0) {
    stacks[potResult.uncalledSeat] += potResult.uncalledAmount;
    result.refunds[potResult.uncalledSeat] += potResult.uncalledAmount;
  }
  result.showdown = false;
  result.runout = wentRunout;
  if (winner >= 0) {
    const int pot = potResult.totalPot;
    stacks[winner] += pot;
    result.payouts[winner] += pot;
    result.pots[0].amount = pot;
    result.pots[0].eligibleMask = seatBit(winner);
    result.pots[0].winnerMask = seatBit(winner);
    result.pots[0].payout[winner] = pot;
    result.potCount = 1;
    result.winnerMask = seatBit(winner);
  }
  revealedMask = 0;
  result.revealedMask = 0;
  complete = true;
  showdown = false;
  street = Street::Complete;
  actingSeat = kNoSeat;
}

void HandState::finishShowdown() {
  const uint8_t nonFolded = static_cast<uint8_t>(dealtMask & ~foldedMask);
  result.bestValid[0] = false;
  result.bestValid[1] = false;
  result.bestValid[2] = false;
  result.bestValid[3] = false;
  for (int seat = 0; seat < kPlayers; ++seat) {
    if ((nonFolded & seatBit(seat)) == 0) continue;
    Card seven[7];
    seven[0] = hole[seat][0];
    seven[1] = hole[seat][1];
    for (int i = 0; i < 5; ++i) seven[2 + i] = board[i];
    result.best[seat] = evaluateBest(seven, 7);
    result.bestValid[seat] = result.best[seat].valid;
  }

  PotResult potResult;
  buildPots(committed, foldedMask, potResult);
  if (potResult.uncalledSeat >= 0 && potResult.uncalledAmount > 0) {
    stacks[potResult.uncalledSeat] += potResult.uncalledAmount;
    result.refunds[potResult.uncalledSeat] += potResult.uncalledAmount;
  }
  result.showdown = true;
  result.runout = wentRunout;
  result.potCount = potResult.count;
  result.winnerMask = 0;

  for (int index = 0; index < potResult.count && index < kMaxPots; ++index) {
    const SidePot& pot = potResult.pots[index];
    PotAward& award = result.pots[index];
    award = PotAward{};
    award.amount = pot.amount;
    award.eligibleMask = static_cast<uint8_t>(pot.eligibleMask & nonFolded);
    if (award.eligibleMask == 0) award.eligibleMask = nonFolded;

    uint8_t winners = 0;
    HandScore bestScore{};
    bool haveBest = false;
    for (int seat = 0; seat < kPlayers; ++seat) {
      if ((award.eligibleMask & seatBit(seat)) == 0) continue;
      if (!result.bestValid[seat]) continue;
      if (!haveBest) {
        bestScore = result.best[seat].score;
        haveBest = true;
        winners = seatBit(seat);
      } else {
        const int cmp = compareHandScore(result.best[seat].score, bestScore);
        if (cmp > 0) {
          bestScore = result.best[seat].score;
          winners = seatBit(seat);
        } else if (cmp == 0) {
          winners |= seatBit(seat);
        }
      }
    }
    if (winners == 0) {
      for (int seat = 0; seat < kPlayers; ++seat) {
        if (award.eligibleMask & seatBit(seat)) {
          winners = seatBit(seat);
          break;
        }
      }
    }
    award.winnerMask = winners;
    result.winnerMask |= winners;
    const int winnerCount = popcount8(winners);
    if (winnerCount <= 0 || award.amount <= 0) continue;
    const int base = award.amount / winnerCount;
    int remainder = award.amount % winnerCount;
    for (int seat = 0; seat < kPlayers; ++seat) {
      if ((winners & seatBit(seat)) == 0) continue;
      award.payout[seat] += base;
      stacks[seat] += base;
      result.payouts[seat] += base;
    }
    for (int step = 1; step <= kPlayers && remainder > 0; ++step) {
      const int seat = (static_cast<int>(buttonSeat) + step) % kPlayers;
      if ((winners & seatBit(seat)) == 0) continue;
      award.payout[seat] += 1;
      stacks[seat] += 1;
      result.payouts[seat] += 1;
      --remainder;
    }
  }

  revealedMask = nonFolded;
  result.revealedMask = nonFolded;
  complete = true;
  showdown = true;
  street = Street::Complete;
  actingSeat = kNoSeat;
}

}  // namespace poker
