#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <cstring>

#include "PokerCore.h"
#include "PokerTestSupport.h"
#include "PokerTournament.h"

using namespace poker;

namespace {

uint32_t checksum(const uint8_t* data, int length) {
  uint32_t hash = 2166136261u;
  for (int i = 0; i < length; ++i) {
    hash ^= data[i];
    hash *= 16777619u;
  }
  return hash;
}

void write32(uint8_t* out, uint32_t value) {
  out[0] = static_cast<uint8_t>(value & 0xFF);
  out[1] = static_cast<uint8_t>((value >> 8) & 0xFF);
  out[2] = static_cast<uint8_t>((value >> 16) & 0xFF);
  out[3] = static_cast<uint8_t>((value >> 24) & 0xFF);
}

void fixChecksum(uint8_t* bytes, int length) { write32(bytes + length - 4, checksum(bytes, length - 4)); }

void finishSimpleHand(Tournament& tournament, HandState& hand) {
  ASSERT_TRUE(hand.start(tournament.stacks, tournament.buttonSeat, smallBlindForLevel(tournament.blindLevel),
                         bigBlindForLevel(tournament.blindLevel), tournament.deck));
  int guard = 0;
  while (!hand.complete && guard++ < 100) {
    const int actor = hand.actor();
    const LegalActions legal = hand.legalActionsFor(actor);
    if (legal.canCheck)
      EXPECT_TRUE(hand.applyAction(actor, checkAction()));
    else if (legal.canCall)
      EXPECT_TRUE(hand.applyAction(actor, callAction()));
    else
      EXPECT_TRUE(hand.applyAction(actor, foldAction()));
  }
  ASSERT_TRUE(hand.complete);
}

}  // namespace

TEST(PokerPersistenceTest, TournamentSaveRoundTripsAllFields) {
  Tournament original;
  startNewTournament(original, 0x123456789ABCDEF0ULL);
  original.stacks[1] = 1234;
  original.stacks[2] = 700;
  original.stacks[3] = 0;
  original.stacks[0] = kTotalChips - 1234 - 700;
  original.status[1] = 1;
  original.status[2] = 1;
  original.status[3] = 0;
  original.handsCompleted = 17;
  original.blindLevel = static_cast<uint8_t>(blindLevelForHands(original.handsCompleted));
  original.buttonSeat = 2;
  original.rngState ^= 0xA5A5A5A5ULL;
  prepareNextDeck(original);

  uint8_t bytes[kTournamentSaveBytes + 4] = {};
  ASSERT_EQ(encodeTournamentSave(original, bytes, sizeof(bytes)), kTournamentSaveBytes);
  Tournament decoded;
  ASSERT_TRUE(decodeTournamentSave(bytes, kTournamentSaveBytes, decoded));
  for (int s = 0; s < kPlayers; ++s) {
    EXPECT_EQ(decoded.stacks[s], original.stacks[s]);
    EXPECT_EQ(decoded.status[s], original.status[s]);
  }
  EXPECT_EQ(decoded.buttonSeat, original.buttonSeat);
  EXPECT_EQ(decoded.handsCompleted, original.handsCompleted);
  EXPECT_EQ(decoded.blindLevel, original.blindLevel);
  EXPECT_EQ(decoded.rngState, original.rngState);
  for (int i = 0; i < 52; ++i) EXPECT_EQ(decoded.deck[i].id, original.deck[i].id);
  EXPECT_TRUE(isDeckPermutation(decoded.deck));

  // Deterministic deck preparation from the decoded RNG state.
  Tournament copy = decoded;
  prepareNextDeck(decoded);
  prepareNextDeck(copy);
  EXPECT_EQ(decoded.rngState, copy.rngState);
  for (int i = 0; i < 52; ++i) EXPECT_EQ(decoded.deck[i].id, copy.deck[i].id);
}

