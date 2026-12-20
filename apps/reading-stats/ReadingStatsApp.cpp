#include "ReadingStatsApp.h"

#include <ToyboxFonts.h>
#include <ToyboxTheme.h>
#include <fonts/toybox_10.h>
#include <fonts/toybox_20.h>
#include <fonts/toybox_30.h>

#include <cstdio>
#include <cstring>
#include <new>

#ifdef SIMULATOR
// The simulator links all bundled apps into one binary, so each app needs
// unique symbol names for its metadata and entry point.
#define cp_app_metadata sim_reading_stats_metadata
#define cp_app_entry sim_reading_stats_entry
extern "C" const cp_app_metadata_t sim_reading_stats_metadata;
#endif

CP_APP_METADATA("reading-stats", "Reading Stats", 1, CP_HOST_ABI_VERSION);

namespace fui = freeink::ui;
namespace rs = readingstats;

namespace {

enum : fui::ActionId {
  ActionTab = 1,
  ActionBookRow = 2,
  ActionDayRow = 3,
};

constexpr int kTabRowHeight = 56;
constexpr int kFooterHeight = 24;
constexpr int kListRowHeight = 72;
constexpr int kListRowGap = 8;
constexpr int kDayRowHeight = 64;
constexpr int kDayRowGap = 8;
constexpr int kStatTileHeight = 90;
constexpr uint32_t kLoadingCheckBytes = 32 * 1024;

struct LoadContext {
  cp_file_t file = CP_FILE_INVALID;
  bool cancelled = false;
  uint32_t bytesSinceCheck = 0;
};

using Surface = toybox::Screen;

fui::TextStyle styleFor(const fui::FontId font, const fui::Color color,
                        const fui::TextAlign align = fui::TextAlign::Left, const uint8_t maxLines = 1) {
  fui::TextStyle style;
  style.font = font;
  style.color = color;
  style.align = align;
  style.maxLines = maxLines;
  return style;
}

void drawClipped(fui::DrawTarget& target, const fui::Rect& rect, const char* text, const fui::TextStyle& style) {
  if (text == nullptr || text[0] == '\0' || rect.width <= 0 || rect.height <= 0) return;
  if (target.measureText(style.font, text, style).width <= rect.width) {
    target.text(rect, text, style);
    return;
  }
  char buffer[128];
  size_t length = std::strlen(text);
  if (length > sizeof(buffer) - 4) length = sizeof(buffer) - 4;
  while (length > 0 && (static_cast<uint8_t>(text[length]) & 0xC0) == 0x80) --length;
  while (length > 0) {
    std::memcpy(buffer, text, length);
    buffer[length] = '.';
    buffer[length + 1] = '.';
    buffer[length + 2] = '.';
    buffer[length + 3] = '\0';
    if (target.measureText(style.font, buffer, style).width <= rect.width) {
      target.text(rect, buffer, style);
      return;
    }
    --length;
    while (length > 0 && (static_cast<uint8_t>(text[length]) & 0xC0) == 0x80) --length;
  }
  if (target.measureText(style.font, "...", style).width <= rect.width) target.text(rect, "...", style);
}

void formatSessions(const uint64_t count, char* out, const size_t capacity) {
  std::snprintf(out, capacity, "%llu session%s", static_cast<unsigned long long>(count), count == 1 ? "" : "s");
}

}  // namespace

ReadingStatsApp::ReadingStatsApp(fui::DisplayTarget& target) : target_(target) {}

ReadingStatsApp::~ReadingStatsApp() { stats_.end(); }

int ReadingStatsApp::run() {
  initialize();
  if (phase_ == Phase::Loading) {
    // Paint the loading state before the first chunk so the panel is never
    // blank while a large history streams in.
    render();
    if (!loadHistory()) {
      stats_.end();
      return 0;
    }
  }
  updateRequested_ = true;
  fullRefreshPending_ = true;

  while (!cp_exit_requested()) {
    if (updateRequested_) {
      render();
      updateRequested_ = false;
    }
    if (cp_exit_requested()) break;
    const cpapp::InputState input = cpapp::pollInput();
    handleInput(input);
    if (!updateRequested_ && !cp_exit_requested()) cp_delay_ms(20);
  }
  stats_.end();
  return 0;
}

void ReadingStatsApp::initialize() {
  rs::Allocator allocator;
  allocator.alloc = [](size_t bytes, void*) -> void* { return cp_malloc_psram(static_cast<uint32_t>(bytes)); };
  allocator.free = [](void* pointer, void*) { cp_free(pointer); };
  allocator.user = nullptr;
  if (!stats_.begin(allocator)) {
    phase_ = Phase::MemoryError;
    fullRefreshPending_ = true;
    updateRequested_ = true;
    return;
  }
  phase_ = Phase::Loading;
  tab_ = Tab::Summary;
  detailOpen_ = false;
  selectedBook_ = 0;
  bookTop_ = 0;
  selectedDay_ = 0;
  dayTop_ = 0;
  updateRequested_ = true;
}

int32_t readHistoryChunk(void* raw, void* buffer, const uint32_t capacity) {
  auto* context = static_cast<LoadContext*>(raw);
  if (context == nullptr) return -1;
  if (context->cancelled || cp_exit_requested()) {
    context->cancelled = true;
    return -1;
  }
  if (context->bytesSinceCheck >= kLoadingCheckBytes) {
    context->bytesSinceCheck = 0;
    const cpapp::InputState input = cpapp::pollInput();
    if (input.wasPressed(CP_BUTTON_BACK) || input.wasReleased(CP_BUTTON_BACK) || cp_exit_requested()) {
      context->cancelled = true;
      return -1;
    }
    cp_delay_ms(1);
  }
  const int32_t got = cp_storage_read(context->file, buffer, capacity);
  if (got > 0) context->bytesSinceCheck += static_cast<uint32_t>(got);
  return got;
}

