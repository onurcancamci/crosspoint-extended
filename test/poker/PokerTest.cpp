#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

#include "PokerTestSupport.h"
#include "PokerTournament.h"

using namespace poker;
using pokertest::card;

namespace {

HandValue bestOf(std::initializer_list<poker::Card> cards) {
  std::vector<poker::Card> list(cards);
  return evaluateBest(list.data(), static_cast<int>(list.size()));
}

HandValue best5(std::initializer_list<poker::Card> cards) {
  std::array<poker::Card, 5> list{};
  int i = 0;
  for (const auto c : cards) list[i++] = c;
  return evaluateBest(list.data(), 5);
}

}  // namespace

TEST(PokerCoreTest, EvaluatesAllNineCategoriesAndOrdersThem) {
  const HandValue high = best5({card("As"), card("Kd"), card("Qh"), card("Jc"), card("9s")});
  const HandValue pair = best5({card("As"), card("Ad"), card("Qh"), card("Jc"), card("9s")});
  const HandValue twoPair = best5({card("As"), card("Ad"), card("Qh"), card("Qc"), card("9s")});
  const HandValue trips = best5({card("As"), card("Ad"), card("Ah"), card("Jc"), card("9s")});
  const HandValue straight = best5({card("9s"), card("8d"), card("7h"), card("6c"), card("5s")});
  const HandValue flush = best5({card("Ah"), card("Kh"), card("Qh"), card("9h"), card("2h")});
  const HandValue fullHouse = best5({card("Ks"), card("Kd"), card("Kh"), card("Tc"), card("Ts")});
  const HandValue quads = best5({card("9s"), card("9d"), card("9h"), card("9c"), card("As")});
  const HandValue straightFlush = best5({card("9s"), card("8s"), card("7s"), card("6s"), card("5s")});

  EXPECT_EQ(static_cast<HandCategory>(high.score.category), HandCategory::HighCard);
  EXPECT_EQ(static_cast<HandCategory>(pair.score.category), HandCategory::OnePair);
  EXPECT_EQ(static_cast<HandCategory>(twoPair.score.category), HandCategory::TwoPair);
  EXPECT_EQ(static_cast<HandCategory>(trips.score.category), HandCategory::ThreeOfKind);
  EXPECT_EQ(static_cast<HandCategory>(straight.score.category), HandCategory::Straight);
  EXPECT_EQ(static_cast<HandCategory>(flush.score.category), HandCategory::Flush);
  EXPECT_EQ(static_cast<HandCategory>(fullHouse.score.category), HandCategory::FullHouse);
  EXPECT_EQ(static_cast<HandCategory>(quads.score.category), HandCategory::FourOfKind);
  EXPECT_EQ(static_cast<HandCategory>(straightFlush.score.category), HandCategory::StraightFlush);

  EXPECT_TRUE(handScoreBetter(pair.score, high.score));
  EXPECT_TRUE(handScoreBetter(twoPair.score, pair.score));
  EXPECT_TRUE(handScoreBetter(trips.score, twoPair.score));
  EXPECT_TRUE(handScoreBetter(straight.score, trips.score));
  EXPECT_TRUE(handScoreBetter(flush.score, straight.score));
  EXPECT_TRUE(handScoreBetter(fullHouse.score, flush.score));
  EXPECT_TRUE(handScoreBetter(quads.score, fullHouse.score));
  EXPECT_TRUE(handScoreBetter(straightFlush.score, quads.score));
}

