#include <gtest/gtest.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "ReadingStatsCore.h"

namespace rs = readingstats;

namespace {

struct MockAllocator {
  int allocCalls = 0;
  int freeCalls = 0;
  int failAt = -1;  // 1-based allocation call to fail, -1 never
  bool failAll = false;
  void* lastAlloc = nullptr;

  static void* alloc(size_t bytes, void* user) {
    auto* self = static_cast<MockAllocator*>(user);
    ++self->allocCalls;
    if (self->failAll) return nullptr;
    if (self->failAt > 0 && self->allocCalls == self->failAt) return nullptr;
    void* p = std::malloc(bytes == 0 ? 1 : bytes);
    if (p != nullptr) self->lastAlloc = p;
    return p;
  }
  static void free(void* p, void* user) {
    auto* self = static_cast<MockAllocator*>(user);
    ++self->freeCalls;
    std::free(p);
  }
};

bool beginWith(rs::Aggregator& agg, MockAllocator& mock) {
  rs::Allocator allocator;
  allocator.alloc = &MockAllocator::alloc;
  allocator.free = &MockAllocator::free;
  allocator.user = &mock;
  return agg.begin(allocator);
}

std::string lineFor(int64_t start, uint32_t secs, int tz = 0, int from = 0, int to = 0,
                    const char* path = "/books/a.epub", const char* title = "Book A",
                    const char* doc = "0123456789abcdef0123456789abcdef") {
  char buffer[512];
  std::snprintf(buffer, sizeof(buffer),
                "{\"doc\":\"%s\",\"start\":%lld,\"secs\":%u,\"tz\":%d,\"from\":%d,\"to\":%d,"
                "\"title\":\"%s\",\"path\":\"%s\"}",
                doc, static_cast<long long>(start), secs, tz, from, to, title, path);
  return buffer;
}

void feedString(rs::Aggregator& agg, const std::string& text) {
  agg.feed(text.data(), text.size());
  agg.finishInput();
}

rs::Session parseOk(const std::string& line) {
  rs::Session session{};
  const bool ok = rs::parseSessionLine(line.data(), line.size(), &session);
  EXPECT_TRUE(ok) << line;
  return session;
}

bool parseFails(const std::string& line) {
  rs::Session session{};
  return !rs::parseSessionLine(line.data(), line.size(), &session);
}

struct MockReader {
  std::string data;
  size_t offset = 0;
  size_t abortAt = std::string::npos;
  uint32_t chunk = 17;
  bool cancelled = false;