bool abortHistoryRead(void* raw) {
  auto* context = static_cast<LoadContext*>(raw);
  if (context == nullptr) return true;
  if (context->cancelled || cp_exit_requested()) {
    context->cancelled = true;
    return true;
  }
  return false;
}

bool ReadingStatsApp::loadHistory() {
  cp_file_t file = cp_storage_open_path(rs::kLogPath, CP_STORAGE_READ);
  if (file == CP_FILE_INVALID) {
    // The ABI cannot distinguish a missing log from an unreadable open; show
    // the empty state rather than an error for the normal first-run case.
    stats_.finishInput();
    stats_.snapshot(&summary_);
    phase_ = Phase::Normal;
    fullRefreshPending_ = true;
    updateRequested_ = true;
    return true;
  }
  LoadContext context;
  context.file = file;
  context.cancelled = false;
  context.bytesSinceCheck = 0;
  const rs::ChunkReader reader{&readHistoryChunk, &abortHistoryRead, &context};
  uint32_t bytesRead = 0;
  const rs::LoadStatus status = stats_.loadFromReader(reader, &bytesRead);
  // Close the SD handle before entering the normal UI loop.
  cp_storage_close(file);
  if (status == rs::LoadStatus::Cancelled || context.cancelled || cp_exit_requested()) {
    cp_request_exit(0);
    return false;
  }
  if (status == rs::LoadStatus::ReadError || status == rs::LoadStatus::NotInitialized) {
    phase_ = Phase::ReadError;
    fullRefreshPending_ = true;
    updateRequested_ = true;
    return true;
  }
  stats_.snapshot(&summary_);
  phase_ = Phase::Normal;
  fullRefreshPending_ = true;
  updateRequested_ = true;
  return true;
}

int ReadingStatsApp::visibleRowsFor(const fui::Rect& content, const int rowHeight, const int rowGap) const {
  if (rowHeight <= 0) return 1;
  const int rows = (content.height + rowGap) / (rowHeight + rowGap);
  return rows < 1 ? 1 : rows;
}

void ReadingStatsApp::render() {
  if (phase_ != Phase::Normal) {
    if (phase_ == Phase::Loading) {
      renderMessage("Loading reading history...", nullptr);
    } else if (phase_ == Phase::ReadError) {
      renderMessage("Could not read reading history", "Press Back to exit");
    } else {
      renderMessage("Not enough memory", "Press Back to exit");
    }
    cpapp::present(CP_REFRESH_FULL);
    fullRefreshPending_ = false;
    return;
  }
  renderNormal();
  cpapp::present(fullRefreshPending_ ? CP_REFRESH_FULL : CP_REFRESH_FAST);
  fullRefreshPending_ = false;
}

void ReadingStatsApp::renderMessage(const char* line, const char* hint) {
  const fui::DeviceContext device = target_.deviceContext();
  target_.fill(device.screen(), fui::Paint::solid(fui::Color::White));
  interactions_.clear();
  interactionsReady_ = false;
  const fui::InputSnapshot noInput{};
  toybox::Frame frame(target_, device, noInput, interactions_);
  Surface surface(frame);
  fui::HeaderProps header;
  header.title = "READING STATS";
  header.borderEdges = fui::EdgesNone;
  toybox::headerBand(surface, header);
  surface.insetContent(fui::Insets{toybox::kGutter * 2, toybox::kMargin, toybox::kMargin, toybox::kMargin});
  const fui::Rect body = surface.body();
  const fui::TextStyle lineStyle = styleFor(fui::FONT_SLOT_BODY, fui::Color::Black, fui::TextAlign::Center, 2);
  const int bodyLine = target_.lineHeight(fui::FONT_SLOT_BODY);
  const int smallLine = target_.lineHeight(fui::FONT_SLOT_SMALL);
  fui::Rect lineRect{body.x, static_cast<int16_t>(body.y + (body.height - bodyLine * 2) / 2), body.width,
                     static_cast<int16_t>(bodyLine * 2)};
  if (hint != nullptr) lineRect.y = static_cast<int16_t>(lineRect.y - smallLine);
  if (line != nullptr) target_.text(lineRect, line, lineStyle);
  if (hint != nullptr) {
    fui::Rect hintRect{body.x, static_cast<int16_t>(lineRect.bottom() + 8), body.width,
                       static_cast<int16_t>(smallLine)};
    target_.text(hintRect, hint, styleFor(fui::FONT_SLOT_SMALL, fui::Color::Black, fui::TextAlign::Center));
  }
}