TEST(PokerCoreTest, HandTiebreaksWheelAndSuitsNeverBreakTies) {
  // Ace-low wheel is a five-high straight.
  const HandValue wheel = best5({card("As"), card("2d"), card("3h"), card("4c"), card("5s")});
  ASSERT_EQ(static_cast<HandCategory>(wheel.score.category), HandCategory::Straight);
  EXPECT_EQ(wheel.score.ranks[0], 5);
  const HandValue sixHigh = best5({card("6s"), card("5d"), card("4h"), card("3c"), card("2s")});
  EXPECT_TRUE(handScoreBetter(sixHigh.score, wheel.score));
  const HandValue broadway = best5({card("Ts"), card("Jd"), card("Qh"), card("Kc"), card("As")});
  EXPECT_EQ(broadway.score.ranks[0], 14);

  // Kickers: pair of aces with K,Q,J beats pair of aces K,Q,T.
  const HandValue pairA = best5({card("As"), card("Ad"), card("Kh"), card("Qc"), card("Js")});
  const HandValue pairB = best5({card("Ah"), card("Ac"), card("Ks"), card("Qd"), card("Th")});
  EXPECT_TRUE(handScoreBetter(pairA.score, pairB.score));
  const HandValue pairSuit = best5({card("As"), card("Ad"), card("Kh"), card("Qc"), card("Js")});
  EXPECT_EQ(compareHandScore(pairA.score, pairSuit.score), 0);

  // Two-pair kicker and full-house pair tiebreak.
  const HandValue twoA = best5({card("As"), card("Ad"), card("Kh"), card("Kc"), card("Qs")});
  const HandValue twoB = best5({card("Ah"), card("Ac"), card("Ks"), card("Kd"), card("Qs")});
  EXPECT_EQ(compareHandScore(twoA.score, twoB.score), 0);
  const HandValue twoC = best5({card("As"), card("Ad"), card("Kh"), card("Kc"), card("Js")});
  EXPECT_TRUE(handScoreBetter(twoA.score, twoC.score));
  const HandValue boatA = best5({card("Ks"), card("Kd"), card("Kh"), card("Ts"), card("Td")});
  const HandValue boatB = best5({card("Ks"), card("Kd"), card("Kh"), card("9s"), card("9d")});
  EXPECT_TRUE(handScoreBetter(boatA.score, boatB.score));

  // Flush beats straight; equal flush ranks tie regardless of suits.
  const HandValue flush = best5({card("Ah"), card("Kh"), card("Qh"), card("Jh"), card("9h")});
  const HandValue straight = best5({card("As"), card("Kd"), card("Qh"), card("Jc"), card("Ts")});
  EXPECT_TRUE(handScoreBetter(flush.score, straight.score));
  const HandValue flush2 = best5({card("As"), card("Ks"), card("Qs"), card("Js"), card("9s")});
  EXPECT_EQ(compareHandScore(flush.score, flush2.score), 0);

  char name[64];
  formatHandName(best5({card("Ks"), card("Kd"), card("Kh"), card("Ts"), card("Td")}), name, sizeof(name));
  EXPECT_STREQ(name, "Full House, Kings over Tens");
}

TEST(PokerCoreTest, BestFiveSelectionPicksTheFiveUsedCards) {
  const HandValue value = bestOf({card("As"), card("Ks"), card("Qs"), card("Js"), card("Ts"), card("2d"), card("3c")});
  ASSERT_TRUE(value.valid);
  EXPECT_EQ(static_cast<HandCategory>(value.score.category), HandCategory::StraightFlush);
  EXPECT_EQ(value.score.ranks[0], 14);
  for (const char* text : {"As", "Ks", "Qs", "Js", "Ts"}) {
    EXPECT_TRUE(cardInHandValue(value, card(text))) << text;
  }
  EXPECT_FALSE(cardInHandValue(value, card("2d")));
  EXPECT_FALSE(cardInHandValue(value, card("3c")));
}

TEST(PokerCoreTest, DeckIsAlwaysAUniquePermutation) {
  poker::Card ordered[52];
  makeOrderedDeck(ordered);
  EXPECT_TRUE(isDeckPermutation(ordered));
  Rng rng = makeRng(1234567);
  for (int i = 0; i < 20; ++i) {
    shuffleDeck(ordered, rng);
    EXPECT_TRUE(isDeckPermutation(ordered));
  }
  poker::Card broken[52];
  makeOrderedDeck(broken);
  broken[10] = broken[9];
  EXPECT_FALSE(isDeckPermutation(broken));
}

