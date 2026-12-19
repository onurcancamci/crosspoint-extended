#include <FreeInkUIDisplayTarget.h>
#include <ToyboxScreen.h>
#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "PokerScreens.h"
#include "PokerTestSupport.h"

namespace {

namespace fui = freeink::ui;
using pokertest::card;

struct DrawCall {
  enum Kind { Fill, Stroke, Text } kind = Fill;
  fui::Rect rect{};
  std::string text;
  fui::Color color = fui::Color::Transparent;
};

class FakeDrawTarget final : public fui::DrawTarget {
 public:
  fui::Size measureText(const fui::FontId, const char* text, const fui::TextStyle) const override {
    const size_t len = text == nullptr ? 0 : std::strlen(text);
    return fui::Size{static_cast<int16_t>(len * 10), 42};
  }
  int16_t lineHeight(const fui::FontId font) const override {
    if (font == fui::FONT_SLOT_SMALL) return 21;
    if (font == fui::FONT_SLOT_TITLE) return 63;
    return 42;
  }
  void fill(const fui::Rect rect, const fui::Paint paint, const uint8_t = 0, const uint8_t = fui::CornersAll) override {
    calls.push_back(DrawCall{DrawCall::Fill, rect, {}, paint.color});
  }
  void stroke(const fui::Rect rect, const fui::Paint paint, const uint8_t, const uint8_t = 0,
              const uint8_t = fui::CornersAll) override {
    calls.push_back(DrawCall{DrawCall::Stroke, rect, {}, paint.color});
  }
  void line(const fui::Point, const fui::Point, const uint8_t, const fui::Paint paint) override {
    calls.push_back(DrawCall{DrawCall::Fill, {}, {}, paint.color});
  }
  void triangle(const fui::Point, const fui::Point, const fui::Point, const fui::Paint paint) override {
    calls.push_back(DrawCall{DrawCall::Fill, {}, {}, paint.color});
  }
  void text(const fui::Rect rect, const char* text, const fui::TextStyle style) override {
    calls.push_back(DrawCall{DrawCall::Text, rect, text == nullptr ? "" : text, style.color});
  }
  void bitmap(const fui::Rect, const fui::BitmapRef, const fui::BitmapMode, const fui::Paint foreground,
              const fui::Rotation) override {
    calls.push_back(DrawCall{DrawCall::Fill, {}, {}, foreground.color});
  }

