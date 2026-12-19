#pragma once

// Texas Hold'em rules for the Poker app.
//
// Freestanding by design: fixed-size structures, no heap, no renderer and no
// host ABI. The tournament, AI and screens build on the values declared here,
// and host tests exercise the rules without any device or firmware headers.

#include <cstddef>
#include <cstdint>

namespace poker {

constexpr int kPlayers = 4;
constexpr int kHumanSeat = 0;
constexpr int kStartingStack = 1500;
constexpr int kTotalChips = kStartingStack * kPlayers;
constexpr int kBoardCards = 5;
constexpr int kHoleCards = 2;
constexpr int kMaxPots = 8;
constexpr uint8_t kNoSeat = 0xFF;
constexpr uint8_t kInvalidCardId = 0xFF;

inline uint8_t seatBit(int seat) { return static_cast<uint8_t>(1u << seat); }

// ---------------------------------------------------------------------------
// Cards and deck
// ---------------------------------------------------------------------------

// Card id 0..51 = suit * 13 + (rank - 2), rank in 2..14 (ace = 14).
struct Card {
  uint8_t id = kInvalidCardId;
};

enum Suit : uint8_t { Clubs = 0, Diamonds = 1, Hearts = 2, Spades = 3 };

inline bool cardValid(const Card card) { return card.id < 52; }
inline uint8_t cardSuit(const Card card) { return static_cast<uint8_t>(card.id / 13); }
inline uint8_t cardRank(const Card card) { return static_cast<uint8_t>(2 + card.id % 13); }
inline Card makeCard(const uint8_t rank, const uint8_t suit) {
  if (rank < 2 || rank > 14 || suit >= 4) return Card{};
  return Card{static_cast<uint8_t>(suit * 13 + rank - 2)};
}
inline Card makeCardId(const uint8_t id) { return id < 52 ? Card{id} : Card{}; }
inline bool sameCard(const Card a, const Card b) { return a.id == b.id; }

char rankChar(uint8_t rank);
const char* rankName(uint8_t rank);        // "Two".."Ace"
const char* rankPluralName(uint8_t rank);  // "Twos".."Aces"
char suitLetter(uint8_t suit);             // C/D/H/S
const char* suitName(uint8_t suit);        // Clubs/Diamonds/Hearts/Spades

// Deterministic 64-bit xorshift* generator. A zero state is replaced on seed so
// a loaded or derived zero never sticks at zero.
struct Rng {
  uint64_t state = 0x9E3779B97F4A7C15ULL;

  void seed(uint64_t value);
  uint64_t next();
  uint32_t below(uint32_t bound);
};
Rng makeRng(uint64_t seed);

struct Deck {
  Card cards[52];
  uint8_t next = 0;