TEST(PokerCoreTest, SidePotsHandleAllInsFoldedChipsAndUncalledBets) {
  poker::PotResult pots;
  int contrib[kPlayers] = {100, 50, 200, 200};
  ASSERT_TRUE(buildPots(contrib, 0, pots));
  EXPECT_EQ(pots.count, 3);
  EXPECT_EQ(pots.pots[0].amount, 200);
  EXPECT_EQ(pots.pots[1].amount, 150);
  EXPECT_EQ(pots.pots[2].amount, 200);
  EXPECT_EQ(pots.totalPot, 550);
  EXPECT_EQ(pots.uncalledAmount, 0);

  int foldedContrib[kPlayers] = {100, 100, 50, 0};
  ASSERT_TRUE(buildPots(foldedContrib, seatBit(0), pots));
  EXPECT_EQ(pots.count, 2);
  EXPECT_EQ(pots.pots[0].amount, 150);
  EXPECT_EQ(pots.pots[0].eligibleMask, static_cast<uint8_t>(seatBit(1) | seatBit(2)));
  EXPECT_EQ(pots.pots[1].amount, 100);
  EXPECT_EQ(pots.pots[1].eligibleMask, static_cast<uint8_t>(seatBit(1)));
  EXPECT_EQ(pots.totalPot, 250);

  int uncalled[kPlayers] = {200, 50, 50, 0};
  ASSERT_TRUE(buildPots(uncalled, 0, pots));
  EXPECT_EQ(pots.uncalledSeat, 0);
  EXPECT_EQ(pots.uncalledAmount, 150);
  EXPECT_EQ(pots.totalPot, 150);
  EXPECT_EQ(pots.contributedTotal, 300);
}

TEST(PokerCoreTest, ButtonBlindsAndHeadsUpOrder) {
  int stacks[kPlayers] = {1000, 1000, 1000, 1000};
  poker::Card deck[52];
  makeOrderedDeck(deck);
  HandState hand;
  ASSERT_TRUE(hand.start(stacks, 0, 10, 20, deck));
  EXPECT_EQ(hand.smallBlindSeat, 1);
  EXPECT_EQ(hand.bigBlindSeat, 2);
  EXPECT_EQ(hand.actor(), 3);
  EXPECT_EQ(hand.currentBet, 20);
  EXPECT_EQ(hand.stacks[1], 990);
  EXPECT_EQ(hand.stacks[2], 980);

  int headsupStacks[kPlayers] = {1000, 1000, 0, 0};
  HandState headsup;
  ASSERT_TRUE(headsup.start(headsupStacks, 0, 10, 20, deck));
  EXPECT_EQ(headsup.smallBlindSeat, 0);
  EXPECT_EQ(headsup.bigBlindSeat, 1);
  EXPECT_EQ(headsup.actor(), 0);
  ASSERT_TRUE(headsup.applyAction(0, callAction()));
  ASSERT_EQ(headsup.actor(), 1);
  ASSERT_TRUE(headsup.applyAction(1, checkAction()));
  EXPECT_EQ(headsup.street, Street::Flop);
  EXPECT_EQ(headsup.boardCount, 3);
  EXPECT_EQ(headsup.actor(), 1);
}

