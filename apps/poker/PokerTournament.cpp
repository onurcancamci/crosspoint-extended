#include "PokerTournament.h"

#include <cstring>

namespace poker {

namespace {

uint32_t fnv1a(const uint8_t* data, int length) {
  uint32_t hash = 2166136261u;
  for (int i = 0; i < length; ++i) {
    hash ^= data[i];
    hash *= 16777619u;
  }
  return hash;
}

void writeU16(uint8_t* out, uint16_t value) {
  out[0] = static_cast<uint8_t>(value & 0xFFu);
  out[1] = static_cast<uint8_t>((value >> 8) & 0xFFu);
}

void writeU32(uint8_t* out, uint32_t value) {
  out[0] = static_cast<uint8_t>(value & 0xFFu);
  out[1] = static_cast<uint8_t>((value >> 8) & 0xFFu);
  out[2] = static_cast<uint8_t>((value >> 16) & 0xFFu);
  out[3] = static_cast<uint8_t>((value >> 24) & 0xFFu);
}

void writeU64(uint8_t* out, uint64_t value) {
  for (int i = 0; i < 8; ++i) out[i] = static_cast<uint8_t>((value >> (i * 8)) & 0xFFu);
}

uint16_t readU16(const uint8_t* in) { return static_cast<uint16_t>(in[0] | (static_cast<uint16_t>(in[1]) << 8)); }

uint32_t readU32(const uint8_t* in) {
  return static_cast<uint32_t>(in[0]) | (static_cast<uint32_t>(in[1]) << 8) | (static_cast<uint32_t>(in[2]) << 16) |
         (static_cast<uint32_t>(in[3]) << 24);
}

uint64_t readU64(const uint8_t* in) {
  uint64_t value = 0;
  for (int i = 0; i < 8; ++i) value |= static_cast<uint64_t>(in[i]) << (i * 8);
  return value;
}

}  // namespace

uint32_t blindLevelForHands(const uint32_t handsCompleted) {
  const uint32_t level = handsCompleted / kHandsPerBlindLevel;
  return level > kMaxBlindLevel ? kMaxBlindLevel : level;
}

int smallBlindForLevel(const uint8_t level) {
  const uint32_t shift = level > kMaxBlindLevel ? kMaxBlindLevel : level;
  return static_cast<int>(10u << shift);
}

int bigBlindForLevel(const uint8_t level) {
  const uint32_t shift = level > kMaxBlindLevel ? kMaxBlindLevel : level;
  return static_cast<int>(20u << shift);
}

int smallBlindForHands(const uint32_t handsCompleted) {
  return smallBlindForLevel(static_cast<uint8_t>(blindLevelForHands(handsCompleted)));
}

int bigBlindForHands(const uint32_t handsCompleted) {
  return bigBlindForLevel(static_cast<uint8_t>(blindLevelForHands(handsCompleted)));
}

uint8_t activeMask(const Tournament& tournament) {
  uint8_t mask = 0;
  for (int seat = 0; seat < kPlayers; ++seat) {
    if (tournament.status[seat] != 0 && tournament.stacks[seat] > 0) mask |= seatBit(seat);
  }
  return mask;
}

int activeCount(const Tournament& tournament) {
  const uint8_t mask = activeMask(tournament);
  int count = 0;
  for (int seat = 0; seat < kPlayers; ++seat) {
    if (mask & seatBit(seat)) ++count;
  }
  return count;
}

bool isTournamentOver(const Tournament& tournament) { return activeCount(tournament) <= 1; }

void prepareNextDeck(Tournament& tournament) {
  Rng rng;
  rng.seed(tournament.rngState);
  makeOrderedDeck(tournament.deck);
  shuffleDeck(tournament.deck, rng);
  tournament.rngState = rng.state;
}

void startNewTournament(Tournament& tournament, const uint64_t seed) {
  tournament = Tournament{};
  Rng rng;
  rng.seed(seed);
  tournament.rngState = rng.state;
  for (int seat = 0; seat < kPlayers; ++seat) {
    tournament.stacks[seat] = kStartingStack;
    tournament.status[seat] = 1;
  }
  tournament.buttonSeat = static_cast<uint8_t>(kHumanSeat);
  tournament.handsCompleted = 0;
  tournament.blindLevel = 0;
  prepareNextDeck(tournament);
}

bool applyHandResult(Tournament& tournament, const HandState& hand) {
  if (!hand.complete) return false;
  for (int seat = 0; seat < kPlayers; ++seat) {
    if (hand.stacks[seat] < 0) return false;
    tournament.stacks[seat] = hand.stacks[seat];
    tournament.status[seat] = hand.stacks[seat] > 0 ? 1 : 0;
  }
  ++tournament.handsCompleted;
  tournament.blindLevel = static_cast<uint8_t>(blindLevelForHands(tournament.handsCompleted));
  const uint8_t live = activeMask(tournament);
  if (live != 0) {
    const int next = nextSeatWithMask(live, tournament.buttonSeat);
    if (next >= 0) tournament.buttonSeat = static_cast<uint8_t>(next);
  }
  prepareNextDeck(tournament);
  return true;
}

int encodeTournamentSave(const Tournament& tournament, uint8_t* out, const int cap) {
  if (out == nullptr || cap < kTournamentSaveBytes) return 0;
  uint8_t* cursor = out;
  std::memcpy(cursor, "PKSV", 4);
  cursor += 4;
  writeU16(cursor, static_cast<uint16_t>(kTournamentSaveVersion));
  cursor += 2;
  constexpr uint16_t payloadLength = 86;
  writeU16(cursor, payloadLength);
  cursor += 2;

  for (int seat = 0; seat < kPlayers; ++seat) {
    writeU32(cursor, static_cast<uint32_t>(tournament.stacks[seat]));
    cursor += 4;
  }
  for (int seat = 0; seat < kPlayers; ++seat) {
    *cursor++ = tournament.status[seat];
  }
  *cursor++ = tournament.buttonSeat;
  writeU32(cursor, tournament.handsCompleted);
  cursor += 4;
  *cursor++ = tournament.blindLevel;
  writeU64(cursor, tournament.rngState);
  cursor += 8;
  for (int i = 0; i < 52; ++i) *cursor++ = tournament.deck[i].id;

  const int bodyLength = static_cast<int>(cursor - out);
  if (bodyLength != kTournamentSaveBytes - 4) return 0;
  writeU32(cursor, fnv1a(out, bodyLength));
  return bodyLength + 4;
}

bool decodeTournamentSave(const uint8_t* data, const int length, Tournament& out) {
  if (data == nullptr || length != kTournamentSaveBytes) return false;
  if (std::memcmp(data, "PKSV", 4) != 0) return false;
  if (readU16(data + 4) != kTournamentSaveVersion) return false;
  if (readU16(data + 6) != 86) return false;
  const uint32_t expected = readU32(data + kTournamentSaveBytes - 4);
  if (fnv1a(data, kTournamentSaveBytes - 4) != expected) return false;

  Tournament candidate{};
  const uint8_t* cursor = data + 8;
  int chipTotal = 0;
  int active = 0;
  for (int seat = 0; seat < kPlayers; ++seat) {
    const int32_t stack = static_cast<int32_t>(readU32(cursor));
    cursor += 4;
    if (stack < 0 || stack > kTotalChips) return false;
    candidate.stacks[seat] = stack;
    chipTotal += stack;
  }
  if (chipTotal != kTotalChips) return false;
  for (int seat = 0; seat < kPlayers; ++seat) {
    const uint8_t status = *cursor++;
    if (status > 1) return false;
    candidate.status[seat] = status;
    const bool hasChips = candidate.stacks[seat] > 0;
    if ((status != 0) != hasChips) return false;
    if (status != 0) ++active;
  }
  if (active < 1 || active > kPlayers) return false;
  candidate.buttonSeat = *cursor++;
  if (candidate.buttonSeat >= kPlayers) return false;
  if (candidate.status[candidate.buttonSeat] == 0) return false;
  candidate.handsCompleted = readU32(cursor);
  cursor += 4;
  candidate.blindLevel = *cursor++;
  if (candidate.blindLevel != blindLevelForHands(candidate.handsCompleted)) return false;
  candidate.rngState = readU64(cursor);
  cursor += 8;
  if (candidate.rngState == 0) return false;
  for (int i = 0; i < 52; ++i) candidate.deck[i] = Card{*cursor++};
  if (!isDeckPermutation(candidate.deck)) return false;

  out = candidate;
  return true;
}

int encodeSettings(const AiDifficulty difficulty, uint8_t* out, const int cap) {
  if (out == nullptr || cap < kSettingsBytes) return 0;
  const uint8_t value = static_cast<uint8_t>(difficulty);
  if (value > static_cast<uint8_t>(AiDifficulty::Hard)) return 0;
  std::memcpy(out, "PKCF", 4);
  writeU16(out + 4, static_cast<uint16_t>(kSettingsVersion));
  writeU16(out + 6, 2);
  out[8] = value;
  out[9] = 0;
  writeU32(out + 10, fnv1a(out, 10));
  return kSettingsBytes;
}

bool decodeSettings(const uint8_t* data, const int length, AiDifficulty& out) {
  if (data == nullptr || length != kSettingsBytes) return false;
  if (std::memcmp(data, "PKCF", 4) != 0) return false;
  if (readU16(data + 4) != kSettingsVersion) return false;
  if (readU16(data + 6) != 2) return false;
  if (readU32(data + 10) != fnv1a(data, 10)) return false;
  if (data[8] > static_cast<uint8_t>(AiDifficulty::Hard)) return false;
  if (data[9] != 0) return false;
  out = static_cast<AiDifficulty>(data[8]);
  return true;
}

}  // namespace poker