  static int32_t read(void* context, void* buffer, uint32_t capacity) {
    auto* self = static_cast<MockReader*>(context);
    if (self->cancelled) return -1;
    if (self->offset >= self->data.size()) return 0;
    size_t n = self->data.size() - self->offset;
    if (n > capacity) n = capacity;
    if (n > self->chunk) n = self->chunk;
    if (self->abortAt != std::string::npos && self->offset >= self->abortAt) {
      self->cancelled = true;
      return -1;
    }
    std::memcpy(buffer, self->data.data() + self->offset, n);
    self->offset += n;
    return static_cast<int32_t>(n);
  }
  static bool abort(void* context) {
    auto* self = static_cast<MockReader*>(context);
    if (self->abortAt != std::string::npos && self->offset >= self->abortAt) self->cancelled = true;
    return self->cancelled;
  }
};

// ---------------------------------------------------------------------------
// Parser
// ---------------------------------------------------------------------------

TEST(ReadingStatsTest, ParserRejectsEmptyAndMalformedInput) {
  EXPECT_TRUE(parseFails(""));
  EXPECT_TRUE(parseFails("   \t\r\n"));
  EXPECT_TRUE(parseFails("[]"));
  EXPECT_TRUE(parseFails("{\"start\":100,\"secs\":10"));
  EXPECT_TRUE(parseFails("{\"start\":100,\"secs\":10,}"));
  EXPECT_TRUE(parseFails("{\"start\":100,\"secs\":10} junk"));
  EXPECT_TRUE(parseFails("{\"start\":100,\"secs\":10,\"x\":tru}"));
  EXPECT_TRUE(parseFails("{\"start\":100,\"secs\":10,\"title\":\"bad\\q\"}"));
  EXPECT_TRUE(parseFails("{\"start\":100,\"secs\":10,\"title\":\"line\nbreak\"}"));
}

TEST(ReadingStatsTest, ParserAcceptsWhitespaceAndUnknownNestedFields) {
  const std::string line =
      "  { \"start\" : 1700000000 , \"secs\" : 35 , \"tz\" : 60 , \"from\" : 100 , \"to\" : 250 ,"
      " \"title\" : \"Dune\" , \"path\" : \"/books/dune.epub\" , \"future\" : {\"a\":[1,2,{\"b\":true}],"
      " \"n\":null}, \"clk\" : 1 }  \r\n";
  rs::Session s = parseOk(line);
  EXPECT_EQ(s.start, 1700000000);
  EXPECT_EQ(s.secs, 35u);
  EXPECT_EQ(s.tz, 60);
  EXPECT_EQ(s.from, 100);
  EXPECT_EQ(s.to, 250);
  EXPECT_STREQ(s.title, "Dune");
  EXPECT_STREQ(s.path, "/books/dune.epub");
  EXPECT_TRUE(s.hasClk);
  EXPECT_TRUE(parseFails("{\"start\":1,\"secs\":1,\"deep\":{{{{{{{{{{1}}}}}}}}}}}"));
}

TEST(ReadingStatsTest, ParserRequiresPositiveStartAndSecsAndEnforcesBounds) {
  EXPECT_TRUE(parseFails("{\"start\":100}"));
  EXPECT_TRUE(parseFails("{\"secs\":10}"));
  EXPECT_TRUE(parseFails("{\"start\":0,\"secs\":10}"));
  EXPECT_TRUE(parseFails("{\"start\":-5,\"secs\":10}"));
  EXPECT_TRUE(parseFails("{\"start\":100,\"secs\":0}"));
  EXPECT_TRUE(parseFails("{\"start\":100,\"secs\":-1}"));
  EXPECT_TRUE(parseFails("{\"start\":100,\"secs\":4294967296}"));
  EXPECT_TRUE(parseFails("{\"start\":100,\"secs\":10.5}"));
  EXPECT_TRUE(parseFails("{\"start\":99999999999999999999999,\"secs\":10}"));
  EXPECT_TRUE(parseFails("{\"start\":\"100\",\"secs\":10}"));
  const rs::Session s = parseOk("{\"start\":100,\"secs\":4294967295}");
  EXPECT_EQ(s.secs, 4294967295u);
}

TEST(ReadingStatsTest, ParserDefaultsAndClampsOptionalFields) {
  rs::Session s = parseOk("{\"start\":100,\"secs\":10}");
  EXPECT_EQ(s.tz, 0);
  EXPECT_EQ(s.from, 0);
  EXPECT_EQ(s.to, 0);
  s = parseOk("{\"start\":100,\"secs\":10,\"tz\":9999,\"from\":-50,\"to\":20000}");
  EXPECT_EQ(s.tz, 840);
  EXPECT_EQ(s.from, 0);
  EXPECT_EQ(s.to, 10000);
  s = parseOk("{\"start\":100,\"secs\":10,\"tz\":-9999,\"from\":\"bad\",\"to\":\"bad\"}");
  EXPECT_EQ(s.tz, -720);
  EXPECT_EQ(s.from, 0);
  EXPECT_EQ(s.to, 0);
  s = parseOk("{\"start\":100,\"secs\":10,\"tz\":\"60\",\"from\":12000,\"to\":-1}");
  EXPECT_EQ(s.tz, 0);
  EXPECT_EQ(s.from, 10000);
  EXPECT_EQ(s.to, 0);
}

TEST(ReadingStatsTest, ParserDecodesStringEscapesAndSurrogatePairs) {
  const std::string line =
      "{\"start\":100,\"secs\":10,\"title\":\"Caf\\u00e9 \\ud83d\\udcd6 \\\"Q\\\" \\\\ \\/ line\","
      "\"path\":\"/books/caf\\u00e9.epub\"}";
  const rs::Session s = parseOk(line);
  EXPECT_STREQ(s.title, "Caf\xC3\xA9 \xF0\x9F\x93\x96 \"Q\" \\ / line");
  EXPECT_STREQ(s.path, "/books/caf\xC3\xA9.epub");
  EXPECT_TRUE(parseFails("{\"start\":1,\"secs\":1,\"title\":\"\\ud83d\"}"));
  EXPECT_TRUE(parseFails("{\"start\":1,\"secs\":1,\"title\":\"\\udcd6\"}"));
}

TEST(ReadingStatsTest, ParserTruncatesLongTitleAndPathWithoutSplittingUtf8) {
  std::string longTitle(200, 'T');
  std::string longPath = "/" + std::string(300, 'p') + ".epub";
  const std::string line = "{\"start\":100,\"secs\":10,\"title\":\"" + longTitle + "\",\"path\":\"" + longPath + "\"}";
  const rs::Session s = parseOk(line);
  EXPECT_EQ(std::strlen(s.title), rs::kMaxTitleBytes);
  EXPECT_EQ(std::strlen(s.path), rs::kMaxPathBytes);

  // A multibyte codepoint that would straddle the boundary is not split.
  std::string utf8 = std::string(rs::kMaxTitleBytes - 1, 'a') +
                     "\xC3\xA9"  // 2-byte e-acute, only room for 1 byte
                     "tail";
  const std::string line2 =
      "{\"start\":100,\"secs\":10,\"title\":\"" + std::string(rs::kMaxTitleBytes - 1, 'a') + "\\u00e9\"}";
  const rs::Session s2 = parseOk(line2);
  EXPECT_EQ(std::strlen(s2.title), rs::kMaxTitleBytes - 1);
  (void)utf8;
}

TEST(ReadingStatsTest, StreamSkipsOverlongLinesAndIgnoresUnfinishedTail) {
  MockAllocator mock;
  rs::Aggregator agg;
  ASSERT_TRUE(beginWith(agg, mock));

  std::string input;
  input += lineFor(1000, 20, 0, 0, 100, "/books/a.epub", "A");
  input += "\r\n";
  input += "{\"start\":1000,\"secs\":20,\"title\":\"" + std::string(1100, 'x') + "\"}\n";
  input += lineFor(2000, 30, 0, 0, 100, "/books/a.epub", "A");
  input += "\n";
  input += "{\"start\":3000,\"secs\":40,\"title\":\"partial";
  agg.feed(input.data(), input.size());
  agg.finishInput();

  EXPECT_EQ(agg.malformedLines(), 0u);
  EXPECT_EQ(agg.overlongLines(), 1u);
  EXPECT_EQ(agg.partialLines(), 1u);
  rs::Summary summary{};
  agg.snapshot(&summary);
  EXPECT_EQ(summary.sessionCount, 2u);
  EXPECT_EQ(summary.totalSeconds, 50u);
  agg.end();
}

TEST(ReadingStatsTest, BookFallbackKeysAndDisplayTitles) {
  MockAllocator mock;
  rs::Aggregator agg;
  ASSERT_TRUE(beginWith(agg, mock));
  const std::string input =
      "{\"doc\":\"doc-a\",\"start\":100,\"secs\":10,\"title\":\"\",\"path\":\"\"}\n"
      "{\"start\":200,\"secs\":20,\"title\":\"TitleOnly\"}\n"
      "{\"start\":300,\"secs\":30}\n"
      "{\"doc\":\"doc-b\",\"start\":400,\"secs\":40,\"path\":\"/dir/File.epub\",\"title\":\"\"}\n";
  feedString(agg, input);
  ASSERT_EQ(agg.bookCount(), 4u);
  const rs::BookStats* byKey[4] = {};
  for (uint32_t i = 0; i < agg.bookCount(); ++i) byKey[i] = agg.bookAt(i);

  bool sawDoc = false;
  bool sawTitle = false;
  bool sawUnknown = false;
  bool sawFilename = false;
  for (uint32_t i = 0; i < 4; ++i) {
    const rs::BookStats* book = byKey[i];
    if (std::strcmp(book->key, "doc-a") == 0) {
      sawDoc = true;
      EXPECT_STREQ(book->title, "doc-a");
    } else if (std::strcmp(book->key, "TitleOnly") == 0) {
      sawTitle = true;
      EXPECT_STREQ(book->title, "TitleOnly");
    } else if (std::strcmp(book->key, rs::kUnknownBookKey) == 0) {
      sawUnknown = true;
      EXPECT_STREQ(book->title, "Unknown book");
    } else if (std::strcmp(book->key, "/dir/File.epub") == 0) {
      sawFilename = true;
      EXPECT_STREQ(book->title, "File.epub");
    }
  }
  EXPECT_TRUE(sawDoc);
  EXPECT_TRUE(sawTitle);
  EXPECT_TRUE(sawUnknown);
  EXPECT_TRUE(sawFilename);
  agg.end();
}

// ---------------------------------------------------------------------------
// Aggregation
// ---------------------------------------------------------------------------

TEST(ReadingStatsTest, AggregatesTotalsBooksAndNewestTitleAndProgress) {
  MockAllocator mock;
  rs::Aggregator agg;
  ASSERT_TRUE(beginWith(agg, mock));
  const std::string input = lineFor(500, 40, 0, 0, 3000, "/books/a.epub", "Old Title") + "\n" +
                            lineFor(100, 20, 0, 0, 1000, "/books/b.epub", "Book B") + "\n" +
                            lineFor(500, 11, 0, 0, 10000, "/books/a.epub", "New Title") + "\n" +
                            lineFor(500, 9, 0, 0, 4000, "/books/a.epub", "") + "\n";
  feedString(agg, input);
  agg.finalize();

  rs::Summary summary{};
  agg.snapshot(&summary);
  EXPECT_TRUE(summary.hasSessions);
  EXPECT_EQ(summary.totalSeconds, 80u);
  EXPECT_EQ(summary.sessionCount, 4u);
  EXPECT_EQ(summary.booksCount, 2u);
  EXPECT_EQ(summary.activeDays, 1u);
  EXPECT_EQ(summary.firstStart, 100);
  EXPECT_EQ(summary.lastStart, 500);
  EXPECT_STREQ(summary.lastReadBookTitle, "New Title");

  ASSERT_EQ(agg.bookCount(), 2u);
  const rs::BookStats* a = agg.bookAt(0);
  ASSERT_NE(a, nullptr);
  EXPECT_STREQ(a->key, "/books/a.epub");
  EXPECT_STREQ(a->title, "New Title");
  EXPECT_EQ(a->totalSeconds, 60u);
  EXPECT_EQ(a->sessionCount, 3u);
  EXPECT_EQ(a->firstStart, 500);
  EXPECT_EQ(a->lastStart, 500);
  EXPECT_EQ(a->lastTo, 4000);
  EXPECT_TRUE(a->reached100);

  const rs::BookStats* b = agg.bookAt(1);
  ASSERT_NE(b, nullptr);
  EXPECT_STREQ(b->key, "/books/b.epub");
  EXPECT_STREQ(b->title, "Book B");
  EXPECT_EQ(b->lastTo, 1000);
  EXPECT_FALSE(b->reached100);
  agg.end();
}

TEST(ReadingStatsTest, SortsBooksBySecondsThenTitleThenKey) {
  MockAllocator mock;
  rs::Aggregator agg;
  ASSERT_TRUE(beginWith(agg, mock));
  const std::string input = lineFor(100, 10, 0, 0, 10, "/z", "Same") + "\n" + lineFor(100, 10, 0, 0, 10, "/a", "Same") +
                            "\n" + lineFor(100, 30, 0, 0, 10, "/b", "Beta") + "\n" +
                            lineFor(100, 30, 0, 0, 10, "/c", "Alpha") + "\n";
  feedString(agg, input);
  ASSERT_EQ(agg.bookCount(), 4u);
  EXPECT_STREQ(agg.bookAt(0)->title, "Alpha");
  EXPECT_STREQ(agg.bookAt(1)->title, "Beta");
  EXPECT_STREQ(agg.bookAt(2)->key, "/a");
  EXPECT_STREQ(agg.bookAt(3)->key, "/z");
  agg.end();
}

TEST(ReadingStatsTest, TimezoneLocalDatesHonorEachSessionAndMidnightRollover) {
  EXPECT_EQ(rs::localDayForSession(1800, -60), -1);
  char text[32];
  rs::formatDate(rs::localDayForSession(1800, -60), text, sizeof(text));
  EXPECT_STREQ(text, "1969-12-31");

  const int64_t jan1_2024 = 1704067200;  // 2024-01-01 00:00:00 UTC
  rs::formatDate(rs::localDayForSession(jan1_2024, 0), text, sizeof(text));
  EXPECT_STREQ(text, "2024-01-01");
  rs::formatDate(rs::localDayForSession(jan1_2024, 840), text, sizeof(text));
  EXPECT_STREQ(text, "2024-01-01");
  rs::formatDate(rs::localDayForSession(jan1_2024, -720), text, sizeof(text));
  EXPECT_STREQ(text, "2023-12-31");
  // 23:30 UTC + 60 minutes crosses local midnight.
  rs::formatDate(rs::localDayForSession(jan1_2024 + 23 * 3600 + 1800, 60), text, sizeof(text));
  EXPECT_STREQ(text, "2024-01-02");
  // 2024-02-29 00:00 UTC (leap year).
  const int64_t feb29_2024 = 1709164800;
  rs::formatDate(rs::localDayForSession(feb29_2024, 0), text, sizeof(text));
  EXPECT_STREQ(text, "2024-02-29");
  // 2023 is not a leap year.
  const int64_t mar1_2023 = 1677628800;
  rs::formatDate(rs::localDayForSession(mar1_2023, 0), text, sizeof(text));
  EXPECT_STREQ(text, "2023-03-01");
}

TEST(ReadingStatsTest, StreaksAndChartZerosAcrossGaps) {
  MockAllocator mock;
  rs::Aggregator agg;
  ASSERT_TRUE(beginWith(agg, mock));
  const int64_t baseDay = rs::localDayForSession(1704067200, 0);  // 2024-01-01
  const int64_t base = baseDay * 86400;
  // Days 0,1,3,4,5 -> latest streak 3 (days 3-5), longest 3, 3-day gap at day 2.
  std::string input;
  input += lineFor(base + 100, 10, 0, 0, 0, "/a", "A") + "\n";
  input += lineFor(base + 86400 + 100, 20, 0, 0, 0, "/a", "A") + "\n";
  input += lineFor(base + 3 * 86400 + 100, 30, 0, 0, 0, "/a", "A") + "\n";
  input += lineFor(base + 4 * 86400 + 100, 40, 0, 0, 0, "/a", "A") + "\n";
  input += lineFor(base + 5 * 86400 + 100, 50, 0, 0, 0, "/a", "A") + "\n";
  feedString(agg, input);

  EXPECT_EQ(agg.latestStreak(), 3u);
  EXPECT_FALSE(agg.latestStreakTruncated());
  EXPECT_EQ(agg.longestStreak(), 3u);
  EXPECT_EQ(agg.secondsOnDay(baseDay + 2), 0u);
  EXPECT_EQ(agg.secondsOnDay(baseDay + 5), 50u);
  // Build the 14-day window ending at the latest reading day.
  const int64_t latest = rs::localDayForSession(base + 5 * 86400 + 100, 0);
  uint64_t windowTotal = 0;
  int nonZero = 0;
  for (int i = 13; i >= 0; --i) {
    const uint64_t seconds = agg.secondsOnDay(latest - i);
    windowTotal += seconds;
    if (seconds > 0) ++nonZero;
  }
  EXPECT_EQ(windowTotal, 150u);
  EXPECT_EQ(nonZero, 5);
  agg.end();
}

TEST(ReadingStatsTest, FormatsDurationsAndProgressWithoutFloats) {
  char out[32];
  rs::formatDuration(0, out, sizeof(out));
  EXPECT_STREQ(out, "<1m");
  rs::formatDuration(1, out, sizeof(out));
  EXPECT_STREQ(out, "<1m");
  rs::formatDuration(59, out, sizeof(out));
  EXPECT_STREQ(out, "<1m");
  rs::formatDuration(60, out, sizeof(out));
  EXPECT_STREQ(out, "1m");
  rs::formatDuration(180, out, sizeof(out));
  EXPECT_STREQ(out, "3m");
  rs::formatDuration(3599, out, sizeof(out));
  EXPECT_STREQ(out, "59m");
  rs::formatDuration(3600, out, sizeof(out));
  EXPECT_STREQ(out, "1h 00m");
  rs::formatDuration(43500, out, sizeof(out));
  EXPECT_STREQ(out, "12h 05m");

  rs::formatProgress(0, out, sizeof(out));
  EXPECT_STREQ(out, "0.0%");
  rs::formatProgress(9420, out, sizeof(out));
  EXPECT_STREQ(out, "94.2%");
  rs::formatProgress(10000, out, sizeof(out));
  EXPECT_STREQ(out, "100.0%");
  rs::formatProgress(20000, out, sizeof(out));
  EXPECT_STREQ(out, "100.0%");
}

TEST(ReadingStatsTest, BookOverflowKeepsRetainedBooksUpdating) {
  MockAllocator mock;
  rs::Aggregator agg;
  ASSERT_TRUE(beginWith(agg, mock));
  for (uint32_t i = 0; i < rs::kMaxBooks; ++i) {
    const std::string unique = lineFor(1000 + i, 10, 0, 0, 100, ("/books/book-" + std::to_string(i)).c_str(), "Book");
    agg.feed(unique.data(), unique.size());
    agg.feed("\n", 1);
  }
  agg.finishInput();
  ASSERT_EQ(agg.bookCount(), rs::kMaxBooks);

  const std::string overflow1 = lineFor(5000, 70, 0, 0, 0, "/books/overflow-1", "O1") + "\n";
  const std::string overflow2 = lineFor(5100, 30, 0, 0, 0, "/books/overflow-2", "O2") + "\n";
  const std::string retainedUpdate = lineFor(5200, 90, 0, 0, 10000, "/books/book-0", "Book0") + "\n";
  feedString(agg, overflow1 + overflow2 + retainedUpdate);

  rs::Summary summary{};
  agg.snapshot(&summary);
  EXPECT_EQ(agg.bookCount(), rs::kMaxBooks);
  EXPECT_TRUE(summary.bookOverflow);
  EXPECT_EQ(summary.otherBookSessions, 2u);
  EXPECT_EQ(summary.otherBookSeconds, 100u);
  EXPECT_EQ(summary.sessionCount, static_cast<uint64_t>(rs::kMaxBooks) + 3u);
  EXPECT_EQ(summary.totalSeconds, static_cast<uint64_t>(rs::kMaxBooks) * 10u + 100u + 90u);
  const rs::BookStats* zero = nullptr;
  for (uint32_t i = 0; i < agg.bookCount(); ++i) {
    if (std::strcmp(agg.bookAt(i)->key, "/books/book-0") == 0) zero = agg.bookAt(i);
  }
  ASSERT_NE(zero, nullptr);
  EXPECT_EQ(zero->totalSeconds, 100u);
  EXPECT_EQ(zero->lastTo, 10000);
  agg.end();
}

TEST(ReadingStatsTest, DayOverflowRetainsMostRecentWindowAndCountsTotals) {
  MockAllocator mock;
  rs::Aggregator agg;
  ASSERT_TRUE(beginWith(agg, mock));
  const int64_t baseDay = 100;
  std::string input;
  for (uint32_t i = 0; i < rs::kMaxDays; ++i) {
    input += lineFor((baseDay + i) * 86400 + 100, 10, 0, 0, 0, "/a", "A") + "\n";
  }
  feedString(agg, input);
  ASSERT_EQ(agg.dayCount(), rs::kMaxDays);

  // Older date goes directly to overflow.
  const std::string older = lineFor((baseDay - 50) * 86400 + 100, 7, 0, 0, 0, "/a", "A") + "\n";
  // Newer date evicts the oldest retained day (baseDay, 10s/1 session).
  const std::string newer = lineFor((baseDay + rs::kMaxDays) * 86400 + 100, 5, 0, 0, 0, "/a", "A") + "\n";
  feedString(agg, older + newer);

  rs::Summary summary{};
  agg.snapshot(&summary);
  EXPECT_EQ(agg.dayCount(), rs::kMaxDays);
  EXPECT_TRUE(summary.dayOverflow);
  EXPECT_EQ(summary.olderDaySeconds, 7u + 10u);
  EXPECT_EQ(summary.olderDaySessions, 2u);
  EXPECT_EQ(summary.activeDays, static_cast<uint64_t>(rs::kMaxDays) + 2u);
  EXPECT_EQ(agg.dayAt(0)->day, baseDay + 1);
  EXPECT_EQ(agg.dayNewest(0)->day, baseDay + rs::kMaxDays);
  EXPECT_EQ(agg.secondsOnDay(baseDay), 0u);
  EXPECT_EQ(agg.secondsOnDay(baseDay - 50), 0u);
  EXPECT_EQ(summary.totalSeconds, static_cast<uint64_t>(rs::kMaxDays) * 10u + 12u);
  agg.end();
}

TEST(ReadingStatsTest, ConsecutiveDayWindowMarksLatestStreakTruncated) {
  MockAllocator mock;
  rs::Aggregator agg;
  ASSERT_TRUE(beginWith(agg, mock));
  const int64_t baseDay = 200;
  std::string input;
  for (uint32_t i = 0; i < rs::kMaxDays + 5; ++i) {
    input += lineFor((baseDay + i) * 86400 + 10, 1, 0, 0, 0, "/a", "A") + "\n";
  }
  feedString(agg, input);
  EXPECT_EQ(agg.dayCount(), rs::kMaxDays);
  EXPECT_EQ(agg.latestStreak(), static_cast<uint64_t>(rs::kMaxDays));
  EXPECT_TRUE(agg.latestStreakTruncated());
  EXPECT_EQ(agg.longestStreak(), static_cast<uint64_t>(rs::kMaxDays));
  agg.end();
}

TEST(ReadingStatsTest, AllocationFailureReleasesPartialAllocationsAndReportsOutOfMemory) {
  for (int failAt = 1; failAt <= 3; ++failAt) {
    MockAllocator mock;
    mock.failAt = failAt;
    rs::Aggregator agg;
    EXPECT_FALSE(beginWith(agg, mock));
    EXPECT_TRUE(agg.outOfMemory());
    EXPECT_FALSE(agg.initialized());
    EXPECT_EQ(mock.allocCalls, failAt);
    EXPECT_EQ(mock.freeCalls, failAt - 1);
  }
  MockAllocator ok;
  rs::Aggregator agg;
  ASSERT_TRUE(beginWith(agg, ok));
  EXPECT_EQ(ok.allocCalls, 3);
  agg.end();
  EXPECT_EQ(ok.freeCalls, 3);
}

TEST(ReadingStatsTest, LoadingCancellationLeavesCleanStateWithoutPartialLine) {
  MockAllocator mock;
  rs::Aggregator agg;
  ASSERT_TRUE(beginWith(agg, mock));
  MockReader reader;
  const std::string first = lineFor(1000, 20, 0, 0, 100, "/books/a.epub", "A") + "\n";
  const std::string partial = "{\"start\":2000,\"secs\":30,\"title\":\"B\"";
  reader.data = first + partial;
  reader.offset = 0;
  reader.abortAt = first.size() + 5;
  const rs::ChunkReader chunk{&MockReader::read, &MockReader::abort, &reader};
  uint32_t bytesRead = 0;
  const rs::LoadStatus status = agg.loadFromReader(chunk, &bytesRead);
  EXPECT_EQ(status, rs::LoadStatus::Cancelled);
  EXPECT_EQ(agg.malformedLines(), 0u);
  EXPECT_EQ(agg.partialLines(), 1u);
  rs::Summary summary{};
  agg.snapshot(&summary);
  EXPECT_EQ(summary.sessionCount, 1u);
  EXPECT_EQ(summary.totalSeconds, 20u);
  agg.end();
}

TEST(ReadingStatsTest, LoadsMoreThanTenThousandSessionsWithFixedAllocations) {
  MockAllocator mock;
  rs::Aggregator agg;
  ASSERT_TRUE(beginWith(agg, mock));
  std::string data;
  data.reserve(12000 * 140);
  for (uint32_t i = 0; i < 12000; ++i) {
    const std::string path = "/books/book-" + std::to_string(i % 300) + ".epub";
    const int64_t start = 1700000000 + static_cast<int64_t>(i) * 60;
    data += lineFor(start, 10 + (i % 20), 0, 0, static_cast<int>(i % 10001), path.c_str(), "Book");
    data += "\n";
  }
  MockReader reader;
  reader.data = std::move(data);
  reader.offset = 0;
  reader.chunk = 512;
  const rs::ChunkReader chunks{&MockReader::read, nullptr, &reader};
  uint32_t bytesRead = 0;
  EXPECT_EQ(agg.loadFromReader(chunks, &bytesRead), rs::LoadStatus::Complete);
  EXPECT_EQ(bytesRead, reader.data.size());
  rs::Summary summary{};
  agg.snapshot(&summary);
  EXPECT_EQ(summary.sessionCount, 12000u);
  EXPECT_EQ(agg.bookCount(), rs::kMaxBooks);
  EXPECT_TRUE(summary.bookOverflow);
  EXPECT_LE(agg.dayCount(), rs::kMaxDays);
  EXPECT_EQ(mock.allocCalls, 3);
  agg.end();
  EXPECT_EQ(mock.freeCalls, 3);
}

}  // namespace