  bool hasText(const char* text) const {
    for (const DrawCall& call : calls) {
      if (call.kind == DrawCall::Text && call.text == text) return true;
    }
    return false;
  }
  int countTextContaining(const char* needle) const {
    int count = 0;
    for (const DrawCall& call : calls) {
      if (call.kind == DrawCall::Text && call.text.find(needle) != std::string::npos) ++count;
    }
    return count;
  }
  bool hasBlackFill(const fui::Rect rect) const {
    for (const DrawCall& call : calls) {
      if (call.kind == DrawCall::Fill && call.color == fui::Color::Black && call.rect.x == rect.x &&
          call.rect.y == rect.y && call.rect.width == rect.width && call.rect.height == rect.height) {
        return true;
      }
    }
    return false;
  }
  std::vector<DrawCall> calls;
};

fui::DeviceContext testDevice() {
  fui::DeviceContext device;
  device.width = 480;
  device.height = 800;
  device.orientation = fui::Orientation::Portrait;
  device.touchOrientation = fui::touchOrientationFor(device.orientation);
  device.hasTouch = true;
  return device;
}

template <typename Builder>
void renderScreen(FakeDrawTarget& target, toybox::Interactions& interactions, Builder&& builder) {
  const fui::DeviceContext device = testDevice();
  const fui::InputSnapshot noInput{};
  toybox::Frame frame(target, device, noInput, interactions);
  toybox::Screen screen(frame);
  builder(screen);
}

fui::ActionEvent tapAt(toybox::Interactions& interactions, const int x, const int y) {
  paintclock::notePainted();
  fui::InputSnapshot tap{};
  tap.touchReleased = true;
  tap.touchX = static_cast<int16_t>(x);
  tap.touchY = static_cast<int16_t>(y);
  return interactions.route(tap);
}

bool hasActionValue(const toybox::Interactions& interactions, const fui::ActionId action, const int value) {
  for (size_t i = 0; i < interactions.count(); ++i) {
    const fui::Interaction& hit = interactions.data()[i];
    if (hit.action == action && hit.value == value) return true;
  }
  return false;
}

bool hasAction(const toybox::Interactions& interactions, const fui::ActionId action) {
  for (size_t i = 0; i < interactions.count(); ++i) {
    if (interactions.data()[i].action == action) return true;
  }
  return false;
}

poker::PublicState tableState() {
  poker::PublicState state;
  for (int s = 0; s < poker::kPlayers; ++s) {
    state.stacks[s] = 1500;
    state.bets[s] = 0;
    state.committed[s] = 0;
  }
  state.dealtMask = 0x0F;
  state.buttonSeat = 0;
  state.smallBlindSeat = 1;
  state.bigBlindSeat = 2;
  state.smallBlind = 10;
  state.bigBlind = 20;
  state.street = poker::Street::Flop;
  state.boardCount = 3;
  state.board[0] = card("4c");
  state.board[1] = card("5d");
  state.board[2] = card("6h");
  state.currentBet = 40;
  state.minRaiseIncrement = 20;
  state.actingSeat = 0;
  state.fullBet = true;
  state.bets[0] = 0;
  state.bets[1] = 40;
  state.bets[2] = 40;
  state.bets[3] = 0;
  state.committed[0] = 0;
  state.committed[1] = 40;
  state.committed[2] = 40;
  state.committed[3] = 0;
  state.stacks[0] = 1500;
  state.stacks[1] = 1460;
  state.stacks[2] = 1460;
  state.stacks[3] = 1500;
  return state;
}

}  // namespace

TEST(PokerUiTest, StartMenuShowsContinueOnlyWithSavedGame) {
  pokerui::MenuModel noSave;
  noSave.hasSavedGame = false;
  EXPECT_EQ(pokerui::startRows(noSave), 3);
  EXPECT_EQ(pokerui::startRowAt(noSave, 0), pokerui::MenuRow::NewTournament);
  EXPECT_EQ(pokerui::startRowAt(noSave, 1), pokerui::MenuRow::HowTo);
  EXPECT_EQ(pokerui::startRowAt(noSave, 2), pokerui::MenuRow::Settings);
  EXPECT_EQ(pokerui::startRowAt(noSave, 99), pokerui::MenuRow::Settings);

  FakeDrawTarget target;
  toybox::Interactions interactions;
  renderScreen(target, interactions, [&](toybox::Screen& screen) { pokerui::buildMenu(screen, noSave); });
  EXPECT_TRUE(target.hasText("POKER"));
  EXPECT_TRUE(target.hasText("NEW TOURNAMENT"));
  EXPECT_TRUE(target.hasText("HOW TO PLAY"));
  EXPECT_TRUE(target.hasText("SETTINGS"));
  EXPECT_FALSE(target.hasText("CONTINUE"));
  EXPECT_EQ(interactions.count(), 3u);
  const fui::ActionEvent tap = tapAt(interactions, 240, 700);
  EXPECT_TRUE(tap.action != fui::NO_ACTION || interactions.routable());

  pokerui::MenuModel saved;
  saved.hasSavedGame = true;
  saved.continueDetail = "L1 10/20 1460";
  EXPECT_EQ(pokerui::startRows(saved), 4);
  EXPECT_EQ(pokerui::startRowAt(saved, 0), pokerui::MenuRow::Continue);
  FakeDrawTarget savedTarget;
  toybox::Interactions savedInteractions;
  renderScreen(savedTarget, savedInteractions, [&](toybox::Screen& screen) { pokerui::buildMenu(screen, saved); });
  EXPECT_TRUE(savedTarget.hasText("CONTINUE"));
  EXPECT_TRUE(savedTarget.hasText("L1 10/20 1460"));
  EXPECT_EQ(savedInteractions.count(), 4u);
}

