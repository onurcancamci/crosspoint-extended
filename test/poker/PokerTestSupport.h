#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <utility>
#include <vector>

#include "PokerCore.h"

namespace pokertest {

inline poker::Card card(const char* text) {
  if (text == nullptr || text[0] == '\0') return poker::Card{};
  const char r = text[0];
  int rank = 0;
  if (r >= '2' && r <= '9')
    rank = r - '0';
  else if (r == 'T' || r == 't')
    rank = 10;
  else if (r == 'J' || r == 'j')
    rank = 11;
  else if (r == 'Q' || r == 'q')
    rank = 12;
  else if (r == 'K' || r == 'k')
    rank = 13;
  else if (r == 'A' || r == 'a')
    rank = 14;
  int suit = -1;
  const char s = text[1];
  if (s == 'c' || s == 'C')
    suit = poker::Clubs;
  else if (s == 'd' || s == 'D')
    suit = poker::Diamonds;
  else if (s == 'h' || s == 'H')
    suit = poker::Hearts;
  else if (s == 's' || s == 'S')
    suit = poker::Spades;
  return poker::makeCard(static_cast<uint8_t>(rank), static_cast<uint8_t>(suit));
}

struct DealOrder {
  int hole[poker::kPlayers][poker::kHoleCards]{};
  int board[poker::kBoardCards]{};
};

inline DealOrder computeDealOrder(const uint8_t liveMask, const int button) {
  DealOrder order{};
  for (auto& row : order.hole)
    for (int& index : row) index = -1;
  for (int& index : order.board) index = -1;
  int next = 0;
  const int liveCount = [&] {
    int n = 0;
    for (int s = 0; s < poker::kPlayers; ++s) n += (liveMask >> s) & 1;
    return n;
  }();
  const int first = poker::nextSeatWithMask(liveMask, button);
  for (int round = 0; round < poker::kHoleCards; ++round) {
    int seat = first;
    for (int i = 0; i < liveCount; ++i) {
      order.hole[seat][round] = next++;
      seat = poker::nextSeatWithMask(liveMask, seat);
    }
  }
  next++;  // burn before flop
  for (int i = 0; i < 3; ++i) order.board[i] = next++;
  next++;  // burn before turn
  order.board[3] = next++;
  next++;  // burn before river
  order.board[4] = next++;
  return order;
}

inline std::array<poker::Card, 52> makeDeck(const uint8_t liveMask, const int button, const poker::Card holes[4][2],
                                            const poker::Card* board, const int boardCount) {
  std::array<poker::Card, 52> deck{};
  bool used[52] = {};
  for (int i = 0; i < 52; ++i) deck[i] = poker::Card{};
  const DealOrder order = computeDealOrder(liveMask, button);
  auto place = [&](const int index, const poker::Card c) {
    if (index < 0 || index >= 52 || !poker::cardValid(c)) return;
    if (used[c.id]) return;
    deck[index] = c;
    used[c.id] = true;
  };
  for (int seat = 0; seat < poker::kPlayers; ++seat) {
    if ((liveMask & poker::seatBit(seat)) == 0) continue;
    for (int i = 0; i < 2; ++i) place(order.hole[seat][i], holes[seat][i]);
  }
  for (int i = 0; i < boardCount && i < 5; ++i) place(order.board[i], board[i]);
  int cursor = 0;
  for (int i = 0; i < 52; ++i) {
    if (deck[i].id != poker::kInvalidCardId) continue;
    while (cursor < 52 && used[cursor]) ++cursor;
    if (cursor >= 52) break;
    deck[i] = poker::Card{static_cast<uint8_t>(cursor)};
    used[cursor] = true;
  }
  return deck;
}

}  // namespace pokertest