  void resetOrdered();
  void shuffle(Rng& rng);
  Card draw();
  int remaining() const { return 52 - static_cast<int>(next); }
};

void makeOrderedDeck(Card out[52]);
bool isDeckPermutation(const Card deck[52]);
void shuffleDeck(Card deck[52], Rng& rng);
Card drawCard(Card deck[52], uint8_t& next);

// ---------------------------------------------------------------------------
// Hand evaluation
// ---------------------------------------------------------------------------

enum class HandCategory : uint8_t {
  HighCard = 0,
  OnePair = 1,
  TwoPair = 2,
  ThreeOfKind = 3,
  Straight = 4,
  Flush = 5,
  FullHouse = 6,
  FourOfKind = 7,
  StraightFlush = 8,
  Count = 9,
};

struct HandScore {
  uint8_t category = 0;   // HandCategory
  uint8_t ranks[5] = {};  // tiebreak ranks, most significant first
};

int compareHandScore(const HandScore& a, const HandScore& b);
bool handScoreBetter(const HandScore& a, const HandScore& b);

struct HandValue {
  HandScore score{};
  Card cards[5]{};  // best five, ordered for display
  bool valid = false;
};

HandScore evaluateFive(const Card cards[5]);
HandValue evaluateBest(const Card* cards, int count);
bool handValueBetter(const HandValue& a, const HandValue& b);
const char* handCategoryName(HandCategory category);
void formatHandName(const HandValue& value, char* out, int cap);
bool cardInHandValue(const HandValue& value, Card card);

// ---------------------------------------------------------------------------
// Pots
// ---------------------------------------------------------------------------

struct SidePot {
  int amount = 0;
  uint8_t eligibleMask = 0;
  uint8_t contributorMask = 0;
};

struct PotResult {
  SidePot pots[kMaxPots]{};
  int count = 0;
  int uncalledSeat = -1;
  int uncalledAmount = 0;
  int totalPot = 0;
  int contributedTotal = 0;
};

// Builds contribution layers. A unique highest contributor's excess over the
// second-highest contribution is reported as uncalled and is not part of any
// pot. Folded players' chips stay in the pot but their seat is excluded from
// eligibleMask.
bool buildPots(const int contributions[kPlayers], uint8_t foldedMask, PotResult& out);

// ---------------------------------------------------------------------------
// Public state, actions and the hand state machine
// ---------------------------------------------------------------------------

enum class Street : uint8_t { Preflop = 0, Flop = 1, Turn = 2, River = 3, Complete = 4 };

// Everything a player (or AI) may see without reading anyone's private cards
// or the remaining deck.
struct PublicState {
  int stacks[kPlayers] = {};
  int bets[kPlayers] = {};
  int committed[kPlayers] = {};
  Card board[kBoardCards]{};
  uint8_t boardCount = 0;
  uint8_t dealtMask = 0;
  uint8_t foldedMask = 0;
  uint8_t allInMask = 0;
  uint8_t buttonSeat = 0;
  uint8_t smallBlindSeat = 0;
  uint8_t bigBlindSeat = 0;
  int smallBlind = 0;
  int bigBlind = 0;
  Street street = Street::Preflop;
  int currentBet = 0;
  int minRaiseIncrement = 0;
  uint8_t actingSeat = kNoSeat;
  uint8_t actedMask = 0;
  uint8_t raiseLockedMask = 0;
  bool fullBet = false;
  bool complete = false;
  bool showdown = false;
};

inline int totalPot(const PublicState& state) {
  int total = 0;
  for (int seat = 0; seat < kPlayers; ++seat) total += state.committed[seat];
  return total;
}

enum class ActionType : uint8_t { Fold, Check, Call, Bet, Raise, AllIn };

struct Action {
  ActionType type = ActionType::Fold;
  int amount = 0;  // total street bet ("raise to") for Bet/Raise
};

inline Action foldAction() { return Action{ActionType::Fold, 0}; }
inline Action checkAction() { return Action{ActionType::Check, 0}; }
inline Action callAction() { return Action{ActionType::Call, 0}; }
inline Action allInAction() { return Action{ActionType::AllIn, 0}; }
inline Action betAction(int raiseTo) { return Action{ActionType::Bet, raiseTo}; }
inline Action raiseAction(int raiseTo) { return Action{ActionType::Raise, raiseTo}; }
const char* actionTypeName(ActionType type);

struct LegalActions {
  bool canFold = false;
  bool canCheck = false;
  bool canCall = false;
  bool canBetOrRaise = false;
  bool canAllIn = false;
  int toCall = 0;
  int callAmount = 0;
  int minRaiseTo = 0;
  int maxRaiseTo = 0;
};

// Computes what `seat` may legally do in `state`. The same function drives the
// AI, the human controls and action validation so they cannot disagree.
LegalActions legalActions(const PublicState& state, int seat);
bool actionIsLegal(const PublicState& state, int seat, const Action& action, LegalActions* out = nullptr);

struct PotAward {
  int amount = 0;
  uint8_t eligibleMask = 0;
  uint8_t winnerMask = 0;
  int payout[kPlayers] = {};
};

struct HandResult {
  bool showdown = false;
  bool runout = false;
  int payouts[kPlayers] = {};
  int refunds[kPlayers] = {};
  PotAward pots[kMaxPots]{};
  int potCount = 0;
  uint8_t winnerMask = 0;
  uint8_t revealedMask = 0;
  HandValue best[kPlayers]{};
  bool bestValid[kPlayers] = {};
};

struct HandState {
  int stacks[kPlayers] = {};
  int bets[kPlayers] = {};
  int committed[kPlayers] = {};
  Card hole[kPlayers][kHoleCards]{};
  Card board[kBoardCards]{};
  Card burn[3]{};
  uint8_t burnCount = 0;
  uint8_t boardCount = 0;
  uint8_t dealtMask = 0;
  uint8_t foldedMask = 0;
  uint8_t allInMask = 0;
  uint8_t revealedMask = 0;
  uint8_t buttonSeat = 0;
  uint8_t smallBlindSeat = 0;
  uint8_t bigBlindSeat = 0;
  int smallBlind = 0;
  int bigBlind = 0;
  Street street = Street::Preflop;
  int currentBet = 0;
  int minRaiseIncrement = 0;
  uint8_t actingSeat = kNoSeat;
  uint8_t actedMask = 0;
  uint8_t raiseLockedMask = 0;
  bool fullBet = false;
  bool complete = false;
  bool showdown = false;
  bool wentRunout = false;
  Deck deck;
  HandResult result;

  // Starts a hand from the supplied (already shuffled) 52-card permutation and
  // blind schedule. Stacks may be zero for busted seats; those seats are skipped.
  // Returns false for fewer than two live seats, an invalid button, bad blinds,
  // or a deck that is not a permutation of all 52 cards.
  bool start(const int startStacks[kPlayers], int button, int sb, int bb, const Card deckOrder[52]);
  // Convenience for tests and standalone deals: shuffles the ordered deck with
  // `rng` and starts the hand.
  bool startWithRng(const int startStacks[kPlayers], int button, int sb, int bb, Rng& rng);

  PublicState publicState() const;
  LegalActions legalActionsFor(int seat) const { return legalActions(publicState(), seat); }
  int actor() const { return actingSeat == kNoSeat ? -1 : static_cast<int>(actingSeat); }
  bool applyAction(int seat, const Action& action);

 private:
  bool needsToAct(int seat) const;
  int findNeedsFromInclusive(int startSeat) const;
  int findNextNeedsAfter(int seat) const;
  int nonFoldedCount() const;
  int activeNonAllInCount() const;
  int onlyActiveNonAllIn() const;
  void postBlind(int seat, int amount);
  void setupPreflopAction();
  void settleAfterAction(int actorSeat);
  void advanceStreet();
  void runOutAndShowdown();
  void finishFoldWin();
  void finishShowdown();
};

int nextSeatWithMask(uint8_t mask, int from);
int nextLiveSeat(const int stacks[kPlayers], int from);

}  // namespace poker