TEST(PokerUiTest, ActionLabelsAndRaiseClamping) {
  poker::LegalActions legal;
  legal.canCheck = true;
  char label[32];
  pokerui::formatCallLabel(legal, label, sizeof(label));
  EXPECT_STREQ(label, "CHECK");

  legal.canCheck = false;
  legal.canCall = true;
  legal.toCall = 40;
  legal.callAmount = 40;
  pokerui::formatCallLabel(legal, label, sizeof(label));
  EXPECT_STREQ(label, "CALL 40");

  legal.toCall = 120;
  legal.callAmount = 80;
  pokerui::formatCallLabel(legal, label, sizeof(label));
  EXPECT_STREQ(label, "CALL ALL-IN 80");

  poker::PublicState state = tableState();
  state.currentBet = 0;
  poker::LegalActions raiseLegal;
  raiseLegal.canBetOrRaise = true;
  raiseLegal.minRaiseTo = 40;
  raiseLegal.maxRaiseTo = 500;
  raiseLegal.toCall = 0;
  legal.canBetOrRaise = true;
  pokerui::formatBetRaiseLabel(state, raiseLegal, label, sizeof(label));
  EXPECT_STREQ(label, "BET");
  state.currentBet = 100;
  pokerui::formatBetRaiseLabel(state, raiseLegal, label, sizeof(label));
  EXPECT_STREQ(label, "RAISE");

  pokerui::formatRaiseLabel(240, label, sizeof(label));
  EXPECT_STREQ(label, "RAISE TO 240");

  EXPECT_EQ(pokerui::clampRaiseTo(10, raiseLegal), 40);
  EXPECT_EQ(pokerui::clampRaiseTo(120, raiseLegal), 120);
  EXPECT_EQ(pokerui::clampRaiseTo(900, raiseLegal), 500);

  pokerui::RaiseModel model;
  model.state = tableState();
  model.state.currentBet = 100;
  model.state.committed[0] = 100;
  model.state.committed[1] = 100;
  model.state.committed[2] = 100;
  model.state.committed[3] = 0;
  model.state.bets[0] = 0;
  model.state.bets[1] = 100;
  model.state.bets[2] = 100;
  model.state.bets[3] = 0;
  model.legal = raiseLegal;
  model.legal.minRaiseTo = 140;
  model.legal.maxRaiseTo = 500;
  model.legal.toCall = 100;
  model.raiseTo = 140;
  EXPECT_EQ(pokerui::raisePresetTo(0, model), 140);
  EXPECT_EQ(pokerui::raisePresetTo(1, model), 100 + (300 + 100) / 2);
  EXPECT_EQ(pokerui::raisePresetTo(2, model), 100 + 300 + 100);
  EXPECT_EQ(pokerui::raisePresetTo(3, model), 500);
  EXPECT_EQ(pokerui::stepRaiseTo(140, -1, model), 140);
  EXPECT_EQ(pokerui::stepRaiseTo(140, 1, model), 160);
  EXPECT_EQ(pokerui::stepRaiseTo(500, 1, model), 500);
}

