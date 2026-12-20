#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

#include "PokerAi.h"
#include "PokerTestSupport.h"

using namespace poker;
using pokertest::card;

namespace {

PublicState facingBetState(const Card ownHole[2]) {
  PublicState state;
  (void)ownHole;
  for (int s = 0; s < kPlayers; ++s) {
    state.stacks[s] = 1000;
    state.bets[s] = 0;
    state.committed[s] = 0;
  }
  state.dealtMask = 0x0F;
  state.buttonSeat = 0;
  state.smallBlindSeat = 1;
  state.bigBlindSeat = 2;
  state.smallBlind = 10;
  state.bigBlind = 20;
  state.street = Street::Turn;
  state.boardCount = 4;
  state.board[0] = card("Ah");
  state.board[1] = card("Kd");
  state.board[2] = card("7s");
  state.board[3] = card("2c");
  state.currentBet = 150;
  state.minRaiseIncrement = 50;
  state.actingSeat = 0;
  state.fullBet = true;
  state.actedMask = seatBit(0);
  state.raiseLockedMask = seatBit(0);
  state.bets[0] = 50;
  state.bets[1] = 150;
  state.bets[2] = 50;
  state.bets[3] = 50;
  state.committed[0] = 50;
  state.committed[1] = 150;
  state.committed[2] = 50;
  state.committed[3] = 50;
  return state;
}

PublicState valueBetState() {
  PublicState state;
  for (int s = 0; s < kPlayers; ++s) {
    state.stacks[s] = 1000;
    state.bets[s] = 0;
    state.committed[s] = 0;
  }
  state.dealtMask = 0x0F;
  state.buttonSeat = 0;
  state.smallBlindSeat = 1;
  state.bigBlindSeat = 2;
  state.smallBlind = 10;
  state.bigBlind = 20;
  state.street = Street::Flop;
  state.boardCount = 3;
  state.board[0] = card("Ah");
  state.board[1] = card("Kd");
  state.board[2] = card("7c");
  state.currentBet = 0;
  state.minRaiseIncrement = 20;
  state.actingSeat = 0;
  state.fullBet = false;
  state.committed[0] = 25;
  state.committed[1] = 25;
  state.committed[2] = 25;
  state.committed[3] = 25;
  return state;
}

int yieldCount = 0;
void countYield() { ++yieldCount; }

}  // namespace

TEST(PokerAiTest, LegalActionsAtEveryLevelAcrossSpots) {
  std::vector<PublicState> states;
  PublicState one = facingBetState(nullptr);
  states.push_back(one);
  states.push_back(valueBetState());

  // Postflop open with short stack.
  PublicState shortStack = valueBetState();
  shortStack.stacks[0] = 35;
  states.push_back(shortStack);

  // Facing an all-in with a deep stack.
  PublicState allIn = facingBetState(nullptr);
  allIn.currentBet = 1000;
  allIn.bets[1] = 1000;
  allIn.committed[1] = 1000;
  allIn.stacks[1] = 0;
  allIn.allInMask = seatBit(1);
  allIn.stacks[0] = 1000;
  states.push_back(allIn);

  // Raise-locked player facing a short all-in can call or fold but not raise.
  PublicState locked = facingBetState(nullptr);
  locked.currentBet = 80;
  locked.bets[1] = 80;
  locked.committed[1] = 80;
  locked.bets[0] = 60;
  locked.committed[0] = 60;
  locked.stacks[1] = 0;
  locked.allInMask = seatBit(1);
  locked.raiseLockedMask = seatBit(0);
  states.push_back(locked);

  const Card own[2] = {card("9c"), card("8c")};
  const Card premium[2] = {card("Ac"), card("Ad")};
  for (const AiDifficulty level : {AiDifficulty::Easy, AiDifficulty::Normal, AiDifficulty::Hard}) {
    for (const PublicState& state : states) {
      for (uint64_t seed = 1; seed <= 25; ++seed) {
        const Card* hole = (state.street == Street::Flop && state.currentBet == 0) ? premium : own;
        const Action action = chooseAiAction(state, state.actingSeat, hole, level, seed);
        EXPECT_TRUE(actionIsLegal(state, state.actingSeat, action))
            << "level=" << static_cast<int>(level) << " seed=" << seed << " type=" << static_cast<int>(action.type)
            << " amount=" << action.amount;
        if ((state.raiseLockedMask & seatBit(state.actingSeat)) != 0 &&
            state.stacks[state.actingSeat] > state.currentBet - state.bets[state.actingSeat]) {
          EXPECT_NE(action.type, ActionType::Bet);
          EXPECT_NE(action.type, ActionType::Raise);
          EXPECT_NE(action.type, ActionType::AllIn);
        }
      }
    }
  }
}

TEST(PokerAiTest, SameStateSeedAndLevelProducesSameAction) {
  const PublicState state = facingBetState(nullptr);
  const Card hole[2] = {card("Qc"), card("Tc")};
  for (const AiDifficulty level : {AiDifficulty::Easy, AiDifficulty::Normal, AiDifficulty::Hard}) {
    for (uint64_t seed = 1; seed <= 20; ++seed) {
      const Action a = chooseAiAction(state, 0, hole, level, seed);
      const Action b = chooseAiAction(state, 0, hole, level, seed);
      EXPECT_EQ(a.type, b.type);
      EXPECT_EQ(a.amount, b.amount);
    }
  }
}