void ReadingStatsApp::renderNormal() {
  const fui::DeviceContext device = target_.deviceContext();
  target_.fill(device.screen(), fui::Paint::solid(fui::Color::White));
  interactionsReady_ = false;
  const fui::InputSnapshot noInput{};
  toybox::Frame frame(target_, device, noInput, interactions_);
  Surface surface(frame);
  fui::HeaderProps header;
  header.title = "READING STATS";
  header.borderEdges = fui::EdgesNone;
  toybox::headerBand(surface, header);

  const fui::Rect tabRow = surface.takeTop(kTabRowHeight);
  drawTabs(target_, tabRow, frame, true);

  surface.insetContent(fui::Insets{toybox::kGutter, toybox::kMargin, toybox::kMargin, toybox::kMargin});
  const fui::Rect footer = surface.takeBottom(kFooterHeight, 4);
  const fui::Rect content = surface.body();

  const char* hint = "L/R tabs  Back exit";
  if (detailOpen_) {
    hint = "Back returns to Books";
  } else if (tab_ == Tab::Books) {
    hint = "L/R tabs  Up/Down select  Confirm open  Back exit";
  } else if (tab_ == Tab::Days) {
    hint = "L/R tabs  Up/Down select  PgUp/PgDn scroll  Back exit";
  }
  drawFooter(target_, footer, hint);

  if (detailOpen_) {
    renderBookDetail(target_, content);
  } else if (tab_ == Tab::Summary) {
    renderSummary(target_, content, frame);
  } else if (tab_ == Tab::Books) {
    renderBooks(target_, content, frame);
  } else {
    renderDays(target_, content, frame);
  }

  interactionsReady_ = true;
  toybox::reportOverflow(interactions_, "Reading Stats");
}

void ReadingStatsApp::drawTabs(fui::DrawTarget& target, const fui::Rect row, fui::Frame<24>& frame,
                               const bool interactive) {
  const int gap = 6;
  const int margin = 4;
  const int slotWidth = (row.width - 2 * margin - 2 * gap) / 3;
  const char* labels[3] = {"Summary", "Books", "Days"};
  for (int i = 0; i < 3; ++i) {
    const int x = row.x + margin + i * (slotWidth + gap);
    const fui::Rect slot{static_cast<int16_t>(x), static_cast<int16_t>(row.y + 4), static_cast<int16_t>(slotWidth),
                         static_cast<int16_t>(row.height - 8)};
    const bool active = static_cast<int>(tab_) == i;
    const fui::Paint paper = fui::Paint::solid(active ? fui::Color::Black : fui::Color::White);
    target.fill(slot, paper, 4);
    if (!active) target.stroke(slot, fui::Paint::solid(fui::Color::Black), 2, 4);
    if (interactive) frame.hit(slot, ActionTab, static_cast<int16_t>(i));
    const fui::TextStyle style =
        styleFor(fui::FONT_SLOT_BODY, active ? fui::Color::White : fui::Color::Black, fui::TextAlign::Center);
    const int lineHeight = target.lineHeight(fui::FONT_SLOT_BODY);
    fui::Rect textRect{slot.x, static_cast<int16_t>(slot.y + (slot.height - lineHeight) / 2), slot.width,
                       static_cast<int16_t>(lineHeight)};
    target.text(textRect, labels[i], style);
  }
}

void ReadingStatsApp::drawFooter(fui::DrawTarget& target, const fui::Rect& rect, const char* hint) {
  if (hint == nullptr) return;
  const int lineHeight = target.lineHeight(fui::FONT_SLOT_SMALL);
  const fui::Rect textRect{rect.x, static_cast<int16_t>(rect.y + (rect.height - lineHeight) / 2), rect.width,
                           static_cast<int16_t>(lineHeight)};
  drawClipped(target, textRect, hint, styleFor(fui::FONT_SLOT_SMALL, fui::Color::Black));
}

void ReadingStatsApp::drawEmpty(fui::DrawTarget& target, const fui::Rect& content, const char* line, const char* hint) {
  const int bodyLine = target.lineHeight(fui::FONT_SLOT_BODY);
  const int smallLine = target.lineHeight(fui::FONT_SLOT_SMALL);
  const fui::TextStyle bodyStyle = styleFor(fui::FONT_SLOT_BODY, fui::Color::Black, fui::TextAlign::Center, 2);
  const int block = bodyLine + (hint != nullptr ? 11 + smallLine : 0);
  const int top = content.y + (content.height - block) / 2;
  target.text(fui::Rect{content.x, static_cast<int16_t>(top), content.width, static_cast<int16_t>(bodyLine * 2)}, line,
              bodyStyle);
  if (hint != nullptr) {
    target.text(fui::Rect{content.x, static_cast<int16_t>(top + bodyLine * 2 + 4), content.width,
                          static_cast<int16_t>(smallLine)},
                hint, styleFor(fui::FONT_SLOT_SMALL, fui::Color::Black, fui::TextAlign::Center));
  }
}

void ReadingStatsApp::drawScrollbar(fui::DrawTarget& target, const fui::Rect& content, const int topRow,
                                    const int visibleRows, const int totalRows, const int rowHeight, const int rowGap) {
  if (totalRows <= visibleRows || visibleRows <= 0) return;
  const int trackHeight = visibleRows * (rowHeight + rowGap) - rowGap;
  if (trackHeight <= 0) return;
  const int x = content.right() - 4;
  target.fill(fui::makeRect(x, content.y, 3, trackHeight), fui::Paint::dither(fui::Color::LightGray));
  int thumbHeight = trackHeight * visibleRows / totalRows;
  if (thumbHeight < 16) thumbHeight = 16;
  const int maxTop = totalRows - visibleRows;
  int thumbY = content.y;
  if (maxTop > 0) thumbY += (trackHeight - thumbHeight) * topRow / maxTop;
  target.fill(fui::makeRect(x, thumbY, 3, thumbHeight), fui::Paint::solid(fui::Color::Black));
}