TEST(PokerUiTest, TableShowsCardsAndRegistersOnlyEnabledControls) {
  pokerui::TableModel model;
  model.state = tableState();
  model.hole[0][0] = card("2c");
  model.hole[0][1] = card("3d");
  model.hole[1][0] = card("As");
  model.hole[1][1] = card("Ks");
  model.hole[2][0] = card("Qh");
  model.hole[2][1] = card("Jh");
  model.hole[3][0] = card("9s");
  model.hole[3][1] = card("8s");
  model.holeVisibleMask = poker::seatBit(0);
  model.humanTurn = true;
  model.legal.canFold = true;
  model.legal.canCall = true;
  model.legal.toCall = 40;
  model.legal.callAmount = 40;
  model.legal.canAllIn = false;
  model.legal.canBetOrRaise = false;
  model.info = "LEVEL 1  10/20  HAND 1";
  model.statusLine = "";

  FakeDrawTarget target;
  toybox::Interactions interactions;
  renderScreen(target, interactions, [&](toybox::Screen& screen) { pokerui::buildTable(screen, model); });
  EXPECT_TRUE(target.hasText("YOU"));
  EXPECT_TRUE(target.hasText("AI 1"));
  EXPECT_TRUE(target.hasText("AI 2"));
  EXPECT_TRUE(target.hasText("AI 3"));
  EXPECT_TRUE(target.hasText("POT 80"));
  EXPECT_TRUE(target.hasText("FOLD"));
  EXPECT_TRUE(target.hasText("CALL 40"));
  EXPECT_TRUE(target.hasText("RAISE"));
  EXPECT_TRUE(target.hasText("ALL-IN"));
  EXPECT_TRUE(target.hasText("2"));
  EXPECT_TRUE(target.hasText("3"));
  EXPECT_FALSE(target.hasText("A")) << "AI hole cards must be backs before reveal";
  EXPECT_FALSE(target.hasText("K"));
  EXPECT_FALSE(target.hasText("Q"));
  EXPECT_FALSE(target.hasText("9"));
  EXPECT_TRUE(hasAction(interactions, pokerui::ActionFold));
  EXPECT_TRUE(hasAction(interactions, pokerui::ActionCheckCall));
  EXPECT_FALSE(hasAction(interactions, pokerui::ActionBetRaise));
  EXPECT_FALSE(hasAction(interactions, pokerui::ActionAllIn));
  EXPECT_TRUE(hasAction(interactions, pokerui::ActionTableMenu));

  paintclock::notePainted();
  EXPECT_EQ(tapAt(interactions, 125, 606).action, pokerui::ActionFold);
  EXPECT_EQ(tapAt(interactions, 355, 606).action, pokerui::ActionCheckCall);
  EXPECT_EQ(tapAt(interactions, 125, 706).action, fui::NO_ACTION);
  EXPECT_EQ(tapAt(interactions, 355, 706).action, fui::NO_ACTION);

  model.legal.canCheck = true;
  model.legal.canCall = false;
  model.legal.toCall = 0;
  model.legal.callAmount = 0;
  FakeDrawTarget checkTarget;
  toybox::Interactions checkInteractions;
  renderScreen(checkTarget, checkInteractions, [&](toybox::Screen& screen) { pokerui::buildTable(screen, model); });
  EXPECT_TRUE(checkTarget.hasText("CHECK"));
  EXPECT_TRUE(hasAction(checkInteractions, pokerui::ActionCheckCall));
}

