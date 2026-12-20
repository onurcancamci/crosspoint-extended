#pragma once

// Portable parsing and aggregation for the Reading Stats SD-card app.
//
// This file has no cp_* host calls and is host-testable. The app supplies a
// small allocator and a chunk reader; the core keeps all aggregate tables in
// PSRAM (or whatever the allocator returns), parses the append-only
// /.crosspoint/reading_sessions.jsonl stream in one pass and exposes bounded
// query/format helpers.

#include <cstddef>
#include <cstdint>

namespace readingstats {

constexpr uint32_t kMaxBooks = 256;
constexpr uint32_t kMaxDays = 1024;
constexpr uint32_t kMaxBookKeyBytes = 255;
constexpr uint32_t kMaxTitleBytes = 95;
constexpr uint32_t kMaxDocBytes = 63;
constexpr uint32_t kMaxPathBytes = 255;
constexpr uint32_t kLineBufferBytes = 1024;
constexpr uint32_t kReadBufferBytes = 512;
constexpr int kMaxSkipDepth = 8;

constexpr char kLogPath[] = "/.crosspoint/reading_sessions.jsonl";
constexpr char kUnknownBookKey[] = "Unknown book";
constexpr char kUnknownBookTitle[] = "Unknown book";

// One parsed JSONL record. The parser truncates doc/path/title to the fixed
// field capacities below (title 95 bytes, path 255 bytes) while still
// validating the whole JSON string.
struct Session {
  int64_t start;
  uint32_t secs;
  int32_t tz;
  uint16_t from;
  uint16_t to;
  bool hasClk;
  char doc[kMaxDocBytes + 1];
  char title[kMaxTitleBytes + 1];
  char path[kMaxPathBytes + 1];
};

enum class BookKeySource : uint8_t { Unknown = 0, Path = 1, Doc = 2, Title = 3 };

struct BookStats {
  char key[kMaxBookKeyBytes + 1];
  // Latest non-empty title, or the final fallback after finalize(): filename
  // portion of path, doc, or "Unknown book".
  char title[kMaxTitleBytes + 1];
  BookKeySource keySource;
  bool reached100;
  uint64_t totalSeconds;
  uint64_t sessionCount;
  int64_t firstStart;
  int64_t lastStart;
  int64_t firstDay;
  int64_t lastDay;
  uint16_t lastTo;
  int64_t newestStart;
  uint64_t newestOrder;
};

struct DayStats {
  int64_t day;  // local calendar day, days since 1970-01-01
  uint64_t totalSeconds;
  uint64_t sessionCount;
};

struct Summary {
  uint64_t totalSeconds;
  uint64_t sessionCount;
  uint64_t booksCount;
  uint64_t activeDays;
  int64_t firstStart;
  int64_t lastStart;
  bool hasSessions;
  int64_t latestDay;
  int64_t latestSessionDay;
  char lastReadBookTitle[kMaxTitleBytes + 1];
  bool bookOverflow;
  uint64_t otherBookSeconds;
  uint64_t otherBookSessions;
  bool dayOverflow;
  uint64_t olderDaySeconds;
  uint64_t olderDaySessions;
};

struct Allocator {
  void* (*alloc)(size_t bytes, void* user) = nullptr;
  void (*free)(void* pointer, void* user) = nullptr;
  void* user = nullptr;
};

// Reader callback contract: return >0 bytes read, 0 at EOF, <0 on read error.
struct ChunkReader {
  int32_t (*read)(void* context, void* buffer, uint32_t capacity) = nullptr;
  bool (*shouldAbort)(void* context) = nullptr;
  void* context = nullptr;
};

enum class LoadStatus : uint8_t {
  Complete = 0,
  Cancelled = 1,
  ReadError = 2,
  NotInitialized = 3,
};

// Host-independent date/format helpers. `day` is floor-divided days since
// 1970-01-01 in the session's local time (start + tz * 60).
int64_t localDayForSession(int64_t start, int32_t tzMinutes);
int64_t floorDiv(int64_t value, int64_t divisor);
void civilDate(int64_t day, int64_t* year, uint8_t* month, uint8_t* dayOfMonth);
void formatDate(int64_t day, char* out, size_t capacity);
void formatDuration(uint64_t seconds, char* out, size_t capacity);
void formatProgress(uint16_t basisPoints, char* out, size_t capacity);

// Parse one complete JSON object line into `out` (line may include surrounding
// whitespace and a trailing CR; a trailing newline is tolerated too). Returns
// false for malformed JSON or missing/invalid required fields (start/secs).
bool parseSessionLine(const char* line, size_t length, Session* out);

// Clamp tz/from/to and enforce the minimum required fields. Returns false if
// start <= 0 or secs == 0.
bool normalizeSession(Session* session);

// Streaming parser + bounded aggregate tables. Allocations are made through
// the supplied allocator in begin(); end() releases them. Stack use is small:
// the aggregate tables and parser scratch live in the allocated block.
class Aggregator {
 public:
  Aggregator() = default;
  ~Aggregator() = default;
  Aggregator(const Aggregator&) = delete;
  Aggregator& operator=(const Aggregator&) = delete;