void ReadingStatsApp::renderSummary(fui::DrawTarget& target, const fui::Rect& content, fui::Frame<24>&) {
  if (!summary_.hasSessions) {
    drawEmpty(target, content, "No reading sessions yet", "Sessions are recorded after active reading.");
    return;
  }
  const int smallLine = target.lineHeight(fui::FONT_SLOT_SMALL);
  const int bodyLine = target.lineHeight(fui::FONT_SLOT_BODY);
  const int displayLine = target.lineHeight(fui::FONT_SLOT_TITLE);
  int y = content.y;

  char text[112];
  target.text(fui::Rect{content.x, static_cast<int16_t>(y), content.width, static_cast<int16_t>(smallLine)},
              "Total reading time", styleFor(fui::FONT_SLOT_SMALL, fui::Color::Black));
  y += smallLine + 2;
  rs::formatDuration(summary_.totalSeconds, text, sizeof(text));
  target.text(fui::Rect{content.x, static_cast<int16_t>(y), content.width, static_cast<int16_t>(displayLine)}, text,
              styleFor(fui::FONT_SLOT_TITLE, fui::Color::Black));
  y += displayLine + 8;

  const int gap = 8;
  const int tileWidth = (content.width - gap) / 2;
  auto drawTile = [&](const int col, const int row, const char* label, const char* value) {
    const fui::Rect tile{static_cast<int16_t>(content.x + col * (tileWidth + gap)),
                         static_cast<int16_t>(y + row * (kStatTileHeight + gap)), static_cast<int16_t>(tileWidth),
                         static_cast<int16_t>(kStatTileHeight)};
    target.stroke(tile, fui::Paint::solid(fui::Color::Black), 2);
    target.text(fui::Rect{static_cast<int16_t>(tile.x + 8), static_cast<int16_t>(tile.y + 4),
                          static_cast<int16_t>(tile.width - 16), static_cast<int16_t>(smallLine)},
                label, styleFor(fui::FONT_SLOT_SMALL, fui::Color::Black));
    target.text(fui::Rect{static_cast<int16_t>(tile.x + 8), static_cast<int16_t>(tile.y + 4 + smallLine),
                          static_cast<int16_t>(tile.width - 16), static_cast<int16_t>(displayLine)},
                value, styleFor(fui::FONT_SLOT_TITLE, fui::Color::Black));
  };

  std::snprintf(text, sizeof(text), "%llu", static_cast<unsigned long long>(summary_.sessionCount));
  drawTile(0, 0, "Sessions", text);
  std::snprintf(text, sizeof(text), "%llu", static_cast<unsigned long long>(summary_.activeDays));
  drawTile(1, 0, "Active days", text);
  if (summary_.bookOverflow)
    std::snprintf(text, sizeof(text), "%llu+", static_cast<unsigned long long>(summary_.booksCount));
  else
    std::snprintf(text, sizeof(text), "%llu", static_cast<unsigned long long>(summary_.booksCount));
  drawTile(0, 1, "Books", text);
  std::snprintf(text, sizeof(text), "%llu%s", static_cast<unsigned long long>(stats_.latestStreak()),
                stats_.latestStreakTruncated() ? "+" : "");
  drawTile(1, 1, "Latest streak", text);
  y += 2 * kStatTileHeight + gap + 12;

  // Last read panel.
  const int lastReadHeight = 56;
  const fui::Rect lastRead{content.x, static_cast<int16_t>(y), content.width, static_cast<int16_t>(lastReadHeight)};
  target.stroke(lastRead, fui::Paint::solid(fui::Color::Black), 2);
  target.text(fui::Rect{static_cast<int16_t>(lastRead.x + 8), static_cast<int16_t>(lastRead.y + 4),
                        static_cast<int16_t>(lastRead.width - 16), static_cast<int16_t>(smallLine)},
              "Last read", styleFor(fui::FONT_SLOT_SMALL, fui::Color::Black));
  char aux[48];
  rs::formatDate(summary_.latestDay, aux, sizeof(aux));
  std::snprintf(text, sizeof(text), "%s  %s", aux, summary_.lastReadBookTitle);
  drawClipped(target,
              fui::Rect{static_cast<int16_t>(lastRead.x + 8), static_cast<int16_t>(lastRead.y + 4 + smallLine),
                        static_cast<int16_t>(lastRead.width - 16), static_cast<int16_t>(bodyLine)},
              text, styleFor(fui::FONT_SLOT_BODY, fui::Color::Black));
  y += lastReadHeight + 12;

  const bool overflowNote = summary_.bookOverflow || summary_.dayOverflow;
  const int noteHeight = overflowNote ? smallLine + 4 : 0;
  const int chartBottom = content.bottom() - noteHeight;
  const int chartHeaderH = smallLine + 2;
  const int dateLabelH = smallLine + 2;
  int chartHeight = chartBottom - (y + chartHeaderH + dateLabelH);
  if (chartHeight < 40) chartHeight = 40;
  const int chartY = y + chartHeaderH;

  target.text(fui::Rect{content.x, static_cast<int16_t>(y), content.width, static_cast<int16_t>(smallLine)},
              "Last 14 days", styleFor(fui::FONT_SLOT_SMALL, fui::Color::Black));
  const uint64_t latestSeconds = stats_.secondsOnDay(summary_.latestDay);
  std::snprintf(aux, sizeof(aux), "Latest ");
  const size_t prefix = std::strlen(aux);
  rs::formatDuration(latestSeconds, aux + prefix, sizeof(aux) - prefix);
  target.text(fui::Rect{content.x, static_cast<int16_t>(y), content.width, static_cast<int16_t>(smallLine)}, aux,
              styleFor(fui::FONT_SLOT_SMALL, fui::Color::Black, fui::TextAlign::Right));

  const int columnWidth = content.width / 14;
  const int barWidth = columnWidth > 6 ? columnWidth - 4 : columnWidth - 1;
  uint64_t maxDaySeconds = 0;
  for (int i = 0; i < 14; ++i) {
    const uint64_t seconds = stats_.secondsOnDay(summary_.latestDay - 13 + i);
    if (seconds > maxDaySeconds) maxDaySeconds = seconds;
  }
  const fui::Rect chart{content.x, static_cast<int16_t>(chartY), content.width, static_cast<int16_t>(chartHeight)};
  target.fill(fui::makeRect(chart.x, chart.bottom() - 1, chart.width, 1), fui::Paint::solid(fui::Color::Black));
  for (int i = 0; i < 14; ++i) {
    const uint64_t seconds = stats_.secondsOnDay(summary_.latestDay - 13 + i);
    const int colX = chart.x + i * columnWidth;
    const int barX = colX + (columnWidth - barWidth) / 2;
    if (seconds > 0 && maxDaySeconds > 0) {
      int barHeight = static_cast<int>((static_cast<uint64_t>(chartHeight - 2) * seconds) / maxDaySeconds);
      if (barHeight < 2) barHeight = 2;
      target.fill(fui::makeRect(barX, chart.bottom() - 1 - barHeight, barWidth, barHeight),
                  fui::Paint::solid(fui::Color::Black));
    } else {
      target.fill(fui::makeRect(barX, chart.bottom() - 4, barWidth, 3), fui::Paint::dither(fui::Color::LightGray));
    }
    char dateText2[16];
    rs::formatDate(summary_.latestDay - 13 + i, dateText2, sizeof(dateText2));
    // Day-of-month ticks fit every column; the header anchors the window.
    char label[8];
    const unsigned dayOfMonth = static_cast<unsigned>((dateText2[8] - '0') * 10 + (dateText2[9] - '0'));
    std::snprintf(label, sizeof(label), "%u", dayOfMonth);
    const fui::TextStyle labelStyle = styleFor(fui::FONT_SLOT_SMALL, fui::Color::Black, fui::TextAlign::Center);
    fui::Rect labelRect{static_cast<int16_t>(colX), static_cast<int16_t>(chart.bottom() + 2),
                        static_cast<int16_t>(columnWidth), static_cast<int16_t>(smallLine)};
    target.text(labelRect, label, labelStyle);
  }

  if (overflowNote) {
    target.text(fui::Rect{content.x, static_cast<int16_t>(content.bottom() - smallLine), content.width,
                          static_cast<int16_t>(smallLine)},
                "Some books/days are aggregated", styleFor(fui::FONT_SLOT_SMALL, fui::Color::Black));
  }
}