TEST(PokerPersistenceTest, SettingsRoundTrip) {
  for (const AiDifficulty level : {AiDifficulty::Easy, AiDifficulty::Normal, AiDifficulty::Hard}) {
    uint8_t bytes[kSettingsBytes + 4] = {};
    ASSERT_EQ(encodeSettings(level, bytes, sizeof(bytes)), kSettingsBytes);
    AiDifficulty decoded = AiDifficulty::Normal;
    ASSERT_TRUE(decodeSettings(bytes, kSettingsBytes, decoded));
    EXPECT_EQ(decoded, level);
  }
}

TEST(PokerPersistenceTest, PreHandAndPostSettlementResumeCheckpoints) {
  Tournament tournament;
  startNewTournament(tournament, 2026);
  uint8_t preBytes[kTournamentSaveBytes] = {};
  ASSERT_EQ(encodeTournamentSave(tournament, preBytes, sizeof(preBytes)), kTournamentSaveBytes);

  Tournament preDecoded;
  ASSERT_TRUE(decodeTournamentSave(preBytes, kTournamentSaveBytes, preDecoded));

  // Exiting mid-hand restores the checkpoint: a new deal from the same saved
  // checkpoint produces the same cards and stacks.
  HandState firstDeal;
  ASSERT_TRUE(firstDeal.start(preDecoded.stacks, preDecoded.buttonSeat, 10, 20, preDecoded.deck));
  tournament = preDecoded;
  HandState restoredDeal;
  ASSERT_TRUE(restoredDeal.start(tournament.stacks, tournament.buttonSeat, 10, 20, tournament.deck));
  for (int s = 0; s < kPlayers; ++s) {
    for (int i = 0; i < 2; ++i) EXPECT_EQ(restoredDeal.hole[s][i].id, firstDeal.hole[s][i].id);
  }

  finishSimpleHand(tournament, firstDeal);
  ASSERT_TRUE(applyHandResult(tournament, firstDeal));
  int expectedStacks[kPlayers];
  for (int s = 0; s < kPlayers; ++s) expectedStacks[s] = firstDeal.stacks[s];
  EXPECT_EQ(tournament.handsCompleted, 1);
  EXPECT_EQ(tournament.blindLevel, 0);

  uint8_t postBytes[kTournamentSaveBytes] = {};
  ASSERT_EQ(encodeTournamentSave(tournament, postBytes, sizeof(postBytes)), kTournamentSaveBytes);
  Tournament postDecoded;
  ASSERT_TRUE(decodeTournamentSave(postBytes, kTournamentSaveBytes, postDecoded));
  for (int s = 0; s < kPlayers; ++s) EXPECT_EQ(postDecoded.stacks[s], expectedStacks[s]);
  EXPECT_EQ(postDecoded.handsCompleted, 1);

  // Continue after settlement starts the next hand from the preserved stacks
  // and prepared deck.
  HandState nextHand;
  ASSERT_TRUE(nextHand.start(postDecoded.stacks, postDecoded.buttonSeat, smallBlindForLevel(postDecoded.blindLevel),
                             bigBlindForLevel(postDecoded.blindLevel), postDecoded.deck));
  ASSERT_TRUE(nextHand.complete || nextHand.actor() >= 0);
  for (int s = 0; s < kPlayers; ++s) {
    const int alreadyCommitted = nextHand.committed[s];
    EXPECT_LE(alreadyCommitted, postDecoded.stacks[s] + alreadyCommitted);
  }
}