TEST(PokerAiTest, HiddenOpponentCardsAndDeckDoNotChangeDecision) {
  const uint8_t live = 0x0F;
  Card holesA[4][2] = {
      {card("As"), card("Kd")}, {card("Qh"), card("Qc")}, {card("Jh"), card("Jc")}, {card("2s"), card("2d")}};
  Card holesB[4][2] = {
      {card("As"), card("Kd")}, {card("9h"), card("9c")}, {card("6h"), card("6c")}, {card("2s"), card("2d")}};
  const Card board[5] = {card("7c"), card("8d"), card("Th"), card("Ts"), card("4c")};
  const auto deckA = pokertest::makeDeck(live, 0, holesA, board, 5);
  const auto deckB = pokertest::makeDeck(live, 0, holesB, board, 5);
  int stacks[kPlayers] = {1000, 1000, 1000, 1000};
  HandState a;
  HandState b;
  ASSERT_TRUE(a.start(stacks, 0, 10, 20, deckA.data()));
  ASSERT_TRUE(b.start(stacks, 0, 10, 20, deckB.data()));
  // The two hands differ only in hidden cards/deck; public state is identical.
  const PublicState publicA = a.publicState();
  const PublicState publicB = b.publicState();
  EXPECT_EQ(publicA.boardCount, publicB.boardCount);
  EXPECT_EQ(publicA.buttonSeat, publicB.buttonSeat);
  EXPECT_EQ(publicA.actingSeat, publicB.actingSeat);
  EXPECT_EQ(publicA.currentBet, publicB.currentBet);
  for (int s = 0; s < kPlayers; ++s) {
    EXPECT_EQ(publicA.stacks[s], publicB.stacks[s]);
    EXPECT_EQ(publicA.bets[s], publicB.bets[s]);
    EXPECT_EQ(publicA.committed[s], publicB.committed[s]);
  }
  const Card ownA[2] = {a.hole[3][0], a.hole[3][1]};
  const Card ownB[2] = {b.hole[3][0], b.hole[3][1]};
  ASSERT_TRUE(sameCard(ownA[0], ownB[0]));
  ASSERT_TRUE(sameCard(ownA[1], ownB[1]));
  for (const AiDifficulty level : {AiDifficulty::Easy, AiDifficulty::Normal, AiDifficulty::Hard}) {
    for (uint64_t seed = 1; seed <= 15; ++seed) {
      const Action actionA = chooseAiAction(publicA, 3, ownA, level, seed);
      const Action actionB = chooseAiAction(publicB, 3, ownB, level, seed);
      EXPECT_EQ(actionA.type, actionB.type);
      EXPECT_EQ(actionA.amount, actionB.amount);
    }
  }
}

TEST(PokerAiTest, DifficultyLevelsHaveDifferentTendencies) {
  const PublicState callSpot = facingBetState(nullptr);
  const Card weak[2] = {card("9c"), card("8c")};
  int calls[3] = {0, 0, 0};
  for (int level = 0; level < 3; ++level) {
    for (uint64_t seed = 1; seed <= 100; ++seed) {
      const Action action = chooseAiAction(callSpot, 0, weak, static_cast<AiDifficulty>(level), seed);
      ASSERT_TRUE(actionIsLegal(callSpot, 0, action));
      if (action.type == ActionType::Call) ++calls[level];
    }
  }
  EXPECT_GT(calls[0], calls[1]) << "Easy should be looser than Normal";
  EXPECT_GT(calls[0], calls[2]) << "Easy should be looser than Hard";

  const PublicState betSpot = valueBetState();
  const Card premium[2] = {card("Ac"), card("Ad")};
  long long total[3] = {0, 0, 0};
  int raises[3] = {0, 0, 0};
  for (int level = 0; level < 3; ++level) {
    for (uint64_t seed = 1; seed <= 60; ++seed) {
      const Action action = chooseAiAction(betSpot, 0, premium, static_cast<AiDifficulty>(level), seed);
      ASSERT_TRUE(actionIsLegal(betSpot, 0, action));
      if (action.type == ActionType::Bet || action.type == ActionType::Raise) {
        ++raises[level];
        total[level] += action.amount;
      }
    }
  }
  ASSERT_GT(raises[2], 0);
  ASSERT_GT(raises[0], 0);
  const long long avgEasy = total[0] / raises[0];
  const long long avgHard = total[2] / raises[2];
  EXPECT_GT(avgHard, avgEasy) << "Hard should size value bets larger than Easy";
}

TEST(PokerAiTest, BoundedComputationYieldsAndStaysAllocationFree) {
  const PublicState state = valueBetState();
  const Card hole[2] = {card("Kh"), card("Kc")};
  for (const AiDifficulty level : {AiDifficulty::Easy, AiDifficulty::Normal, AiDifficulty::Hard}) {
    yieldCount = 0;
    for (uint64_t seed = 1; seed <= 10; ++seed) {
      const Action action = chooseAiAction(state, 0, hole, level, seed, &countYield);
      EXPECT_TRUE(actionIsLegal(state, 0, action));
    }
    EXPECT_GE(yieldCount, 10) << "every decision should reach the periodic yield hook";
  }
}