TEST(PokerCoreTest, MinRaiseAndShortAllInReopeningRules) {
  int stacks[kPlayers] = {1000, 80, 1000, 1000};
  const uint8_t live = 0x0F;
  poker::Card holes[4][2] = {
      {card("As"), card("Kd")}, {card("Qh"), card("Qc")}, {card("Jh"), card("Jc")}, {card("2s"), card("2d")}};
  const poker::Card board[5] = {card("3c"), card("4d"), card("8h"), card("9c"), card("Ts")};
  const auto deckArray = pokertest::makeDeck(live, 0, holes, board, 5);
  HandState hand;
  ASSERT_TRUE(hand.start(stacks, 0, 10, 20, deckArray.data()));
  ASSERT_EQ(hand.actor(), 3);
  const poker::PublicState start = hand.publicState();
  EXPECT_FALSE(actionIsLegal(start, 3, raiseAction(30)));
  EXPECT_TRUE(actionIsLegal(start, 3, raiseAction(40)));
  EXPECT_TRUE(actionIsLegal(start, 3, raiseAction(60)));
  ASSERT_TRUE(hand.applyAction(3, raiseAction(60)));
  ASSERT_EQ(hand.actor(), 0);
  ASSERT_TRUE(hand.applyAction(0, callAction()));
  ASSERT_EQ(hand.actor(), 1);
  // Seat 1 has only 80 total, so its raise is a short all-in (increase 20 < 40).
  ASSERT_TRUE(hand.applyAction(1, allInAction()));
  EXPECT_EQ(hand.currentBet, 80);
  ASSERT_EQ(hand.actor(), 2);
  const poker::PublicState afterShort = hand.publicState();
  const LegalActions seat2Legal = legalActions(afterShort, 2);
  EXPECT_TRUE(seat2Legal.canBetOrRaise);
  EXPECT_GE(seat2Legal.minRaiseTo, 120);
  ASSERT_TRUE(hand.applyAction(2, callAction()));
  ASSERT_EQ(hand.actor(), 3);
  const poker::PublicState seat3Facing = hand.publicState();
  const LegalActions seat3Legal = legalActions(seat3Facing, 3);
  EXPECT_TRUE(seat3Legal.canCall);
  EXPECT_FALSE(seat3Legal.canBetOrRaise) << "short all-in must not reopen action to a player who acted";
  EXPECT_FALSE(actionIsLegal(seat3Facing, 3, raiseAction(120)));
  ASSERT_TRUE(hand.applyAction(3, callAction()));
  ASSERT_EQ(hand.actor(), 0);
  const LegalActions seat0Legal = hand.legalActionsFor(0);
  EXPECT_FALSE(seat0Legal.canBetOrRaise);

  // A full raise reopens action.
  HandState reopened;
  ASSERT_TRUE(reopened.start(stacks, 0, 10, 20, deckArray.data()));
  ASSERT_TRUE(reopened.applyAction(3, raiseAction(60)));
  ASSERT_TRUE(reopened.applyAction(0, callAction()));
  ASSERT_TRUE(reopened.applyAction(1, allInAction()));
  ASSERT_TRUE(reopened.applyAction(2, raiseAction(160)));
  ASSERT_EQ(reopened.actor(), 3);
  const LegalActions reopenedLegal = reopened.legalActionsFor(3);
  EXPECT_TRUE(reopenedLegal.canBetOrRaise);
}

TEST(PokerCoreTest, FullStreetFlowFoldWinAndAllInRunout) {
  int stacks[kPlayers] = {1000, 1000, 1000, 1000};
  poker::Card deck[52];
  makeOrderedDeck(deck);
  Rng rng = makeRng(7);
  shuffleDeck(deck, rng);

  HandState hand;
  ASSERT_TRUE(hand.start(stacks, 0, 10, 20, deck));
  ASSERT_TRUE(hand.applyAction(3, callAction()));
  ASSERT_TRUE(hand.applyAction(0, callAction()));
  ASSERT_TRUE(hand.applyAction(1, callAction()));
  ASSERT_TRUE(hand.applyAction(2, checkAction()));
  ASSERT_EQ(hand.street, Street::Flop);
  ASSERT_EQ(hand.boardCount, 3);
  ASSERT_EQ(hand.actor(), 1);
  ASSERT_TRUE(hand.applyAction(1, checkAction()));
  ASSERT_TRUE(hand.applyAction(2, checkAction()));
  ASSERT_TRUE(hand.applyAction(3, checkAction()));
  ASSERT_TRUE(hand.applyAction(0, checkAction()));
  ASSERT_EQ(hand.street, Street::Turn);
  ASSERT_EQ(hand.boardCount, 4);
  ASSERT_TRUE(hand.applyAction(1, checkAction()));
  ASSERT_TRUE(hand.applyAction(2, checkAction()));
  ASSERT_TRUE(hand.applyAction(3, checkAction()));
  ASSERT_TRUE(hand.applyAction(0, checkAction()));
  ASSERT_EQ(hand.street, Street::River);
  ASSERT_EQ(hand.boardCount, 5);
  ASSERT_TRUE(hand.applyAction(1, checkAction()));
  ASSERT_TRUE(hand.applyAction(2, checkAction()));
  ASSERT_TRUE(hand.applyAction(3, checkAction()));
  ASSERT_TRUE(hand.applyAction(0, checkAction()));
  EXPECT_TRUE(hand.complete);
  EXPECT_TRUE(hand.showdown);
  EXPECT_EQ(hand.actor(), -1);
  EXPECT_EQ(hand.boardCount, 5);
  int total = 0;
  for (int s = 0; s < kPlayers; ++s) total += hand.stacks[s];
  EXPECT_EQ(total, 4000);

  // Everyone folds to the big blind: no showdown and no reveal.
  HandState folded;
  ASSERT_TRUE(folded.start(stacks, 0, 10, 20, deck));
  ASSERT_TRUE(folded.applyAction(3, foldAction()));
  ASSERT_TRUE(folded.applyAction(0, foldAction()));
  ASSERT_TRUE(folded.applyAction(1, foldAction()));
  EXPECT_TRUE(folded.complete);
  EXPECT_FALSE(folded.showdown);
  EXPECT_EQ(folded.result.revealedMask, 0);
  EXPECT_EQ(folded.result.winnerMask, static_cast<uint8_t>(seatBit(2)));
  EXPECT_EQ(folded.result.payouts[2], 20);
  EXPECT_EQ(folded.result.refunds[2], 10);
  EXPECT_EQ(folded.stacks[2], 1010);

  // Heads-up all-in preflop runs out the full board with no further input.
  int smallStacks[kPlayers] = {100, 100, 0, 0};
  HandState runout;
  ASSERT_TRUE(runout.start(smallStacks, 0, 10, 20, deck));
  ASSERT_TRUE(runout.applyAction(0, allInAction()));
  ASSERT_TRUE(runout.applyAction(1, callAction()));
  EXPECT_TRUE(runout.complete);
  EXPECT_TRUE(runout.showdown);
  EXPECT_TRUE(runout.result.runout);
  EXPECT_EQ(runout.boardCount, 5);
  int runoutTotal = 0;
  for (int s = 0; s < kPlayers; ++s) runoutTotal += runout.stacks[s];
  EXPECT_EQ(runoutTotal, 200);
}