void ReadingStatsApp::renderBooks(fui::DrawTarget& target, const fui::Rect& content, fui::Frame<24>& frame) {
  const uint32_t count = stats_.bookCount();
  if (count == 0) {
    drawEmpty(target, content, "No books yet", "Read a book to see it here.");
    booksVisibleRows_ = 1;
    return;
  }
  if (selectedBook_ < 0) selectedBook_ = 0;
  if (selectedBook_ >= static_cast<int>(count)) selectedBook_ = static_cast<int>(count) - 1;
  const int bodyLine = target.lineHeight(fui::FONT_SLOT_BODY);
  const int smallLine = target.lineHeight(fui::FONT_SLOT_SMALL);
  fui::Rect listArea = content;
  if (summary_.bookOverflow) {
    listArea.height = static_cast<int16_t>(listArea.height - smallLine - 4);
    target.text(fui::Rect{content.x, static_cast<int16_t>(content.bottom() - smallLine), content.width,
                          static_cast<int16_t>(smallLine)},
                "Showing longest books; others aggregated", styleFor(fui::FONT_SLOT_SMALL, fui::Color::Black));
  }
  booksVisibleRows_ = visibleRowsFor(listArea, kListRowHeight, kListRowGap);
  const int totalRows = static_cast<int>(count) + (summary_.bookOverflow ? 1 : 0);
  const int maxTop = totalRows > booksVisibleRows_ ? totalRows - booksVisibleRows_ : 0;
  if (selectedBook_ < bookTop_) bookTop_ = selectedBook_;
  if (selectedBook_ >= bookTop_ + booksVisibleRows_) bookTop_ = selectedBook_ - booksVisibleRows_ + 1;
  if (bookTop_ > maxTop) bookTop_ = maxTop;
  if (bookTop_ < 0) bookTop_ = 0;

  const int listWidth = listArea.width - 8;
  for (int row = 0; row < booksVisibleRows_; ++row) {
    const int index = bookTop_ + row;
    if (index >= totalRows) break;
    const fui::Rect rect{listArea.x, static_cast<int16_t>(listArea.y + row * (kListRowHeight + kListRowGap)),
                         static_cast<int16_t>(listWidth), static_cast<int16_t>(kListRowHeight)};
    const bool overflowRow = index >= static_cast<int>(count);
    char text[96];
    char duration[24];
    if (overflowRow) {
      char sessions[40];
      formatSessions(summary_.otherBookSessions, sessions, sizeof(sessions));
      rs::formatDuration(summary_.otherBookSeconds, duration, sizeof(duration));
      std::snprintf(text, sizeof(text), "Other books (%s, %s)", sessions, duration);
      target.fill(rect, fui::Paint::dither(fui::Color::LightGray), 4);
      target.stroke(rect, fui::Paint::solid(fui::Color::Black), 1, 4);
      const fui::Rect textRect{static_cast<int16_t>(rect.x + 10), static_cast<int16_t>(rect.y + 8),
                               static_cast<int16_t>(rect.width - 20), static_cast<int16_t>(bodyLine)};
      drawClipped(target, textRect, text, styleFor(fui::FONT_SLOT_BODY, fui::Color::Black));
      continue;
    }
    const rs::BookStats* book = stats_.bookAt(static_cast<uint32_t>(index));
    if (book == nullptr) continue;
    const bool selected = index == selectedBook_;
    const fui::Color ink = selected ? fui::Color::White : fui::Color::Black;
    target.fill(rect, fui::Paint::solid(selected ? fui::Color::Black : fui::Color::White), 4);
    if (!selected) target.stroke(rect, fui::Paint::solid(fui::Color::Black), 1, 4);
    frame.hit(rect, ActionBookRow, static_cast<int16_t>(index));

    rs::formatDuration(book->totalSeconds, duration, sizeof(duration));
    const fui::TextStyle bodyStyle = styleFor(fui::FONT_SLOT_BODY, ink);
    const int durationWidth = target.measureText(fui::FONT_SLOT_BODY, duration, bodyStyle).width;
    const int pad = 10;
    const int titleWidth = rect.width - 2 * pad - durationWidth - 8;
    const fui::Rect titleRect{static_cast<int16_t>(rect.x + pad), static_cast<int16_t>(rect.y + 4),
                              static_cast<int16_t>(titleWidth > 10 ? titleWidth : 10), static_cast<int16_t>(bodyLine)};
    stats_.resolveBookTitle(*book, text, sizeof(text));
    drawClipped(target, titleRect, text, bodyStyle);
    const fui::Rect durationRect{static_cast<int16_t>(rect.right() - pad - durationWidth),
                                 static_cast<int16_t>(rect.y + 4), static_cast<int16_t>(durationWidth),
                                 static_cast<int16_t>(bodyLine)};
    target.text(durationRect, duration, bodyStyle);

    formatSessions(book->sessionCount, text, sizeof(text));
    const fui::Rect sessionsRect{static_cast<int16_t>(rect.x + pad), static_cast<int16_t>(rect.y + 4 + bodyLine),
                                 static_cast<int16_t>(rect.width - 2 * pad), static_cast<int16_t>(smallLine)};
    target.text(sessionsRect, text, styleFor(fui::FONT_SLOT_SMALL, ink));
  }
  drawScrollbar(target, listArea, bookTop_, booksVisibleRows_, totalRows, kListRowHeight, kListRowGap);
}