TEST(PokerUiTest, SidePotSummaryAndRaisePanelControls) {
  char summary[64];
  poker::PublicState state = tableState();
  state.committed[0] = 50;
  state.committed[1] = 100;
  state.committed[2] = 200;
  state.committed[3] = 200;
  state.bets[0] = 0;
  state.bets[1] = 0;
  state.bets[2] = 0;
  state.bets[3] = 0;
  state.foldedMask = 0;
  pokerui::formatPotSummary(state, summary, sizeof(summary));
  EXPECT_STREQ(summary, "POT 550  SIDE 350");

  pokerui::RaiseModel model;
  model.state = tableState();
  model.state.currentBet = 0;
  model.state.committed[0] = 20;
  model.state.committed[1] = 20;
  model.state.committed[2] = 20;
  model.state.committed[3] = 20;
  model.legal.canFold = true;
  model.legal.canCheck = true;
  model.legal.canBetOrRaise = true;
  model.legal.minRaiseTo = 20;
  model.legal.maxRaiseTo = 1500;
  model.legal.toCall = 0;
  model.raiseTo = 20;

  FakeDrawTarget target;
  toybox::Interactions interactions;
  renderScreen(target, interactions, [&](toybox::Screen& screen) { pokerui::buildRaisePanel(screen, model); });
  EXPECT_TRUE(target.hasText("RAISE TO 20"));
  EXPECT_TRUE(target.hasText("MIN"));
  EXPECT_TRUE(target.hasText("1/2 POT"));
  EXPECT_TRUE(target.hasText("POT"));
  EXPECT_TRUE(target.hasText("ALL-IN"));
  EXPECT_TRUE(target.hasText("CONFIRM"));
  EXPECT_TRUE(target.hasText("CANCEL"));
  EXPECT_FALSE(hasAction(interactions, pokerui::ActionRaiseMinus));
  EXPECT_TRUE(hasAction(interactions, pokerui::ActionRaisePlus));
  EXPECT_TRUE(hasActionValue(interactions, pokerui::ActionRaisePreset, 0));
  EXPECT_EQ(tapAt(interactions, 125, 248).action, pokerui::ActionRaisePreset);
  EXPECT_EQ(tapAt(interactions, 125, 248).value, 0);
  EXPECT_EQ(tapAt(interactions, 416, 438).action, pokerui::ActionRaisePlus);
  EXPECT_EQ(tapAt(interactions, 125, 672).action, pokerui::ActionRaiseConfirm);
  EXPECT_EQ(tapAt(interactions, 355, 672).action, pokerui::ActionRaiseCancel);

  model.raiseTo = 1500;
  FakeDrawTarget maxTarget;
  toybox::Interactions maxInteractions;
  renderScreen(maxTarget, maxInteractions, [&](toybox::Screen& screen) { pokerui::buildRaisePanel(screen, model); });
  EXPECT_FALSE(hasAction(maxInteractions, pokerui::ActionRaisePlus));
  EXPECT_TRUE(hasAction(maxInteractions, pokerui::ActionRaiseMinus));
}

TEST(PokerUiTest, ResultRevealsWinnerHighlightsCardsAndOffersNextHand) {
  pokerui::TableModel table;
  table.state = tableState();
  table.state.complete = true;
  table.state.showdown = true;
  table.state.street = poker::Street::Complete;
  table.state.stacks[0] = 1800;
  table.state.stacks[1] = 1400;
  table.state.stacks[2] = 1400;
  table.state.stacks[3] = 1400;
  table.state.boardCount = 5;
  table.state.board[0] = card("Ah");
  table.state.board[1] = card("Kh");
  table.state.board[2] = card("Qh");
  table.state.board[3] = card("Jh");
  table.state.board[4] = card("2c");
  table.hole[0][0] = card("Th");
  table.hole[0][1] = card("3s");
  table.hole[1][0] = card("9c");
  table.hole[1][1] = card("9d");
  table.holeVisibleMask = static_cast<uint8_t>(poker::seatBit(0) | poker::seatBit(1));
  table.info = "LEVEL 1  10/20  HAND 1";
  table.humanSeat = 0;

  poker::HandResult result;
  result.showdown = true;
  result.revealedMask = static_cast<uint8_t>(poker::seatBit(0) | poker::seatBit(1));
  result.winnerMask = poker::seatBit(0);
  result.payouts[0] = 300;
  result.potCount = 1;
  result.pots[0].amount = 300;
  result.pots[0].eligibleMask = static_cast<uint8_t>(poker::seatBit(0) | poker::seatBit(1));
  result.pots[0].winnerMask = poker::seatBit(0);
  result.pots[0].payout[0] = 300;
  poker::Card seven[7] = {table.hole[0][0],     table.hole[0][1],     table.state.board[0], table.state.board[1],
                          table.state.board[2], table.state.board[3], table.state.board[4]};
  result.best[0] = poker::evaluateBest(seven, 7);
  result.bestValid[0] = true;

  pokerui::ResultModel model;
  model.table = table;
  model.result = result;
  FakeDrawTarget target;
  toybox::Interactions interactions;
  renderScreen(target, interactions, [&](toybox::Screen& screen) { pokerui::buildResult(screen, model); });
  EXPECT_TRUE(target.hasText("Straight Flush, Ace high"));
  EXPECT_EQ(target.countTextContaining("POT 300"), 2);
  EXPECT_EQ(target.countTextContaining("YOU +300"), 1);
  EXPECT_TRUE(target.hasText("NEXT HAND"));
  EXPECT_TRUE(hasAction(interactions, pokerui::ActionNextHand));
  // The winning five cards are the board's straight flush, so the first board
  // card rect is drawn with a full black highlight behind it.
  EXPECT_TRUE(target.hasBlackFill(fui::Rect{82, 312, 60, 78}));
  // AI seats are revealed at showdown.
  EXPECT_TRUE(target.hasText("9"));
  EXPECT_EQ(tapAt(interactions, 240, 692).action, pokerui::ActionNextHand);
}