TEST(PokerCoreTest, ShowdownSplitPotAndOddChipGoesLeftOfButton) {
  int stacks[kPlayers] = {11, 11, 11, 0};
  const uint8_t live = 0x07;
  poker::Card holes[4][2] = {
      {card("Ac"), card("Ad")}, {card("Ah"), card("As")}, {card("Qh"), card("3s")}, {card("5c"), card("6c")}};
  const poker::Card board[5] = {card("2c"), card("7d"), card("9h"), card("Js"), card("Kc")};
  const auto deckArray = pokertest::makeDeck(live, 0, holes, board, 5);
  HandState hand;
  ASSERT_TRUE(hand.start(stacks, 0, 1, 2, deckArray.data()));
  ASSERT_EQ(hand.actor(), 0);
  ASSERT_TRUE(hand.applyAction(0, allInAction()));
  ASSERT_TRUE(hand.applyAction(1, allInAction()));
  ASSERT_TRUE(hand.applyAction(2, allInAction()));
  EXPECT_TRUE(hand.complete);
  EXPECT_TRUE(hand.showdown);
  EXPECT_EQ(hand.result.potCount, 1);
  EXPECT_EQ(hand.result.pots[0].amount, 33);
  EXPECT_EQ(hand.result.pots[0].winnerMask, static_cast<uint8_t>(seatBit(0) | seatBit(1)));
  // Button is seat 0; the first eligible winner left of the button is seat 1.
  EXPECT_EQ(hand.result.payouts[0], 16);
  EXPECT_EQ(hand.result.payouts[1], 17);
  EXPECT_EQ(hand.stacks[0], 16);
  EXPECT_EQ(hand.stacks[1], 17);
  EXPECT_EQ(hand.stacks[2], 0);
  int total = 0;
  for (int s = 0; s < kPlayers; ++s) total += hand.stacks[s];
  EXPECT_EQ(total, 33);
}