void ReadingStatsApp::renderBookDetail(fui::DrawTarget& target, const fui::Rect& content) {
  if (selectedBook_ < 0 || selectedBook_ >= static_cast<int>(stats_.bookCount())) {
    drawEmpty(target, content, "No book selected", nullptr);
    return;
  }
  const rs::BookStats* book = stats_.bookAt(static_cast<uint32_t>(selectedBook_));
  if (book == nullptr) return;
  const int bodyLine = target.lineHeight(fui::FONT_SLOT_BODY);
  const int smallLine = target.lineHeight(fui::FONT_SLOT_SMALL);
  int y = content.y;

  {
    char title[96];
    stats_.resolveBookTitle(*book, title, sizeof(title));
    const fui::Rect titleRect{content.x, static_cast<int16_t>(y), content.width, static_cast<int16_t>(bodyLine * 3)};
    target.text(titleRect, title, styleFor(fui::FONT_SLOT_BODY, fui::Color::Black, fui::TextAlign::Left, 3));
  }
  y += bodyLine * 3 + 8;
  target.fill(fui::makeRect(content.x, y, content.width, 2), fui::Paint::solid(fui::Color::Black));
  y += 12;

  auto drawRow = [&](const char* label, const char* value) {
    const fui::Rect rowRect{content.x, static_cast<int16_t>(y), content.width, 44};
    target.text(fui::Rect{static_cast<int16_t>(rowRect.x), static_cast<int16_t>(rowRect.y + 4),
                          static_cast<int16_t>(rowRect.width / 2), static_cast<int16_t>(smallLine)},
                label, styleFor(fui::FONT_SLOT_SMALL, fui::Color::Black));
    drawClipped(target,
                fui::Rect{static_cast<int16_t>(rowRect.x + rowRect.width / 2), static_cast<int16_t>(rowRect.y + 2),
                          static_cast<int16_t>(rowRect.width / 2), static_cast<int16_t>(bodyLine)},
                value, styleFor(fui::FONT_SLOT_BODY, fui::Color::Black, fui::TextAlign::Right));
    target.fill(fui::makeRect(rowRect.x, rowRect.bottom() - 1, rowRect.width, 1),
                fui::Paint::dither(fui::Color::LightGray));
    y += 48;
  };

  char value[96];
  rs::formatDuration(book->totalSeconds, value, sizeof(value));
  drawRow("Total time", value);
  formatSessions(book->sessionCount, value, sizeof(value));
  drawRow("Sessions", value);
  rs::formatDate(book->firstDay, value, sizeof(value));
  drawRow("First read", value);
  rs::formatDate(book->lastDay, value, sizeof(value));
  drawRow("Last read", value);
  rs::formatProgress(book->lastTo, value, sizeof(value));
  drawRow("Last progress", value);

  if (book->reached100) {
    const fui::TextStyle badgeStyle = styleFor(fui::FONT_SLOT_BODY, fui::Color::White, fui::TextAlign::Center);
    int badgeWidth = target.measureText(fui::FONT_SLOT_BODY, "REACHED 100%", badgeStyle).width + 32;
    if (badgeWidth > content.width) badgeWidth = content.width;
    const fui::Rect badge{content.x, static_cast<int16_t>(y + 4), static_cast<int16_t>(badgeWidth), 40};
    target.fill(badge, fui::Paint::solid(fui::Color::Black), 6);
    target.text(fui::Rect{badge.x, static_cast<int16_t>(badge.y + (badge.height - bodyLine) / 2), badge.width,
                          static_cast<int16_t>(bodyLine)},
                "REACHED 100%", badgeStyle);
  }
}