  bool begin(const Allocator& allocator);
  bool begin(void* (*alloc)(size_t bytes, void* user), void (*free)(void* pointer, void* user), void* user);
  void end();
  bool initialized() const { return initialized_; }
  bool outOfMemory() const { return outOfMemory_; }

  // Parses one already-delimited line. Malformed lines increment the skipped
  // counters and return false. This path does not require a trailing newline.
  bool consumeLine(const char* line, size_t length);

  // Aggregates an already parsed session. Returns false only for an invalid
  // start/secs (normalization is applied to a local copy before use).
  bool addSession(const Session& session);

  // Chunk stream. Newline-terminated lines are parsed as they complete; an
  // overlong line is skipped up to the next newline; a final fragment without
  // a newline is discarded by finishInput().
  void feed(const char* bytes, size_t length);
  void finishInput();

  // Reads chunks through reader and feeds them. Stops cleanly (drops any
  // partial line, closes nothing - the callback/app owns the file) when
  // shouldAbort fires or on cancellation/error. Calls finishInput() before
  // returning on every path once initialized.
  LoadStatus loadFromReader(const ChunkReader& reader, uint32_t* bytesRead = nullptr);

  // Sorts books deterministically and fills in title fallbacks. Safe to call
  // repeatedly; loadFromReader()/finishInput() calls it automatically.
  void finalize();

  void snapshot(Summary* out) const;

  uint32_t bookCount() const;
  const BookStats* bookAt(uint32_t index) const;

  // Retained day list, sorted oldest-first by dayAt(); dayNewest(0) is the
  // newest date.
  uint32_t dayCount() const;
  const DayStats* dayAt(uint32_t indexOldestFirst) const;
  const DayStats* dayNewest(uint32_t indexNewestFirst) const;
  uint64_t secondsOnDay(int64_t day) const;

  uint64_t latestStreak() const;
  bool latestStreakTruncated() const;
  uint64_t longestStreak() const;

  void resolveBookTitle(const BookStats& book, char* out, size_t capacity) const;

  uint32_t malformedLines() const { return malformedLines_; }
  uint32_t overlongLines() const { return overlongLines_; }
  uint32_t partialLines() const { return partialLines_; }
  uint32_t emptyLines() const { return emptyLines_; }

 private:
  struct Impl;
  Impl* impl_ = nullptr;
  Allocator allocator_{};
  char* line_ = nullptr;
  uint8_t* read_ = nullptr;
  uint32_t lineLength_ = 0;
  bool discardingLine_ = false;
  bool initialized_ = false;
  bool outOfMemory_ = false;
  uint32_t malformedLines_ = 0;
  uint32_t overlongLines_ = 0;
  uint32_t partialLines_ = 0;
  uint32_t emptyLines_ = 0;
};

}  // namespace readingstats