TEST(PokerCoreTest, MultiwayAllInSettlesMainAndSidePotsSeparately) {
  int stacks[kPlayers] = {100, 50, 200, 0};
  const uint8_t live = 0x07;
  poker::Card holes[4][2] = {
      {card("Qh"), card("3s")}, {card("Ac"), card("Ad")}, {card("Kh"), card("Kc")}, {card("5c"), card("6c")}};
  const poker::Card board[5] = {card("2c"), card("7d"), card("9h"), card("Js"), card("4c")};
  const auto deckArray = pokertest::makeDeck(live, 0, holes, board, 5);
  HandState hand;
  ASSERT_TRUE(hand.start(stacks, 0, 10, 20, deckArray.data()));
  ASSERT_EQ(hand.actor(), 0);
  ASSERT_TRUE(hand.applyAction(0, allInAction()));
  ASSERT_EQ(hand.actor(), 1);
  ASSERT_TRUE(hand.applyAction(1, allInAction()));
  ASSERT_EQ(hand.actor(), 2);
  ASSERT_TRUE(hand.applyAction(2, allInAction()));
  ASSERT_TRUE(hand.complete);
  ASSERT_TRUE(hand.showdown);
  EXPECT_EQ(hand.result.potCount, 2);
  EXPECT_EQ(hand.result.pots[0].amount, 150);
  EXPECT_EQ(hand.result.pots[0].winnerMask, static_cast<uint8_t>(seatBit(1)));
  EXPECT_EQ(hand.result.pots[1].amount, 100);
  EXPECT_EQ(hand.result.pots[1].winnerMask, static_cast<uint8_t>(seatBit(2)));
  EXPECT_EQ(hand.result.refunds[2], 100);
  EXPECT_EQ(hand.stacks[0], 0);
  EXPECT_EQ(hand.stacks[1], 150);
  EXPECT_EQ(hand.stacks[2], 200);
  int total = 0;
  for (int s = 0; s < kPlayers; ++s) total += hand.stacks[s];
  EXPECT_EQ(total, 350);
}

TEST(PokerCoreTest, ShortBlindAllInAndUncalledBetReturn) {
  int stacks[kPlayers] = {5, 100, 0, 0};
  poker::Card deck[52];
  makeOrderedDeck(deck);
  HandState hand;
  ASSERT_TRUE(hand.start(stacks, 0, 10, 20, deck));
  EXPECT_TRUE(hand.complete);
  EXPECT_TRUE(hand.showdown);
  EXPECT_TRUE((hand.allInMask & seatBit(0)) != 0);
  EXPECT_EQ(hand.result.refunds[1], 15);
  EXPECT_EQ(hand.result.pots[0].amount, 10);
  int total = 0;
  for (int s = 0; s < kPlayers; ++s) total += hand.stacks[s];
  EXPECT_EQ(total, 105);
}

TEST(PokerCoreTest, BlindScheduleEliminationAndTournamentWin) {
  EXPECT_EQ(blindLevelForHands(0), 0);
  EXPECT_EQ(smallBlindForHands(0), 10);
  EXPECT_EQ(bigBlindForHands(0), 20);
  EXPECT_EQ(blindLevelForHands(7), 0);
  EXPECT_EQ(blindLevelForHands(8), 1);
  EXPECT_EQ(smallBlindForHands(8), 20);
  EXPECT_EQ(bigBlindForHands(8), 40);
  EXPECT_EQ(blindLevelForHands(16), 2);
  EXPECT_EQ(bigBlindForHands(24), 160);

  Tournament tournament;
  startNewTournament(tournament, 42);
  EXPECT_EQ(activeCount(tournament), 4);
  EXPECT_FALSE(isTournamentOver(tournament));
  EXPECT_EQ(tournament.buttonSeat, 0);
  EXPECT_TRUE(isDeckPermutation(tournament.deck));

  // Simulate eight completed hands where seat 3 folds every time? Instead
  // drive a real hand and apply its result, checking elimination and button
  // skip logic directly.
  tournament.stacks[0] += tournament.stacks[3];
  tournament.stacks[3] = 0;
  tournament.status[3] = 0;
  tournament.buttonSeat = 2;
  tournament.handsCompleted = 7;
  prepareNextDeck(tournament);
  HandState hand;
  ASSERT_TRUE(hand.start(tournament.stacks, tournament.buttonSeat, 10, 20, tournament.deck));
  // Fold everyone else to the big blind/button? Just force a complete result
  // through legal folds to give a valid settlement.
  int guard = 0;
  while (!hand.complete && guard++ < 40) {
    const int actor = hand.actor();
    const LegalActions legal = hand.legalActionsFor(actor);
    if (legal.canCheck)
      ASSERT_TRUE(hand.applyAction(actor, checkAction()));
    else
      ASSERT_TRUE(hand.applyAction(actor, foldAction()));
  }
  ASSERT_TRUE(hand.complete);
  ASSERT_TRUE(applyHandResult(tournament, hand));
  EXPECT_EQ(tournament.handsCompleted, 8);
  EXPECT_EQ(tournament.blindLevel, 1);
  EXPECT_EQ(tournament.status[3], 0);
  EXPECT_NE(tournament.buttonSeat, 3);
  int total = 0;
  for (int s = 0; s < kPlayers; ++s) total += tournament.stacks[s];
  EXPECT_EQ(total, kTotalChips);

  // Tournament win when one seat holds all chips.
  Tournament over;
  startNewTournament(over, 7);
  over.stacks[0] = kTotalChips;
  over.stacks[1] = over.stacks[2] = over.stacks[3] = 0;
  over.status[0] = 1;
  over.status[1] = over.status[2] = over.status[3] = 0;
  EXPECT_TRUE(isTournamentOver(over));
  EXPECT_EQ(activeCount(over), 1);
}