void ReadingStatsApp::renderDays(fui::DrawTarget& target, const fui::Rect& content, fui::Frame<24>& frame) {
  const uint32_t count = stats_.dayCount();
  if (count == 0) {
    drawEmpty(target, content, "No reading days yet", "Sessions are recorded after active reading.");
    daysVisibleRows_ = 1;
    return;
  }
  if (selectedDay_ < 0) selectedDay_ = 0;
  if (selectedDay_ >= static_cast<int>(count)) selectedDay_ = static_cast<int>(count) - 1;
  daysVisibleRows_ = visibleRowsFor(content, kDayRowHeight, kDayRowGap);
  const int totalRows = static_cast<int>(count) + (summary_.dayOverflow ? 1 : 0);
  const int maxTop = totalRows > daysVisibleRows_ ? totalRows - daysVisibleRows_ : 0;
  if (selectedDay_ < dayTop_) dayTop_ = selectedDay_;
  if (selectedDay_ >= dayTop_ + daysVisibleRows_) dayTop_ = selectedDay_ - daysVisibleRows_ + 1;
  if (dayTop_ > maxTop) dayTop_ = maxTop;
  if (dayTop_ < 0) dayTop_ = 0;

  const int listWidth = content.width - 8;
  const int bodyLine = target.lineHeight(fui::FONT_SLOT_BODY);
  const int smallLine = target.lineHeight(fui::FONT_SLOT_SMALL);
  for (int row = 0; row < daysVisibleRows_; ++row) {
    const int index = dayTop_ + row;
    if (index >= totalRows) break;
    const fui::Rect rect{content.x, static_cast<int16_t>(content.y + row * (kDayRowHeight + kDayRowGap)),
                         static_cast<int16_t>(listWidth), static_cast<int16_t>(kDayRowHeight)};
    const bool overflowRow = index >= static_cast<int>(count);
    if (overflowRow) {
      char sessions[40];
      char duration[24];
      char line[96];
      formatSessions(summary_.olderDaySessions, sessions, sizeof(sessions));
      rs::formatDuration(summary_.olderDaySeconds, duration, sizeof(duration));
      std::snprintf(line, sizeof(line), "Older days (%s, %s)", sessions, duration);
      target.fill(rect, fui::Paint::dither(fui::Color::LightGray), 4);
      target.stroke(rect, fui::Paint::solid(fui::Color::Black), 1, 4);
      drawClipped(target,
                  fui::Rect{static_cast<int16_t>(rect.x + 10), static_cast<int16_t>(rect.y + 8),
                            static_cast<int16_t>(rect.width - 20), static_cast<int16_t>(bodyLine)},
                  line, styleFor(fui::FONT_SLOT_BODY, fui::Color::Black));
      continue;
    }
    const rs::DayStats* day = stats_.dayNewest(static_cast<uint32_t>(index));
    if (day == nullptr) continue;
    const bool selected = index == selectedDay_;
    const fui::Color ink = selected ? fui::Color::White : fui::Color::Black;
    target.fill(rect, fui::Paint::solid(selected ? fui::Color::Black : fui::Color::White), 4);
    if (!selected) target.stroke(rect, fui::Paint::solid(fui::Color::Black), 1, 4);
    frame.hit(rect, ActionDayRow, static_cast<int16_t>(index));

    char date[16];
    rs::formatDate(day->day, date, sizeof(date));
    const fui::TextStyle bodyStyle = styleFor(fui::FONT_SLOT_BODY, ink);
    const int pad = 10;
    target.text(fui::Rect{static_cast<int16_t>(rect.x + pad), static_cast<int16_t>(rect.y + 2),
                          static_cast<int16_t>(rect.width - 2 * pad), static_cast<int16_t>(bodyLine)},
                date, bodyStyle);
    char duration[24];
    rs::formatDuration(day->totalSeconds, duration, sizeof(duration));
    const int durationWidth = target.measureText(fui::FONT_SLOT_BODY, duration, bodyStyle).width;
    target.text(fui::Rect{static_cast<int16_t>(rect.right() - pad - durationWidth), static_cast<int16_t>(rect.y + 2),
                          static_cast<int16_t>(durationWidth), static_cast<int16_t>(bodyLine)},
                duration, bodyStyle);
    char sessions[32];
    formatSessions(day->sessionCount, sessions, sizeof(sessions));
    target.text(fui::Rect{static_cast<int16_t>(rect.x + pad), static_cast<int16_t>(rect.y + 2 + bodyLine),
                          static_cast<int16_t>(rect.width - 2 * pad), static_cast<int16_t>(smallLine)},
                sessions, styleFor(fui::FONT_SLOT_SMALL, ink));
  }
  drawScrollbar(target, content, dayTop_, daysVisibleRows_, totalRows, kDayRowHeight, kDayRowGap);
}

void ReadingStatsApp::handleInput(const cpapp::InputState& input) {
  if (phase_ != Phase::Normal) {
    if (input.wasReleased(CP_BUTTON_BACK)) cp_request_exit(0);
    return;
  }
  handleNormalInput(input);
}

