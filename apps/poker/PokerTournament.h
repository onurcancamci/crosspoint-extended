#pragma once

// Tournament state, blind schedule, button/elimination handling and the
// versioned save/settings formats. Freestanding and host-testable.

#include "PokerCore.h"

namespace poker {

enum class AiDifficulty : uint8_t { Easy = 0, Normal = 1, Hard = 2 };

constexpr uint32_t kHandsPerBlindLevel = 8;
constexpr uint32_t kMaxBlindLevel = 16;
constexpr int kTournamentSaveVersion = 1;
constexpr int kSettingsVersion = 1;
constexpr int kTournamentSaveBytes = 98;
constexpr int kSettingsBytes = 14;

struct Tournament {
  int stacks[kPlayers] = {};
  uint8_t status[kPlayers] = {};  // 1 active, 0 eliminated
  uint8_t buttonSeat = 0;
  uint32_t handsCompleted = 0;
  uint8_t blindLevel = 0;
  uint64_t rngState = 0;
  Card deck[52]{};  // shuffled checkpoint deck for the next hand
};

uint32_t blindLevelForHands(uint32_t handsCompleted);
int smallBlindForLevel(uint8_t level);
int bigBlindForLevel(uint8_t level);
int smallBlindForHands(uint32_t handsCompleted);
int bigBlindForHands(uint32_t handsCompleted);

uint8_t activeMask(const Tournament& tournament);
int activeCount(const Tournament& tournament);
bool isTournamentOver(const Tournament& tournament);

void startNewTournament(Tournament& tournament, uint64_t seed);
void prepareNextDeck(Tournament& tournament);
bool applyHandResult(Tournament& tournament, const HandState& hand);

// Binary, little-endian, checksummed formats. `out` must hold at least
// kTournamentSaveBytes / kSettingsBytes. Returns bytes written, or 0 on error.
int encodeTournamentSave(const Tournament& tournament, uint8_t* out, int cap);
bool decodeTournamentSave(const uint8_t* data, int length, Tournament& out);

int encodeSettings(AiDifficulty difficulty, uint8_t* out, int cap);
bool decodeSettings(const uint8_t* data, int length, AiDifficulty& out);

}  // namespace poker