TEST(PokerCoreTest, SeededRandomLegalPlayConservesChipsAndTerminates) {
  for (uint64_t seed = 1; seed <= 24; ++seed) {
    Tournament tournament;
    startNewTournament(tournament, seed * 7919 + 13);
    Rng rng = makeRng(seed * 104729 + 7);
    int handsPlayed = 0;
    while (!isTournamentOver(tournament) && handsPlayed < 300) {
      const int sb = smallBlindForLevel(tournament.blindLevel);
      const int bb = bigBlindForLevel(tournament.blindLevel);
      HandState hand;
      ASSERT_TRUE(hand.start(tournament.stacks, tournament.buttonSeat, sb, bb, tournament.deck))
          << "seed " << seed << " hand " << handsPlayed;
      bool seen[52] = {};
      for (int s = 0; s < kPlayers; ++s) {
        if ((hand.dealtMask & seatBit(s)) == 0) continue;
        for (int i = 0; i < 2; ++i) {
          ASSERT_TRUE(cardValid(hand.hole[s][i]));
          EXPECT_FALSE(seen[hand.hole[s][i].id]);
          seen[hand.hole[s][i].id] = true;
        }
      }
      int guard = 0;
      while (!hand.complete && guard++ < 200) {
        const int actor = hand.actor();
        ASSERT_GE(actor, 0);
        const PublicState state = hand.publicState();
        const LegalActions legal = legalActions(state, actor);
        std::vector<Action> actions;
        if (legal.canFold) actions.push_back(foldAction());
        if (legal.canCheck) actions.push_back(checkAction());
        if (legal.canCall) actions.push_back(callAction());
        if (legal.canBetOrRaise) {
          const int minR = legal.minRaiseTo;
          const int maxR = legal.maxRaiseTo;
          const int target =
              minR == maxR ? minR : minR + static_cast<int>(rng.below(static_cast<uint32_t>(maxR - minR + 1)));
          actions.push_back(state.currentBet == 0 ? betAction(target) : raiseAction(target));
        }
        if (legal.canAllIn) actions.push_back(allInAction());
        ASSERT_FALSE(actions.empty());
        const Action chosen = actions[rng.below(static_cast<uint32_t>(actions.size()))];
        ASSERT_TRUE(actionIsLegal(state, actor, chosen));
        ASSERT_TRUE(hand.applyAction(actor, chosen));
      }
      ASSERT_TRUE(hand.complete) << "seed " << seed << " hand " << handsPlayed;
      int total = 0;
      for (int s = 0; s < kPlayers; ++s) total += hand.stacks[s];
      EXPECT_EQ(total, kTotalChips) << "seed " << seed << " hand " << handsPlayed;
      for (int i = 0; i < hand.boardCount; ++i) {
        ASSERT_TRUE(cardValid(hand.board[i]));
        EXPECT_FALSE(seen[hand.board[i].id]) << "duplicate board card";
        seen[hand.board[i].id] = true;
      }
      ASSERT_TRUE(applyHandResult(tournament, hand));
      ++handsPlayed;
    }
    EXPECT_TRUE(isTournamentOver(tournament)) << "seed " << seed << " played " << handsPlayed;
  }
}