void ReadingStatsApp::handleNormalInput(const cpapp::InputState& input) {
  if (input.wasReleased(CP_BUTTON_BACK)) {
    if (detailOpen_) {
      closeDetail();
    } else {
      cp_request_exit(0);
    }
    return;
  }

  if (input.wasPressed(CP_BUTTON_LEFT)) {
    switchTab(static_cast<int>(tab_) - 1);
    return;
  }
  if (input.wasPressed(CP_BUTTON_RIGHT)) {
    switchTab(static_cast<int>(tab_) + 1);
    return;
  }
  if (!detailOpen_) {
    if (input.swipeDir == CP_SWIPE_LEFT) {
      switchTab(static_cast<int>(tab_) + 1);
      return;
    }
    if (input.swipeDir == CP_SWIPE_RIGHT) {
      switchTab(static_cast<int>(tab_) - 1);
      return;
    }
  }

  if (!detailOpen_) {
    if (input.wasPressed(CP_BUTTON_UP)) {
      moveSelection(-1);
      return;
    }
    if (input.wasPressed(CP_BUTTON_DOWN)) {
      moveSelection(1);
      return;
    }
    if (input.wasPressed(CP_BUTTON_PAGE_BACK)) {
      const int page = tab_ == Tab::Books ? booksVisibleRows_ : daysVisibleRows_;
      moveSelection(-page);
      return;
    }
    if (input.wasPressed(CP_BUTTON_PAGE_FORWARD)) {
      const int page = tab_ == Tab::Books ? booksVisibleRows_ : daysVisibleRows_;
      moveSelection(page);
      return;
    }
    if (input.wasPressed(CP_BUTTON_CONFIRM) && tab_ == Tab::Books) {
      openSelectedBook();
      return;
    }
  }

  if (!input.wasTapped() || !interactionsReady_) return;
  fui::InputSnapshot tap;
  tap.touchReleased = true;
  tap.touchX = static_cast<int16_t>(input.touchX);
  tap.touchY = static_cast<int16_t>(input.touchY);
  const fui::ActionEvent event = interactions_.route(tap);
  if (event.action == ActionTab) {
    switchTab(event.value);
  } else if (event.action == ActionBookRow && !detailOpen_ && tab_ == Tab::Books) {
    if (event.value >= 0 && event.value < static_cast<int>(stats_.bookCount())) {
      if (selectedBook_ != event.value) {
        selectedBook_ = event.value;
        requestUpdate();
      }
      openSelectedBook();
    }
  } else if (event.action == ActionDayRow && !detailOpen_ && tab_ == Tab::Days) {
    if (event.value >= 0 && event.value < static_cast<int>(stats_.dayCount()) && selectedDay_ != event.value) {
      selectedDay_ = event.value;
      requestUpdate();
    }
  }
}

void ReadingStatsApp::switchTab(const int nextTab) {
  int wrapped = nextTab % 3;
  if (wrapped < 0) wrapped += 3;
  if (detailOpen_ || static_cast<int>(tab_) != wrapped) {
    detailOpen_ = false;
    tab_ = static_cast<Tab>(wrapped);
    fullRefreshPending_ = true;
    requestUpdate();
  }
}

void ReadingStatsApp::moveSelection(const int delta) {
  if (detailOpen_) return;
  if (tab_ == Tab::Books) {
    const int count = static_cast<int>(stats_.bookCount());
    if (count <= 0) return;
    int next = selectedBook_ + delta;
    if (next < 0) next = 0;
    if (next >= count) next = count - 1;
    if (next != selectedBook_) {
      selectedBook_ = next;
      requestUpdate();
    }
  } else if (tab_ == Tab::Days) {
    const int count = static_cast<int>(stats_.dayCount());
    if (count <= 0) return;
    int next = selectedDay_ + delta;
    if (next < 0) next = 0;
    if (next >= count) next = count - 1;
    if (next != selectedDay_) {
      selectedDay_ = next;
      requestUpdate();
    }
  }
}

void ReadingStatsApp::openSelectedBook() {
  if (tab_ != Tab::Books || stats_.bookCount() == 0) return;
  if (selectedBook_ < 0 || selectedBook_ >= static_cast<int>(stats_.bookCount())) return;
  detailOpen_ = true;
  fullRefreshPending_ = true;
  requestUpdate();
}

void ReadingStatsApp::closeDetail() {
  if (!detailOpen_) return;
  detailOpen_ = false;
  fullRefreshPending_ = true;
  requestUpdate();
}

extern "C" int cp_app_entry(void) {
  uint8_t* framebuffer = cp_framebuffer();
  const int width = cp_framebuffer_width();
  const int height = cp_framebuffer_height();
  const int stride = cp_framebuffer_stride();
  if (framebuffer == nullptr || width <= 0 || height <= 0 || stride <= 0) {
    cp_request_exit(1);
    return 1;
  }

  fui::DisplayTarget displayTarget(framebuffer, static_cast<int16_t>(width), static_cast<int16_t>(height),
                                   static_cast<int16_t>(stride));
  displayTarget.setFont(fui::FONT_SLOT_SMALL, toybox::fonts::kToybox10);
  displayTarget.setFont(fui::FONT_SLOT_BODY, toybox::fonts::kToybox20);
  displayTarget.setFont(fui::FONT_SLOT_TITLE, toybox::fonts::kToybox30);
  toybox::verifyCutMetrics(toybox::fonts::kToybox10, toybox::kTileCut, "toybox_10");
  toybox::verifyCutMetrics(toybox::fonts::kToybox20, toybox::kUiCut, "toybox_20");
  toybox::verifyCutMetrics(toybox::fonts::kToybox30, toybox::kDisplayCut, "toybox_30");

  ReadingStatsApp* app = new (std::nothrow) ReadingStatsApp(displayTarget);
  if (app == nullptr) {
    cpapp::logError("READINGSTATS", "Out of memory starting Reading Stats");
    cp_request_exit(1);
    return 1;
  }
  const int result = app->run();
  delete app;
  return result;
}