TEST(PokerUiTest, TournamentEndAndSecondaryScreens) {
  pokerui::TableModel table;
  table.state = tableState();
  table.state.complete = true;
  table.state.dealtMask = 0x0F;
  pokerui::TournamentEndModel end;
  end.table = table;
  end.hasResult = false;
  end.message = "YOU WIN THE TOURNAMENT";
  FakeDrawTarget endTarget;
  toybox::Interactions endInteractions;
  renderScreen(endTarget, endInteractions, [&](toybox::Screen& screen) { pokerui::buildTournamentEnd(screen, end); });
  EXPECT_TRUE(endTarget.hasText("YOU WIN THE TOURNAMENT"));
  EXPECT_TRUE(endTarget.hasText("NEW TOURNAMENT"));
  EXPECT_TRUE(endTarget.hasText("MENU"));
  EXPECT_TRUE(hasAction(endInteractions, pokerui::ActionNewTournament));
  EXPECT_TRUE(hasAction(endInteractions, pokerui::ActionBackToMenu));
  EXPECT_EQ(tapAt(endInteractions, 240, 664).action, pokerui::ActionNewTournament);
  EXPECT_EQ(tapAt(endInteractions, 240, 736).action, pokerui::ActionBackToMenu);

  pokerui::SettingsModel settings;
  settings.difficulty = poker::AiDifficulty::Hard;
  settings.selected = 2;
  FakeDrawTarget settingsTarget;
  toybox::Interactions settingsInteractions;
  renderScreen(settingsTarget, settingsInteractions,
               [&](toybox::Screen& screen) { pokerui::buildSettings(screen, settings); });
  EXPECT_TRUE(settingsTarget.hasText("EASY"));
  EXPECT_TRUE(settingsTarget.hasText("NORMAL"));
  EXPECT_TRUE(settingsTarget.hasText("HARD"));
  EXPECT_TRUE(hasActionValue(settingsInteractions, pokerui::ActionDifficultyRow, 0));
  EXPECT_TRUE(hasActionValue(settingsInteractions, pokerui::ActionDifficultyRow, 2));
  EXPECT_TRUE(hasAction(settingsInteractions, pokerui::ActionSettingsBack));

  pokerui::HelpModel help;
  help.page = 0;
  FakeDrawTarget helpTarget;
  toybox::Interactions helpInteractions;
  renderScreen(helpTarget, helpInteractions, [&](toybox::Screen& screen) { pokerui::buildHelp(screen, help); });
  EXPECT_TRUE(helpTarget.hasText("HOW TO PLAY"));
  EXPECT_TRUE(helpTarget.hasText("NEXT"));
  EXPECT_TRUE(hasAction(helpInteractions, pokerui::ActionHelpNext));
  EXPECT_FALSE(hasAction(helpInteractions, pokerui::ActionHelpPrev));

  pokerui::ConfirmNewModel confirm;
  confirm.detail = "L1 10/20 1500";
  FakeDrawTarget confirmTarget;
  toybox::Interactions confirmInteractions;
  renderScreen(confirmTarget, confirmInteractions,
               [&](toybox::Screen& screen) { pokerui::buildConfirmNew(screen, confirm); });
  EXPECT_TRUE(confirmTarget.hasText("REPLACE SAVED TOURNAMENT?"));
  EXPECT_TRUE(hasAction(confirmInteractions, pokerui::ActionConfirmNew));
  EXPECT_TRUE(hasAction(confirmInteractions, pokerui::ActionCancelNew));
}
