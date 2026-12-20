#pragma once

// Reading Stats as a standalone SD-card app. Thin SDK adapter over the
// portable parser/aggregator: stream /.crosspoint/reading_sessions.jsonl
// read-only, then render the Summary, Books (+ detail) and Days screens.

#include <FreeInkUIDisplayTarget.h>
#include <ToyboxScreen.h>
#include <crosspoint_apps/cp_app.h>
#include <crosspoint_apps/cp_app_support.h>

#include "ReadingStatsCore.h"

class ReadingStatsApp final {
 public:
  explicit ReadingStatsApp(freeink::ui::DisplayTarget& target);
  ~ReadingStatsApp();

  int run();

 private:
  enum class Phase : uint8_t { Loading, Normal, ReadError, MemoryError };
  enum class Tab : uint8_t { Summary = 0, Books = 1, Days = 2 };

  void initialize();
  bool loadHistory();
  void render();
  void renderMessage(const char* line, const char* hint);
  void renderNormal();
  void renderSummary(freeink::ui::DrawTarget& target, const freeink::ui::Rect& content, freeink::ui::Frame<24>& frame);
  void renderBooks(freeink::ui::DrawTarget& target, const freeink::ui::Rect& content, freeink::ui::Frame<24>& frame);
  void renderBookDetail(freeink::ui::DrawTarget& target, const freeink::ui::Rect& content);
  void renderDays(freeink::ui::DrawTarget& target, const freeink::ui::Rect& content, freeink::ui::Frame<24>& frame);
  void drawTabs(freeink::ui::DrawTarget& target, freeink::ui::Rect row, freeink::ui::Frame<24>& frame,
                bool interactive);
  void drawFooter(freeink::ui::DrawTarget& target, const freeink::ui::Rect& rect, const char* hint);
  void drawEmpty(freeink::ui::DrawTarget& target, const freeink::ui::Rect& content, const char* line, const char* hint);
  void drawScrollbar(freeink::ui::DrawTarget& target, const freeink::ui::Rect& content, int topRow, int visibleRows,
                     int totalRows, int rowHeight, int rowGap);

  void handleInput(const cpapp::InputState& input);
  void handleNormalInput(const cpapp::InputState& input);
  void switchTab(int nextTab);
  void moveSelection(int delta);
  void openSelectedBook();
  void closeDetail();
  void requestUpdate() { updateRequested_ = true; }
  int visibleRowsFor(const freeink::ui::Rect& content, int rowHeight, int rowGap) const;

  freeink::ui::DisplayTarget& target_;
  toybox::Interactions interactions_;
  bool interactionsReady_ = false;
  bool updateRequested_ = true;
  bool fullRefreshPending_ = true;

  Phase phase_ = Phase::Loading;
  Tab tab_ = Tab::Summary;
  bool detailOpen_ = false;

  readingstats::Aggregator stats_;
  readingstats::Summary summary_{};

  int selectedBook_ = 0;
  int bookTop_ = 0;
  int booksVisibleRows_ = 6;
  int selectedDay_ = 0;
  int dayTop_ = 0;
  int daysVisibleRows_ = 7;
};