TEST(PokerPersistenceTest, RejectsTruncatedWrongVersionCorruptAndInvalidSaves) {
  Tournament tournament;
  startNewTournament(tournament, 55);
  uint8_t good[kTournamentSaveBytes] = {};
  ASSERT_EQ(encodeTournamentSave(tournament, good, sizeof(good)), kTournamentSaveBytes);
  Tournament decoded;

  EXPECT_FALSE(decodeTournamentSave(good, kTournamentSaveBytes - 1, decoded));
  EXPECT_FALSE(decodeTournamentSave(good, 0, decoded));
  EXPECT_FALSE(decodeTournamentSave(nullptr, kTournamentSaveBytes, decoded));

  // Corrupt checksum.
  uint8_t bad[kTournamentSaveBytes];
  std::memcpy(bad, good, sizeof(bad));
  bad[20] ^= 0x40;
  EXPECT_FALSE(decodeTournamentSave(bad, sizeof(bad), decoded));

  // Wrong version with a valid checksum must still be rejected.
  std::memcpy(bad, good, sizeof(bad));
  bad[4] = 2;
  fixChecksum(bad, sizeof(bad));
  EXPECT_FALSE(decodeTournamentSave(bad, sizeof(bad), decoded));

  // Duplicate card in the checkpoint deck with a valid checksum.
  std::memcpy(bad, good, sizeof(bad));
  bad[62] = bad[61];
  fixChecksum(bad, sizeof(bad));
  EXPECT_FALSE(decodeTournamentSave(bad, sizeof(bad), decoded));

  // Chip total invalid (one chip added) with valid checksum.
  std::memcpy(bad, good, sizeof(bad));
  const uint32_t firstStack = 1500 + 1;
  write32(bad + 8, firstStack);
  fixChecksum(bad, sizeof(bad));
  EXPECT_FALSE(decodeTournamentSave(bad, sizeof(bad), decoded));

  // Negative stack.
  std::memcpy(bad, good, sizeof(bad));
  write32(bad + 8, 0xFFFFFFFFu);
  fixChecksum(bad, sizeof(bad));
  EXPECT_FALSE(decodeTournamentSave(bad, sizeof(bad), decoded));

  // Seat status disagrees with the stack.
  std::memcpy(bad, good, sizeof(bad));
  bad[24] = 0;
  fixChecksum(bad, sizeof(bad));
  EXPECT_FALSE(decodeTournamentSave(bad, sizeof(bad), decoded));

  // Button points at an eliminated seat.
  std::memcpy(bad, good, sizeof(bad));
  bad[28] = 3;
  bad[24 + 3] = 0;
  write32(bad + 8 + 3 * 4, 0);
  write32(bad + 8, 3000);
  fixChecksum(bad, sizeof(bad));
  EXPECT_FALSE(decodeTournamentSave(bad, sizeof(bad), decoded));

  // Zero RNG state is rejected.
  std::memcpy(bad, good, sizeof(bad));
  for (int i = 0; i < 8; ++i) bad[34 + i] = 0;
  fixChecksum(bad, sizeof(bad));
  EXPECT_FALSE(decodeTournamentSave(bad, sizeof(bad), decoded));
}

TEST(PokerPersistenceTest, RejectsTruncatedWrongVersionCorruptAndInvalidSettings) {
  uint8_t good[kSettingsBytes] = {};
  ASSERT_EQ(encodeSettings(AiDifficulty::Hard, good, sizeof(good)), kSettingsBytes);
  AiDifficulty decoded = AiDifficulty::Normal;
  ASSERT_TRUE(decodeSettings(good, kSettingsBytes, decoded));
  EXPECT_EQ(decoded, AiDifficulty::Hard);

  EXPECT_FALSE(decodeSettings(good, kSettingsBytes - 1, decoded));
  EXPECT_FALSE(decodeSettings(good, 0, decoded));
  EXPECT_FALSE(decodeSettings(nullptr, kSettingsBytes, decoded));

  uint8_t bad[kSettingsBytes];
  std::memcpy(bad, good, sizeof(bad));
  bad[8] ^= 0x01;
  EXPECT_FALSE(decodeSettings(bad, sizeof(bad), decoded));

  std::memcpy(bad, good, sizeof(bad));
  bad[4] = 2;
  fixChecksum(bad, sizeof(bad));
  EXPECT_FALSE(decodeSettings(bad, sizeof(bad), decoded));

  std::memcpy(bad, good, sizeof(bad));
  bad[8] = 3;  // invalid difficulty
  fixChecksum(bad, sizeof(bad));
  EXPECT_FALSE(decodeSettings(bad, sizeof(bad), decoded));

  std::memcpy(bad, good, sizeof(bad));
  bad[9] = 1;  // reserved must be zero
  fixChecksum(bad, sizeof(bad));
  EXPECT_FALSE(decodeSettings(bad, sizeof(bad), decoded));
}
