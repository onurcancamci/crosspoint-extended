#include "PokerScreens.h"

#include <ToyboxFormat.h>

#include <cstdio>
#include <cstring>

namespace pokerui {

namespace {

using poker::Card;
using poker::HandCategory;
using poker::HandResult;
using poker::PublicState;

fui::TextStyle bodyStyle(const bool center = false) {
  fui::TextStyle style;
  style.font = toybox::kUiFont;
  style.color = fui::Color::Black;
  style.align = center ? fui::TextAlign::Center : fui::TextAlign::Left;
  return style;
}

fui::TextStyle tileStyle(const fui::Color color = fui::Color::Black, const bool center = false) {
  fui::TextStyle style;
  style.font = toybox::kTileFont;
  style.color = color;
  style.align = center ? fui::TextAlign::Center : fui::TextAlign::Left;
  return style;
}

void drawText(toybox::Screen& screen, const fui::Rect& rect, const char* text, const fui::TextStyle& style) {
  if (text == nullptr || text[0] == '\0') return;
  screen.target().text(rect, text, style);
}

void chrome(toybox::Screen& screen, const char* title, const fui::ActionId trailingAction = fui::NO_ACTION,
            const char* trailingLabel = nullptr) {
  // HeaderProps is ~1.2 KB and headerBand copies it again. A single static
  // scratch (rendering is single-threaded, and headerBand consumes it before
  // returning) keeps that off the 8 KB app worker stack.
  static fui::HeaderProps header;
  header.title = title;
  header.borderEdges = fui::EdgesNone;
  header.subtitleText = fui::TextStyle{};
  header.subtitleText.font = toybox::kUiFont;
  header.subtitleText.color = fui::Color::White;
  if (trailingLabel != nullptr && trailingAction != fui::NO_ACTION) {
    header.trailingLabel = trailingLabel;
    header.trailingAction = trailingAction;
    header.trailingStyles = toybox::bandFilledStyles();
    header.trailingText = fui::TextStyle{};
    header.trailingText.font = toybox::kUiFont;
    header.trailingText.color = fui::Color::Black;
    header.trailingText.align = fui::TextAlign::Center;
  } else {
    header.trailingLabel = nullptr;
    header.trailingAction = fui::NO_ACTION;
  }
  toybox::absoluteChrome(screen);
  toybox::headerBand(screen, header);
}

void outline(toybox::Screen& screen, const fui::Rect& box, const uint8_t weight, const fui::Color color) {
  screen.target().stroke(box, fui::Paint::solid(color), weight);
}

void drawSuit(toybox::Screen& screen, const uint8_t suit, const int16_t cx, const int16_t cy, const int16_t size) {
  const fui::Paint ink = fui::Paint::solid(fui::Color::Black);
  const int16_t r = size / 4 > 2 ? static_cast<int16_t>(size / 4) : 2;
  const int16_t half = static_cast<int16_t>(size / 2);
  switch (suit) {
    case poker::Clubs: {
      toybox::disc(screen, static_cast<int16_t>(cx - r), static_cast<int16_t>(cy - r / 2), r, fui::Color::Black);
      toybox::disc(screen, static_cast<int16_t>(cx + r), static_cast<int16_t>(cy - r / 2), r, fui::Color::Black);
      toybox::disc(screen, cx, static_cast<int16_t>(cy + r), r, fui::Color::Black);
      screen.target().triangle(fui::Point{static_cast<int16_t>(cx - r / 2), static_cast<int16_t>(cy + r)},
                               fui::Point{static_cast<int16_t>(cx + r / 2), static_cast<int16_t>(cy + r)},
                               fui::Point{cx, static_cast<int16_t>(cy + half + r)}, ink);
      break;
    }
    case poker::Diamonds: {
      screen.target().triangle(fui::Point{cx, static_cast<int16_t>(cy - half)},
                               fui::Point{static_cast<int16_t>(cx + half), cy},
                               fui::Point{cx, static_cast<int16_t>(cy + half)}, ink);
      screen.target().triangle(fui::Point{cx, static_cast<int16_t>(cy - half)},
                               fui::Point{static_cast<int16_t>(cx - half), cy},
                               fui::Point{cx, static_cast<int16_t>(cy + half)}, ink);
      break;
    }
    case poker::Hearts: {
      toybox::disc(screen, static_cast<int16_t>(cx - r), static_cast<int16_t>(cy - r / 2), r, fui::Color::Black);
      toybox::disc(screen, static_cast<int16_t>(cx + r), static_cast<int16_t>(cy - r / 2), r, fui::Color::Black);
      screen.target().triangle(fui::Point{static_cast<int16_t>(cx - 2 * r), static_cast<int16_t>(cy - r / 2)},
                               fui::Point{static_cast<int16_t>(cx + 2 * r), static_cast<int16_t>(cy - r / 2)},
                               fui::Point{cx, static_cast<int16_t>(cy + half + r / 2)}, ink);
      break;
    }
    case poker::Spades: {
      screen.target().triangle(fui::Point{cx, static_cast<int16_t>(cy - half)},
                               fui::Point{static_cast<int16_t>(cx - 2 * r), static_cast<int16_t>(cy + r / 2)},
                               fui::Point{static_cast<int16_t>(cx + 2 * r), static_cast<int16_t>(cy + r / 2)}, ink);
      toybox::disc(screen, static_cast<int16_t>(cx - r), static_cast<int16_t>(cy + r / 2), r, fui::Color::Black);
      toybox::disc(screen, static_cast<int16_t>(cx + r), static_cast<int16_t>(cy + r / 2), r, fui::Color::Black);
      screen.target().fill(
          fui::makeRect(static_cast<int16_t>(cx - r / 2), static_cast<int16_t>(cy + r), r, static_cast<int16_t>(r + 2)),
          ink);
      break;
    }
    default:
      break;
  }
}

void drawCard(toybox::Screen& screen, const fui::Rect& rect, const Card card, const bool faceUp,
              const bool highlighted) {
  if (rect.width <= 0 || rect.height <= 0) return;
  const fui::Paint black = fui::Paint::solid(fui::Color::Black);
  const fui::Paint white = fui::Paint::solid(fui::Color::White);
  fui::Rect face = rect;
  if (!faceUp) {
    screen.target().fill(rect, white);
    outline(screen, rect, 2, fui::Color::Black);
    const fui::Rect inner = rect.inset(fui::Insets{4, 4, 4, 4});
    screen.target().fill(inner, white);
    for (int16_t y = inner.y + 3; y + 2 < inner.bottom(); y += 8) {
      for (int16_t x = inner.x + 3; x + 2 < inner.right(); x += 8) {
        const bool offset = ((x - inner.x) / 8 + (y - inner.y) / 8) % 2 == 0;
        const int16_t px = static_cast<int16_t>(x + (offset ? 2 : 0));
        screen.target().fill(fui::makeRect(px, y, 3, 3), black);
      }
    }
    return;
  }
  if (highlighted) {
    screen.target().fill(rect, black);
    face = rect.inset(fui::Insets{3, 3, 3, 3});
  }
  screen.target().fill(face, white);
  outline(screen, face, highlighted ? 2 : 1, fui::Color::Black);
  if (!poker::cardValid(card)) return;
  const char rank[2] = {poker::rankChar(poker::cardRank(card)), '\0'};
  const int16_t textHeight = 21;
  const fui::Rect rankRect{static_cast<int16_t>(face.x + 3), static_cast<int16_t>(face.y + 2),
                           static_cast<int16_t>(face.width - 6), textHeight};
  drawText(screen, rankRect, rank, tileStyle(fui::Color::Black, false));
  const int16_t size = static_cast<int16_t>((face.width < face.height ? face.width : face.height) * 2 / 5);
  const int16_t cx = static_cast<int16_t>(face.x + face.width / 2 + 2);
  const int16_t cy = static_cast<int16_t>(face.y + face.height / 2 + 6);
  drawSuit(screen, poker::cardSuit(card), cx, cy, size);
}

int primaryWinner(const HandResult& result) {
  int winner = -1;
  int bestPayout = -1;
  for (int seat = 0; seat < poker::kPlayers; ++seat) {
    if ((result.winnerMask & poker::seatBit(seat)) == 0) continue;
    if (result.payouts[seat] > bestPayout) {
      bestPayout = result.payouts[seat];
      winner = seat;
    }
  }
  return winner;
}

bool boardCardHighlighted(const HandResult* result, const int winnerSeat, const Card card) {
  if (result == nullptr || winnerSeat < 0 || !result->bestValid[winnerSeat]) return false;
  return poker::cardInHandValue(result->best[winnerSeat], card);
}

void markerLabels(const PublicState& state, const int seat, const char* labels[3], int& count) {
  count = 0;
  if (seat == state.buttonSeat) labels[count++] = "D";
  if (seat == state.smallBlindSeat) labels[count++] = "SB";
  if (seat == state.bigBlindSeat) labels[count++] = "BB";
}

int markerWidth(const char* label) {
  if (label[1] == '\0') return 20;
  return 28;
}

void drawMarkers(toybox::Screen& screen, const PublicState& state, const int seat, const int rightX, const int y) {
  const char* labels[3];
  int count = 0;
  markerLabels(state, seat, labels, count);
  if (count == 0) return;
  int total = 0;
  for (int i = 0; i < count; ++i) total += markerWidth(labels[i]) + (i > 0 ? 3 : 0);
  int x = rightX - total;
  for (int i = 0; i < count; ++i) {
    const int width = markerWidth(labels[i]);
    if (labels[i][0] == 'D' && labels[i][1] == '\0') {
      toybox::disc(screen, static_cast<int16_t>(x + width / 2), static_cast<int16_t>(y + 10), 9, fui::Color::Black);
      const fui::Rect box{static_cast<int16_t>(x), static_cast<int16_t>(y), static_cast<int16_t>(width), 20};
      drawText(screen, box, "D", tileStyle(fui::Color::White, true));
    } else {
      const fui::Rect pill{static_cast<int16_t>(x), static_cast<int16_t>(y), static_cast<int16_t>(width), 20};
      screen.target().fill(pill, fui::Paint::solid(fui::Color::Black), 4);
      drawText(screen, pill, labels[i], tileStyle(fui::Color::White, true));
    }
    x += width + 3;
  }
}

void drawSeat(toybox::Screen& screen, const TableModel& model, const int seat, const fui::Rect& rect,
              const HandResult* result) {
  const PublicState& state = model.state;
  const bool dealt = (state.dealtMask & poker::seatBit(seat)) != 0;
  const bool folded = (state.foldedMask & poker::seatBit(seat)) != 0;
  const bool allIn = (state.allInMask & poker::seatBit(seat)) != 0;
  const bool human = seat == model.humanSeat;
  screen.target().fill(rect, fui::Paint::solid(fui::Color::White));
  outline(screen, rect, human ? 2 : 1, fui::Color::Black);
  if (!dealt && !human) return;
  if (folded) {
    screen.target().fill(rect, fui::Paint::dither(fui::Color::LightGray));
  }

  const int16_t left = static_cast<int16_t>(rect.x + 6);
  const int16_t right = static_cast<int16_t>(rect.right() - 6);
  const int cardW = human ? 70 : 26;
  const int cardH = human ? 96 : 36;
  const int cardsTotal = cardW * 2 + 4;
  const int cardX = right - cardsTotal;
  const int cardY = human ? static_cast<int>(rect.y + 18) : static_cast<int>(rect.y + 24);

  char name[24];
  std::snprintf(name, sizeof(name), "%s", seatName(seat));
  const fui::Rect nameRect{left, static_cast<int16_t>(rect.y + 4), static_cast<int16_t>(cardX - left - 4), 21};
  drawText(screen, nameRect, name, tileStyle());

  char stackLine[32];
  std::snprintf(stackLine, sizeof(stackLine), "STACK %d", state.stacks[seat]);
  const int lineY = human ? static_cast<int>(rect.y + 30) : static_cast<int>(rect.y + 24);
  drawText(screen, fui::Rect{left, static_cast<int16_t>(lineY), static_cast<int16_t>(cardX - left - 4), 21}, stackLine,
           tileStyle());

  char status[32];
  status[0] = '\0';
  if (result != nullptr) {
    if (state.stacks[seat] <= 0) {
      std::snprintf(status, sizeof(status), "OUT");
    } else if (result->payouts[seat] > 0) {
      std::snprintf(status, sizeof(status), "WON %d", result->payouts[seat]);
    } else if (folded) {
      std::snprintf(status, sizeof(status), "FOLDED");
    } else if (result->revealedMask & poker::seatBit(seat)) {
      std::snprintf(status, sizeof(status), "SHOWDOWN");
    }
  } else if (!dealt) {
    std::snprintf(status, sizeof(status), "OUT");
  } else if (folded) {
    std::snprintf(status, sizeof(status), "FOLDED");
  } else if (allIn) {
    if (state.bets[seat] > 0)
      std::snprintf(status, sizeof(status), "ALL-IN %d", state.bets[seat]);
    else
      std::snprintf(status, sizeof(status), "ALL-IN");
  } else if (state.bets[seat] > 0) {
    std::snprintf(status, sizeof(status), "BET %d", state.bets[seat]);
  }
  const int statusY = human ? static_cast<int>(rect.y + 54) : static_cast<int>(rect.y + 44);
  drawText(screen, fui::Rect{left, static_cast<int16_t>(statusY), static_cast<int16_t>(cardX - left - 4), 21}, status,
           tileStyle());

  const int markerY = static_cast<int>(rect.y + 4);
  const int markerRight = human ? static_cast<int>(cardX - 6) : static_cast<int>(rect.right() - 6);
  drawMarkers(screen, state, seat, markerRight, markerY);

  const bool cardsVisible = human || (model.holeVisibleMask & poker::seatBit(seat)) != 0;
  const uint8_t visibleMask = cardsVisible ? poker::seatBit(seat) : 0;
  if (human && !dealt && !poker::cardValid(model.hole[seat][0])) return;
  for (int i = 0; i < 2; ++i) {
    const fui::Rect cardRect{static_cast<int16_t>(cardX + i * (cardW + 4)), static_cast<int16_t>(cardY),
                             static_cast<int16_t>(cardW), static_cast<int16_t>(cardH)};
    const bool faceUp = visibleMask != 0 && poker::cardValid(model.hole[seat][i]);
    const int winner = result != nullptr ? primaryWinner(*result) : -1;
    const bool highlight = result != nullptr && faceUp && winner == seat && result->bestValid[seat] &&
                           poker::cardInHandValue(result->best[seat], model.hole[seat][i]);
    drawCard(screen, cardRect, model.hole[seat][i], faceUp, highlight);
  }
}

struct TableGeometry {
  int16_t topY;
  int16_t sideY;
  int16_t humanY;
  int16_t potY;
  int16_t boardY;
};

constexpr TableGeometry kTableGeometry{110, 178, 420, 264, 288};
constexpr TableGeometry kResultGeometry{136, 204, 486, 288, 312};

void drawCommunity(toybox::Screen& screen, const TableModel& model, const HandResult* result,
                   const TableGeometry& geometry) {
  const PublicState& state = model.state;
  const int winner = result != nullptr ? primaryWinner(*result) : -1;
  const int16_t cardW = 60;
  const int16_t cardH = 78;
  const int16_t gap = 4;
  const int16_t total = cardW * 5 + gap * 4;
  const int16_t startX = static_cast<int16_t>((screen.device().width - total) / 2);
  const int16_t y = geometry.boardY;
  for (int i = 0; i < 5; ++i) {
    const fui::Rect rect{static_cast<int16_t>(startX + i * (cardW + gap)), y, cardW, cardH};
    if (i < state.boardCount) {
      const bool highlight = boardCardHighlighted(result, winner, state.board[i]);
      drawCard(screen, rect, state.board[i], true, highlight);
    } else {
      screen.target().fill(rect, fui::Paint::solid(fui::Color::White));
      outline(screen, rect, 1, fui::Color::Black);
    }
  }
}

void drawTablePanels(toybox::Screen& screen, const TableModel& model, const HandResult* result,
                     const TableGeometry& geometry) {
  const PublicState& state = model.state;
  const uint8_t dealt = state.dealtMask;
  const bool humanDealt = (dealt & poker::seatBit(model.humanSeat)) != 0;
  int other = -1;
  int otherCount = 0;
  for (int seat = 0; seat < poker::kPlayers; ++seat) {
    if (seat == model.humanSeat) continue;
    if ((dealt & poker::seatBit(seat)) != 0) {
      other = seat;
      ++otherCount;
    }
  }
  const fui::Rect humanRect{12, geometry.humanY, 456, 132};
  drawSeat(screen, model, model.humanSeat, humanRect, result);
  if (humanDealt && otherCount == 1) {
    drawSeat(screen, model, other, fui::Rect{120, geometry.topY, 240, 62}, result);
    return;
  }
  if (dealt & poker::seatBit(2)) drawSeat(screen, model, 2, fui::Rect{120, geometry.topY, 240, 62}, result);
  if (dealt & poker::seatBit(1)) drawSeat(screen, model, 1, fui::Rect{12, geometry.sideY, 180, 80}, result);
  if (dealt & poker::seatBit(3)) drawSeat(screen, model, 3, fui::Rect{288, geometry.sideY, 180, 80}, result);
}

void drawLog(toybox::Screen& screen, const TableModel& model) {
  if (model.logCount <= 0) return;
  int start = model.logCount > 2 ? model.logCount - 2 : 0;
  int line = 0;
  for (int i = start; i < model.logCount && line < 2; ++i, ++line) {
    const char* text = model.logLines[i];
    if (text == nullptr) continue;
    const int16_t y = static_cast<int16_t>(370 + line * 21);
    drawText(screen, fui::Rect{16, y, 448, 21}, text, tileStyle(fui::Color::Black, true));
  }
}

void drawMenuArt(toybox::Screen& screen, const fui::Rect& room) {
  if (room.empty()) return;
  const int16_t cardW = 76;
  const int16_t cardH = 104;
  const int16_t centerX = static_cast<int16_t>(room.x + room.width / 2);
  const int16_t cardY = static_cast<int16_t>(room.y + (room.height - cardH) / 2 + 8);
  const fui::Rect left{static_cast<int16_t>(centerX - cardW - 8), static_cast<int16_t>(cardY + 10), cardW, cardH};
  const fui::Rect right{static_cast<int16_t>(centerX + 8), cardY, cardW, cardH};
  drawCard(screen, left, poker::makeCard(14, poker::Spades), true, false);
  drawCard(screen, right, poker::makeCard(13, poker::Hearts), true, false);
  for (const int offset : {-30, 30}) {
    const int16_t cx = static_cast<int16_t>(centerX + offset);
    const int16_t cy = static_cast<int16_t>(cardY + cardH + 36);
    toybox::disc(screen, cx, cy, 16, fui::Color::Black);
    toybox::disc(screen, cx, cy, 12, fui::Color::White);
    toybox::disc(screen, cx, cy, 7, fui::Color::Black);
    toybox::disc(screen, cx, cy, 3, fui::Color::White);
  }
}

void buildResultBody(toybox::Screen& screen, const TableModel& table, const HandResult* result, const bool hasResult,
                     const bool endButtons, const char* message) {
  chrome(screen, endButtons ? "TOURNAMENT" : "RESULT", ActionBackToMenu, "MENU");
  drawTablePanels(screen, table, result, kResultGeometry);

  char banner[64];
  banner[0] = '\0';
  if (message != nullptr && message[0] != '\0') {
    std::snprintf(banner, sizeof(banner), "%s", message);
  } else if (result != nullptr && hasResult) {
    if (result->showdown) {
      const int winner = primaryWinner(*result);
      if (winner >= 0 && result->bestValid[winner]) {
        poker::formatHandName(result->best[winner], banner, sizeof(banner));
      } else {
        std::snprintf(banner, sizeof(banner), "SHOWDOWN");
      }
    } else {
      std::snprintf(banner, sizeof(banner), "ALL FOLDED");
    }
  } else {
    std::snprintf(banner, sizeof(banner), "TOURNAMENT OVER");
  }
  drawText(screen, fui::Rect{16, 88, 448, 42}, banner, bodyStyle(true));

  char potLine[64];
  if (result != nullptr && hasResult) {
    int total = 0;
    int side = 0;
    for (int i = 0; i < result->potCount; ++i) {
      total += result->pots[i].amount;
      if (i > 0) side += result->pots[i].amount;
    }
    if (result->potCount > 1) {
      std::snprintf(potLine, sizeof(potLine), "POT %d  SIDE %d", total, side);
    } else {
      std::snprintf(potLine, sizeof(potLine), "POT %d", total);
    }
  } else {
    formatPotSummary(table.state, potLine, sizeof(potLine));
  }
  drawText(screen, fui::Rect{16, kResultGeometry.potY, 448, 21}, potLine, tileStyle(fui::Color::Black, true));
  drawCommunity(screen, table, result, kResultGeometry);

  int line = 0;
  if (result != nullptr && hasResult) {
    for (int index = 0; index < result->potCount && index < 4; ++index) {
      const poker::PotAward& award = result->pots[index];
      char text[80];
      int used = std::snprintf(text, sizeof(text), "%s %d:", index == 0 ? "POT" : "SIDE", award.amount);
      if (used < 0) used = 0;
      for (int seat = 0; seat < poker::kPlayers && used < static_cast<int>(sizeof(text)) - 2; ++seat) {
        if ((award.winnerMask & poker::seatBit(seat)) == 0) continue;
        const int added = std::snprintf(text + used, sizeof(text) - static_cast<size_t>(used), " %s +%d",
                                        seatName(seat), award.payout[seat]);
        if (added > 0) used += added;
      }
      drawText(screen, fui::Rect{16, static_cast<int16_t>(396 + line * 21), 448, 21}, text,
               tileStyle(fui::Color::Black, true));
      ++line;
    }
  } else {
    for (int seat = 0; seat < poker::kPlayers && line < 4; ++seat) {
      char text[48];
      std::snprintf(text, sizeof(text), "%s  %d", seatName(seat), table.state.stacks[seat]);
      drawText(screen, fui::Rect{16, static_cast<int16_t>(396 + line * 21), 448, 21}, text,
               tileStyle(fui::Color::Black, true));
      ++line;
    }
  }
  if (line == 0) {
    const int winner = result != nullptr ? primaryWinner(*result) : -1;
    if (winner >= 0) {
      char text[48];
      std::snprintf(text, sizeof(text), "%s +%d", seatName(winner), result->payouts[winner]);
      drawText(screen, fui::Rect{16, 396, 448, 21}, text, tileStyle(fui::Color::Black, true));
    }
  }

  fui::ButtonProps button;
  if (endButtons) {
    button.label = "NEW TOURNAMENT";
    button.action = ActionNewTournament;
    button.borderEdges = fui::EdgesNone;
    button.styles = toybox::invertedStyles();
    screen.button(button, fui::Rect{16, 632, 448, 64});

    button = fui::ButtonProps{};
    button.label = "MENU";
    button.action = ActionBackToMenu;
    button.borderEdges = fui::EdgesAll;
    button.styles = toybox::rowStyles();
    screen.button(button, fui::Rect{16, 704, 448, 64});
  } else {
    button.label = "NEXT HAND";
    button.action = ActionNextHand;
    button.borderEdges = fui::EdgesNone;
    button.styles = toybox::invertedStyles();
    screen.button(button, fui::Rect{16, 660, 448, 64});
  }
}

}  // namespace

int startRows(const MenuModel& model) {
  return model.hasSavedGame ? static_cast<int>(MenuRow::Count) : static_cast<int>(MenuRow::Count) - 1;
}

MenuRow startRowAt(const MenuModel& model, const int visibleIndex) {
  const int count = startRows(model);
  const int clamped = visibleIndex < 0 ? 0 : (visibleIndex >= count ? count - 1 : visibleIndex);
  return static_cast<MenuRow>(model.hasSavedGame ? clamped : clamped + 1);
}

const char* startRowLabel(const MenuRow row) {
  switch (row) {
    case MenuRow::Continue:
      return "CONTINUE";
    case MenuRow::NewTournament:
      return "NEW TOURNAMENT";
    case MenuRow::HowTo:
      return "HOW TO PLAY";
    case MenuRow::Settings:
      return "SETTINGS";
    default:
      return "";
  }
}

fui::Rect buildMenu(toybox::Screen& screen, const MenuModel& model) {
  chrome(screen, "POKER");
  screen.insetContent(fui::Insets{toybox::kGutter * 3, toybox::kMargin, toybox::kMargin, toybox::kMargin});

  fui::ListItem rows[static_cast<int>(MenuRow::Count)] = {};
  const int count = startRows(model);
  for (int i = 0; i < count; ++i) {
    const MenuRow row = startRowAt(model, i);
    rows[i].label = startRowLabel(row);
    if (row == MenuRow::Continue) rows[i].value = model.continueDetail;
    rows[i].actionValue = static_cast<int16_t>(i);
  }
  fui::ListProps list;
  list.items = rows;
  list.count = static_cast<uint16_t>(count);
  list.selectedIndex = static_cast<int16_t>(model.selected);
  list.action = ActionMenuRow;
  list.rowHeight = toybox::kRowHeight;
  list.rowGap = 6;
  const int16_t listHeight = static_cast<int16_t>(count * toybox::kRowHeight + (count - 1) * 6 + 12);
  screen.list(list, listHeight, fui::LayoutAnchor::Bottom);
  const fui::Rect room = screen.body();
  drawMenuArt(screen, room);
  return room;
}

void buildConfirmNew(toybox::Screen& screen, const ConfirmNewModel& model) {
  chrome(screen, "NEW TOURNAMENT");
  drawText(screen, fui::Rect{24, 210, 432, 42}, "REPLACE SAVED TOURNAMENT?", bodyStyle(true));
  if (model.detail != nullptr && model.detail[0] != '\0') {
    drawText(screen, fui::Rect{24, 270, 432, 21}, model.detail, tileStyle(fui::Color::Black, true));
  }
  drawText(screen, fui::Rect{24, 306, 432, 21}, "THIS WILL CLEAR THE CURRENT SAVE.",
           tileStyle(fui::Color::Black, true));

  fui::ButtonProps button;
  button.label = "CANCEL";
  button.action = ActionCancelNew;
  button.borderEdges = fui::EdgesAll;
  button.styles = toybox::rowStyles();
  screen.button(button, fui::Rect{16, 696, 448, 64});

  button = fui::ButtonProps{};
  button.label = "NEW TOURNAMENT";
  button.action = ActionConfirmNew;
  button.borderEdges = fui::EdgesNone;
  button.styles = toybox::invertedStyles();
  screen.button(button, fui::Rect{16, 620, 448, 64});
}

const char* difficultyName(const poker::AiDifficulty difficulty) {
  switch (difficulty) {
    case poker::AiDifficulty::Easy:
      return "EASY";
    case poker::AiDifficulty::Normal:
      return "NORMAL";
    case poker::AiDifficulty::Hard:
      return "HARD";
    default:
      return "NORMAL";
  }
}

void buildSettings(toybox::Screen& screen, const SettingsModel& model) {
  chrome(screen, "AI DIFFICULTY");
  screen.insetContent(fui::Insets{toybox::kGutter * 3, toybox::kMargin, toybox::kMargin, toybox::kMargin});

  fui::ButtonProps back;
  back.label = "BACK TO MENU";
  back.action = ActionSettingsBack;
  back.borderEdges = fui::EdgesNone;
  back.styles = toybox::invertedStyles();
  screen.button(back, screen.takeBottom(toybox::kPillHeight));

  fui::ListItem rows[3] = {};
  rows[0].label = "EASY";
  rows[0].value = model.difficulty == poker::AiDifficulty::Easy ? "SELECTED" : "";
  rows[0].actionValue = 0;
  rows[1].label = "NORMAL";
  rows[1].value = model.difficulty == poker::AiDifficulty::Normal ? "SELECTED" : "";
  rows[1].actionValue = 1;
  rows[2].label = "HARD";
  rows[2].value = model.difficulty == poker::AiDifficulty::Hard ? "SELECTED" : "";
  rows[2].actionValue = 2;

  fui::ListProps list;
  list.items = rows;
  list.count = 3;
  list.selectedIndex = static_cast<int16_t>(model.selected);
  list.action = ActionDifficultyRow;
  screen.list(list);
}

int helpPageCount() { return 3; }

void buildHelp(toybox::Screen& screen, const HelpModel& model) {
  chrome(screen, "HOW TO PLAY", ActionHelpMenu, "MENU");
  const int page = model.page < 0 ? 0 : (model.page >= helpPageCount() ? helpPageCount() - 1 : model.page);
  char counter[24];
  std::snprintf(counter, sizeof(counter), "PAGE %d/%d", page + 1, helpPageCount());
  drawText(screen, fui::Rect{16, 90, 448, 21}, counter, tileStyle(fui::Color::Black, true));

  static constexpr const char* kPages[3][6] = {
      {"BASICS", "YOU PLUS THREE AI PLAYERS.", "EACH STARTS WITH 1500 CHIPS.", "BLINDS DOUBLE EVERY 8 HANDS.",
       "WIN EVERY CHIP TO TAKE IT DOWN.", "YOU ARE THE BOTTOM SEAT."},
      {"BETTING", "FOLD, CHECK/CALL, BET/RAISE OR ALL-IN.", "RAISE PANEL: MIN, 1/2 POT, POT,",
       "ALL-IN, +/- STEPPING, CONFIRM.", "CALLS ARE CLAMPED TO YOUR STACK.", "THE TABLE SHOWS BETS AND POTS."},
      {"SHOWDOWN", "BEST FIVE OF SEVEN CARDS WINS.", "SUITS NEVER BREAK A TIE.", "SPLIT POTS GIVE ODD CHIPS LEFT OF",
       "THE BUTTON. FOLDED CARDS STAY HIDDEN.", "BACK ON THE TABLE RETURNS TO MENU."},
  };
  for (int i = 0; i < 6; ++i) {
    const fui::TextStyle style = i == 0 ? bodyStyle(true) : tileStyle(fui::Color::Black, false);
    const fui::Rect rect{24, static_cast<int16_t>(136 + i * 38), 432, static_cast<int16_t>(i == 0 ? 42 : 21)};
    drawText(screen, rect, kPages[page][i], style);
  }

  const bool hasPrev = page > 0;
  const bool isLast = page + 1 >= helpPageCount();
  fui::ButtonProps button;
  button.label = "PREV";
  button.action = ActionHelpPrev;
  button.enabled = hasPrev;
  button.borderEdges = fui::EdgesAll;
  button.styles = hasPrev ? toybox::rowStyles() : toybox::disabledButtonStyles();
  screen.button(button, fui::Rect{16, 690, 219, 72});

  button = fui::ButtonProps{};
  button.label = isLast ? "DONE" : "NEXT";
  button.action = ActionHelpNext;
  button.borderEdges = fui::EdgesNone;
  button.styles = toybox::invertedStyles();
  screen.button(button, fui::Rect{245, 690, 219, 72});
}

const char* seatName(const int seat) {
  switch (seat) {
    case 0:
      return "YOU";
    case 1:
      return "AI 1";
    case 2:
      return "AI 2";
    case 3:
      return "AI 3";
    default:
      return "SEAT";
  }
}

void formatCallLabel(const poker::LegalActions& legal, char* out, const int cap) {
  if (out == nullptr || cap <= 0) return;
  if (legal.canCheck) {
    std::snprintf(out, static_cast<size_t>(cap), "CHECK");
  } else if (legal.canCall) {
    if (legal.callAmount < legal.toCall) {
      std::snprintf(out, static_cast<size_t>(cap), "CALL ALL-IN %d", legal.callAmount);
    } else {
      std::snprintf(out, static_cast<size_t>(cap), "CALL %d", legal.callAmount);
    }
  } else {
    std::snprintf(out, static_cast<size_t>(cap), "CALL");
  }
}

void formatBetRaiseLabel(const poker::PublicState& state, const poker::LegalActions& legal, char* out, const int cap) {
  (void)legal;
  if (out == nullptr || cap <= 0) return;
  std::snprintf(out, static_cast<size_t>(cap), "%s", state.currentBet == 0 ? "BET" : "RAISE");
}

void formatPotSummary(const PublicState& state, char* out, const int cap) {
  if (out == nullptr || cap <= 0) return;
  poker::PotResult pots;
  poker::buildPots(state.committed, state.foldedMask, pots);
  int side = 0;
  for (int i = 1; i < pots.count; ++i) side += pots.pots[i].amount;
  const int displayedPot = poker::totalPot(state);
  if (pots.count > 1) {
    std::snprintf(out, static_cast<size_t>(cap), "POT %d  SIDE %d", displayedPot, side);
  } else {
    std::snprintf(out, static_cast<size_t>(cap), "POT %d", displayedPot);
  }
}

int clampRaiseTo(const int desired, const poker::LegalActions& legal) {
  if (legal.maxRaiseTo < legal.minRaiseTo) return legal.minRaiseTo;
  if (desired < legal.minRaiseTo) return legal.minRaiseTo;
  if (desired > legal.maxRaiseTo) return legal.maxRaiseTo;
  return desired;
}

int raisePresetTo(const int preset, const RaiseModel& model) {
  const int pot = poker::totalPot(model.state);
  switch (preset) {
    case 0:
      return clampRaiseTo(model.legal.minRaiseTo, model.legal);
    case 1:
      return clampRaiseTo(model.state.currentBet + (pot + model.legal.toCall) / 2, model.legal);
    case 2:
      return clampRaiseTo(model.state.currentBet + pot + model.legal.toCall, model.legal);
    case 3:
      return clampRaiseTo(model.legal.maxRaiseTo, model.legal);
    default:
      return clampRaiseTo(model.raiseTo, model.legal);
  }
}

int stepRaiseTo(const int current, const int direction, const RaiseModel& model) {
  const int step = model.state.bigBlind > 0 ? model.state.bigBlind : 1;
  return clampRaiseTo(current + direction * step, model.legal);
}

void formatRaiseLabel(const int raiseTo, char* out, const int cap) {
  if (out == nullptr || cap <= 0) return;
  std::snprintf(out, static_cast<size_t>(cap), "RAISE TO %d", raiseTo);
}

fui::Rect buildRaisePanel(toybox::Screen& screen, const RaiseModel& model) {
  chrome(screen, "RAISE");
  const int raiseTo = clampRaiseTo(model.raiseTo, model.legal);
  char label[40];
  formatRaiseLabel(raiseTo, label, sizeof(label));
  drawText(screen, fui::Rect{16, 112, 448, 42}, label, bodyStyle(true));

  char info[64];
  std::snprintf(info, sizeof(info), "POT %d  CALL %d  MAX %d", poker::totalPot(model.state), model.legal.toCall,
                model.legal.maxRaiseTo);
  drawText(screen, fui::Rect{16, 164, 448, 21}, info, tileStyle(fui::Color::Black, true));

  // One ButtonProps scratch instead of one per control: the struct is ~400 B
  // and keeping five alive on the worker stack is what overflowed the app task.
  fui::ButtonProps button;
  static constexpr const char* kPresets[4] = {"MIN", "1/2 POT", "POT", "ALL-IN"};
  for (int i = 0; i < 4; ++i) {
    button = fui::ButtonProps{};
    button.label = kPresets[i];
    button.action = ActionRaisePreset;
    button.value = static_cast<int16_t>(i);
    button.styles = toybox::rowStyles();
    button.borderEdges = fui::EdgesAll;
    const int col = i % 2;
    const int row = i / 2;
    const fui::Rect rect{static_cast<int16_t>(col == 0 ? 16 : 245), static_cast<int16_t>(212 + row * 82), 219, 72};
    screen.button(button, rect);
  }

  const bool canMinus = raiseTo > model.legal.minRaiseTo;
  const bool canPlus = raiseTo < model.legal.maxRaiseTo;
  button = fui::ButtonProps{};
  button.label = "-";
  button.action = ActionRaiseMinus;
  button.enabled = canMinus;
  button.borderEdges = fui::EdgesNone;
  button.styles = canMinus ? toybox::invertedStyles() : toybox::disabledButtonStyles();
  screen.button(button, fui::Rect{16, 400, 96, 76});

  char amount[24];
  std::snprintf(amount, sizeof(amount), "%d", raiseTo);
  drawText(screen, fui::Rect{124, 418, 232, 42}, amount, bodyStyle(true));

  button = fui::ButtonProps{};
  button.label = "+";
  button.action = ActionRaisePlus;
  button.enabled = canPlus;
  button.borderEdges = fui::EdgesNone;
  button.styles = canPlus ? toybox::invertedStyles() : toybox::disabledButtonStyles();
  screen.button(button, fui::Rect{368, 400, 96, 76});

  char range[64];
  std::snprintf(range, sizeof(range), "MIN %d  MAX %d", model.legal.minRaiseTo, model.legal.maxRaiseTo);
  drawText(screen, fui::Rect{16, 496, 448, 21}, range, tileStyle(fui::Color::Black, true));

  button = fui::ButtonProps{};
  button.label = "CONFIRM";
  button.action = ActionRaiseConfirm;
  button.borderEdges = fui::EdgesNone;
  button.styles = toybox::invertedStyles();
  screen.button(button, fui::Rect{16, 636, 219, 72});

  button = fui::ButtonProps{};
  button.label = "CANCEL";
  button.action = ActionRaiseCancel;
  button.borderEdges = fui::EdgesAll;
  button.styles = toybox::rowStyles();
  screen.button(button, fui::Rect{245, 636, 219, 72});
  return fui::Rect{0, 0, 0, 0};
}

fui::Rect buildTable(toybox::Screen& screen, const TableModel& model) {
  chrome(screen, "POKER", ActionTableMenu, "MENU");
  if (model.info != nullptr && model.info[0] != '\0') {
    drawText(screen, fui::Rect{16, 86, 448, 21}, model.info, tileStyle(fui::Color::Black, true));
  }
  drawTablePanels(screen, model, nullptr, kTableGeometry);
  char potLine[64];
  formatPotSummary(model.state, potLine, sizeof(potLine));
  drawText(screen, fui::Rect{16, kTableGeometry.potY, 448, 21}, potLine, tileStyle(fui::Color::Black, true));
  drawCommunity(screen, model, nullptr, kTableGeometry);
  drawLog(screen, model);

  if (model.humanTurn) {
    char callLabel[32];
    formatCallLabel(model.legal, callLabel, sizeof(callLabel));
    char betLabel[16];
    formatBetRaiseLabel(model.state, model.legal, betLabel, sizeof(betLabel));

    struct Control {
      const char* label;
      fui::ActionId action;
      bool enabled;
      fui::Rect rect;
    };
    const fui::Rect foldRect{16, 562, 219, 88};
    const fui::Rect callRect{245, 562, 219, 88};
    const fui::Rect raiseRect{16, 662, 219, 88};
    const fui::Rect allInRect{245, 662, 219, 88};
    const Control controls[4] = {
        {"FOLD", ActionFold, model.legal.canFold, foldRect},
        {callLabel, ActionCheckCall, model.legal.canCheck || model.legal.canCall, callRect},
        {betLabel, ActionBetRaise, model.legal.canBetOrRaise, raiseRect},
        {"ALL-IN", ActionAllIn, model.legal.canAllIn, allInRect},
    };
    for (const Control& control : controls) {
      fui::ButtonProps button;
      button.label = control.label;
      button.action = control.action;
      button.enabled = control.enabled;
      button.borderEdges = fui::EdgesNone;
      button.styles = control.enabled ? toybox::invertedStyles() : toybox::disabledButtonStyles();
      screen.button(button, control.rect);
    }
  } else {
    const char* status = model.statusLine != nullptr && model.statusLine[0] != '\0' ? model.statusLine : "WAITING";
    drawText(screen, fui::Rect{16, 618, 448, 42}, status, bodyStyle(true));
  }
  return fui::Rect{0, 0, 0, 0};
}

fui::Rect buildResult(toybox::Screen& screen, const ResultModel& model) {
  buildResultBody(screen, model.table, model.hasResult ? &model.result : nullptr, model.hasResult, model.tournamentOver,
                  model.message);
  return fui::Rect{0, 0, 0, 0};
}

fui::Rect buildTournamentEnd(toybox::Screen& screen, const TournamentEndModel& model) {
  buildResultBody(screen, model.table, model.hasResult ? &model.result : nullptr, model.hasResult, true, model.message);
  return fui::Rect{0, 0, 0, 0};
}

}  // namespace pokerui
