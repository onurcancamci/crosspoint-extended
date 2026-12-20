#include "ReadingStatsCore.h"

#include <cstdio>
#include <cstring>

namespace readingstats {

namespace {

constexpr int64_t kSecondsPerDay = 86400;
constexpr uint64_t kMaxInt64Mag = 0x7fffffffffffffffULL;
constexpr uint64_t kMaxNegInt64Mag = 0x8000000000000000ULL;
constexpr uint64_t kMaxUint32 = 0xffffffffULL;

bool isDigit(const char c) { return c >= '0' && c <= '9'; }

bool isSpace(const char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

int hexValue(const char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

int32_t clampInt(const int64_t value, const int32_t low, const int32_t high) {
  if (value < low) return low;
  if (value > high) return high;
  return static_cast<int32_t>(value);
}

void copyBounded(char* dest, const size_t cap, const char* src) {
  if (dest == nullptr || cap == 0) return;
  if (src == nullptr) {
    dest[0] = '\0';
    return;
  }
  size_t n = 0;
  while (src[n] != '\0' && n + 1 < cap) ++n;
  // Never leave a partial UTF-8 sequence at the truncation edge.
  if (src[n] != '\0') {
    while (n > 0 && (static_cast<uint8_t>(src[n]) & 0xC0) == 0x80) --n;
  }
  if (n > 0) std::memcpy(dest, src, n);
  dest[n] = '\0';
}

char* emitChar(char* out, const size_t cap, size_t& stored, const char byte, bool& hasNul, bool& truncated) {
  if (byte == '\0') {
    hasNul = true;
    return out;
  }
  if (out != nullptr && cap > 1 && stored + 1 < cap && !hasNul) {
    out[stored++] = byte;
  } else if (!hasNul) {
    truncated = true;
  }
  return out;
}

// Decodes a JSON string at `pos` (which must point at the opening quote).
// When `out` is non-null, stores as much valid UTF-8 as fits in `cap` and
// always NUL-terminates. Validates the entire string even when output is
// truncated, so malformed escapes anywhere still reject the line.
bool parseString(const char* s, const size_t len, size_t& pos, char* out, const size_t cap, bool* truncatedOut,
                 bool* hasNulOut) {
  if (pos >= len || s[pos] != '"') return false;
  ++pos;
  size_t stored = 0;
  bool hasNul = false;
  bool truncated = false;
  if (out != nullptr && cap > 0) out[0] = '\0';

  while (pos < len) {
    const uint8_t c = static_cast<uint8_t>(s[pos]);
    if (c == '"') {
      ++pos;
      if (out != nullptr && cap > 0) out[stored] = '\0';
      if (truncatedOut != nullptr) *truncatedOut = truncated;
      if (hasNulOut != nullptr) *hasNulOut = hasNul;
      return true;
    }
    if (c == '\\') {
      ++pos;
      if (pos >= len) return false;
      const char esc = s[pos++];
      if (esc == '"' || esc == '\\' || esc == '/') {
        emitChar(out, cap, stored, esc, hasNul, truncated);
      } else if (esc == 'b') {
        emitChar(out, cap, stored, '\b', hasNul, truncated);
      } else if (esc == 'f') {
        emitChar(out, cap, stored, '\f', hasNul, truncated);
      } else if (esc == 'n') {
        emitChar(out, cap, stored, '\n', hasNul, truncated);
      } else if (esc == 'r') {
        emitChar(out, cap, stored, '\r', hasNul, truncated);
      } else if (esc == 't') {
        emitChar(out, cap, stored, '\t', hasNul, truncated);
      } else if (esc == 'u') {
        if (pos + 4 > len) return false;
        uint32_t cp = 0;
        for (int i = 0; i < 4; ++i) {
          const int v = hexValue(s[pos + i]);
          if (v < 0) return false;
          cp = (cp << 4) | static_cast<uint32_t>(v);
        }
        pos += 4;
        if (cp >= 0xD800 && cp <= 0xDBFF) {
          if (pos + 6 > len || s[pos] != '\\' || s[pos + 1] != 'u') return false;
          uint32_t low = 0;
          for (int i = 0; i < 4; ++i) {
            const int v = hexValue(s[pos + 2 + i]);
            if (v < 0) return false;
            low = (low << 4) | static_cast<uint32_t>(v);
          }
          if (low < 0xDC00 || low > 0xDFFF) return false;
          pos += 6;
          cp = 0x10000u + ((cp - 0xD800u) << 10) + (low - 0xDC00u);
        } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
          return false;
        }
        char utf8[4];
        size_t n = 0;
        if (cp <= 0x7F) {
          utf8[n++] = static_cast<char>(cp);
        } else if (cp <= 0x7FF) {
          utf8[n++] = static_cast<char>(0xC0 | (cp >> 6));
          utf8[n++] = static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp <= 0xFFFF) {
          utf8[n++] = static_cast<char>(0xE0 | (cp >> 12));
          utf8[n++] = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
          utf8[n++] = static_cast<char>(0x80 | (cp & 0x3F));
        } else {
          utf8[n++] = static_cast<char>(0xF0 | (cp >> 18));
          utf8[n++] = static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
          utf8[n++] = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
          utf8[n++] = static_cast<char>(0x80 | (cp & 0x3F));
        }
        // Emit one codepoint atomically so truncation never splits UTF-8.
        if (cp == 0) {
          hasNul = true;
        } else if (out != nullptr && cap > 1 && stored + n < cap && !hasNul) {
          std::memcpy(out + stored, utf8, n);
          stored += n;
        } else if (!hasNul && out != nullptr) {
          truncated = true;
        }
      } else {
        return false;
      }
      continue;
    }
    if (c < 0x20) return false;
    if (c < 0x80) {
      ++pos;
      emitChar(out, cap, stored, static_cast<char>(c), hasNul, truncated);
      continue;
    }
    size_t n = 1;
    if ((c & 0xE0) == 0xC0)
      n = 2;
    else if ((c & 0xF0) == 0xE0)
      n = 3;
    else if ((c & 0xF8) == 0xF0)
      n = 4;
    else
      return false;
    if (pos + n > len) return false;
    for (size_t i = 1; i < n; ++i) {
      if ((static_cast<uint8_t>(s[pos + i]) & 0xC0) != 0x80) return false;
    }
    if (out != nullptr && cap > 1 && stored + n < cap && !hasNul) {
      std::memcpy(out + stored, s + pos, n);
      stored += n;
    } else if (!hasNul && out != nullptr) {
      truncated = true;
    }
    pos += n;
  }
  return false;
}

bool skipWhitespace(const char* s, const size_t len, size_t& pos) {
  while (pos < len && isSpace(s[pos])) ++pos;
  return true;
}

bool parseNumberToken(const char* s, const size_t len, size_t& pos) {
  if (pos >= len) return false;
  if (s[pos] == '-') {
    ++pos;
    if (pos >= len) return false;
  }
  if (s[pos] == '0') {
    ++pos;
    if (pos < len && isDigit(s[pos])) return false;
  } else if (s[pos] >= '1' && s[pos] <= '9') {
    while (pos < len && isDigit(s[pos])) ++pos;
  } else {
    return false;
  }
  if (pos < len && s[pos] == '.') {
    ++pos;
    if (pos >= len || !isDigit(s[pos])) return false;
    while (pos < len && isDigit(s[pos])) ++pos;
  }
  if (pos < len && (s[pos] == 'e' || s[pos] == 'E')) {
    ++pos;
    if (pos < len && (s[pos] == '+' || s[pos] == '-')) ++pos;
    if (pos >= len || !isDigit(s[pos])) return false;
    while (pos < len && isDigit(s[pos])) ++pos;
  }
  return true;
}

bool matchLiteral(const char* s, const size_t len, size_t& pos, const char* literal) {
  const size_t n = std::strlen(literal);
  if (pos + n > len || std::memcmp(s + pos, literal, n) != 0) return false;
  pos += n;
  return true;
}

bool skipValue(const char* s, const size_t len, size_t& pos, const int depth);

bool skipObject(const char* s, const size_t len, size_t& pos, const int depth) {
  if (depth >= kMaxSkipDepth) return false;
  ++pos;  // '{'
  skipWhitespace(s, len, pos);
  if (pos < len && s[pos] == '}') {
    ++pos;
    return true;
  }
  for (;;) {
    if (!parseString(s, len, pos, nullptr, 0, nullptr, nullptr)) return false;
    skipWhitespace(s, len, pos);
    if (pos >= len || s[pos] != ':') return false;
    ++pos;
    if (!skipValue(s, len, pos, depth + 1)) return false;
    skipWhitespace(s, len, pos);
    if (pos >= len) return false;
    if (s[pos] == ',') {
      ++pos;
      skipWhitespace(s, len, pos);
      continue;
    }
    if (s[pos] == '}') {
      ++pos;
      return true;
    }
    return false;
  }
}

bool skipArray(const char* s, const size_t len, size_t& pos, const int depth) {
  if (depth >= kMaxSkipDepth) return false;
  ++pos;  // '['
  skipWhitespace(s, len, pos);
  if (pos < len && s[pos] == ']') {
    ++pos;
    return true;
  }
  for (;;) {
    if (!skipValue(s, len, pos, depth + 1)) return false;
    skipWhitespace(s, len, pos);
    if (pos >= len) return false;
    if (s[pos] == ',') {
      ++pos;
      skipWhitespace(s, len, pos);
      continue;
    }
    if (s[pos] == ']') {
      ++pos;
      return true;
    }
    return false;
  }
}

bool skipValue(const char* s, const size_t len, size_t& pos, const int depth) {
  skipWhitespace(s, len, pos);
  if (pos >= len) return false;
  const char c = s[pos];
  if (c == '"') return parseString(s, len, pos, nullptr, 0, nullptr, nullptr);
  if (c == '{') return skipObject(s, len, pos, depth);
  if (c == '[') return skipArray(s, len, pos, depth);
  if (c == 't') return matchLiteral(s, len, pos, "true");
  if (c == 'f') return matchLiteral(s, len, pos, "false");
  if (c == 'n') return matchLiteral(s, len, pos, "null");
  if (c == '-' || isDigit(c)) return parseNumberToken(s, len, pos);
  return false;
}

struct ParsedInteger {
  bool isInteger = false;
  bool saturated = false;
  bool negative = false;
  int64_t value = 0;
};

ParsedInteger decodeInteger(const char* s, const size_t start, const size_t end) {
  ParsedInteger result{};
  size_t i = start;
  if (i < end && s[i] == '-') {
    result.negative = true;
    ++i;
  }
  for (size_t k = i; k < end; ++k) {
    if (s[k] == '.' || s[k] == 'e' || s[k] == 'E') return result;
  }
  result.isInteger = true;
  uint64_t maxMag = result.negative ? kMaxNegInt64Mag : kMaxInt64Mag;
  uint64_t mag = 0;
  for (; i < end; ++i) {
    const uint64_t digit = static_cast<uint64_t>(s[i] - '0');
    if (mag > (maxMag - digit) / 10) {
      result.saturated = true;
      break;
    }
    mag = mag * 10 + digit;
  }
  if (result.saturated) {
    result.value = result.negative ? INT64_MIN : INT64_MAX;
    return result;
  }
  if (result.negative) {
    if (mag == kMaxNegInt64Mag)
      result.value = INT64_MIN;
    else
      result.value = -static_cast<int64_t>(mag);
  } else {
    result.value = static_cast<int64_t>(mag);
  }
  return result;
}

bool parseIntegerField(const char* s, const size_t len, size_t& pos, ParsedInteger& out, bool& wasNumber) {
  skipWhitespace(s, len, pos);
  if (pos >= len) return false;
  const char c = s[pos];
  if (c == '-' || isDigit(c)) {
    const size_t start = pos;
    if (!parseNumberToken(s, len, pos)) return false;
    out = decodeInteger(s, start, pos);
    wasNumber = true;
    return true;
  }
  if (!skipValue(s, len, pos, 0)) return false;
  out = ParsedInteger{};
  wasNumber = false;
  return true;
}

bool parseOptionalStringField(const char* s, const size_t len, size_t& pos, char* out, const size_t cap) {
  skipWhitespace(s, len, pos);
  if (pos >= len) return false;
  if (s[pos] == '"') {
    if (out != nullptr && cap > 0) out[0] = '\0';
    return parseString(s, len, pos, out, cap, nullptr, nullptr);
  }
  if (!skipValue(s, len, pos, 0)) return false;
  if (out != nullptr && cap > 0) out[0] = '\0';
  return true;
}

void resolveDisplayTitle(const char* title, const char* key, const BookKeySource source, char* out,
                         const size_t capacity) {
  if (out == nullptr || capacity == 0) return;
  if (title != nullptr && title[0] != '\0') {
    copyBounded(out, capacity, title);
    return;
  }
  if (source == BookKeySource::Path) {
    const char* slash = nullptr;
    for (const char* p = key; *p != '\0'; ++p) {
      if (*p == '/') slash = p;
    }
    const char* name = slash != nullptr ? slash + 1 : key;
    copyBounded(out, capacity, name[0] != '\0' ? name : key);
  } else if (source == BookKeySource::Doc || source == BookKeySource::Title) {
    copyBounded(out, capacity, key);
  } else {
    copyBounded(out, capacity, kUnknownBookTitle);
  }
  if (out[0] == '\0') copyBounded(out, capacity, kUnknownBookTitle);
}

void fillBookFallback(BookStats& book) {
  if (book.title[0] != '\0') return;
  resolveDisplayTitle("", book.key, book.keySource, book.title, sizeof(book.title));
}

struct LineParser {
  const char* s = nullptr;
  size_t len = 0;
  size_t pos = 0;
  Session* session = nullptr;

  bool parse() {
    skipWhitespace(s, len, pos);
    if (pos >= len || s[pos] != '{') return false;
    ++pos;
    skipWhitespace(s, len, pos);
    if (pos < len && s[pos] == '}') {
      ++pos;
      skipWhitespace(s, len, pos);
      return false;  // missing required fields
    }
    for (;;) {
      skipWhitespace(s, len, pos);
      char key[16];
      bool truncated = false;
      bool hasNul = false;
      if (!parseString(s, len, pos, key, sizeof(key), &truncated, &hasNul)) return false;
      skipWhitespace(s, len, pos);
      if (pos >= len || s[pos] != ':') return false;
      ++pos;
      const bool knownKey = !truncated && !hasNul;
      if (knownKey && std::strcmp(key, "start") == 0) {
        ParsedInteger v;
        bool wasNumber = false;
        if (!parseIntegerField(s, len, pos, v, wasNumber)) return false;
        if (wasNumber && v.isInteger && !v.saturated && !v.negative && v.value > 0) {
          session->start = v.value;
        } else {
          session->start = 0;
        }
      } else if (knownKey && std::strcmp(key, "secs") == 0) {
        ParsedInteger v;
        bool wasNumber = false;
        if (!parseIntegerField(s, len, pos, v, wasNumber)) return false;
        if (wasNumber && v.isInteger && !v.saturated && !v.negative && v.value > 0 &&
            static_cast<uint64_t>(v.value) <= kMaxUint32) {
          session->secs = static_cast<uint32_t>(v.value);
        } else {
          session->secs = 0;
        }
      } else if (knownKey && std::strcmp(key, "tz") == 0) {
        ParsedInteger v;
        bool wasNumber = false;
        if (!parseIntegerField(s, len, pos, v, wasNumber)) return false;
        if (wasNumber && v.isInteger) {
          if (v.saturated)
            session->tz = v.negative ? -720 : 840;
          else
            session->tz = clampInt(v.value, -720, 840);
        } else {
          session->tz = 0;
        }
      } else if (knownKey && (std::strcmp(key, "from") == 0 || std::strcmp(key, "to") == 0)) {
        ParsedInteger v;
        bool wasNumber = false;
        if (!parseIntegerField(s, len, pos, v, wasNumber)) return false;
        uint16_t value = 0;
        if (wasNumber && v.isInteger) {
          if (v.saturated)
            value = v.negative ? 0 : 10000;
          else
            value = static_cast<uint16_t>(clampInt(v.value, 0, 10000));
        }
        if (std::strcmp(key, "from") == 0)
          session->from = value;
        else
          session->to = value;
      } else if (knownKey && std::strcmp(key, "title") == 0) {
        if (!parseOptionalStringField(s, len, pos, session->title, sizeof(session->title))) return false;
      } else if (knownKey && std::strcmp(key, "path") == 0) {
        if (!parseOptionalStringField(s, len, pos, session->path, sizeof(session->path))) return false;
      } else if (knownKey && std::strcmp(key, "doc") == 0) {
        if (!parseOptionalStringField(s, len, pos, session->doc, sizeof(session->doc))) return false;
      } else if (knownKey && std::strcmp(key, "clk") == 0) {
        skipWhitespace(s, len, pos);
        const size_t start = pos;
        if (!skipValue(s, len, pos, 0)) return false;
        // Tolerated field; accept any valid JSON value. Keep a convenience flag
        // for clk == 1 without letting it affect aggregation.
        if (pos > start && s[start] == '1') session->hasClk = true;
      } else {
        if (!skipValue(s, len, pos, 0)) return false;
      }
      skipWhitespace(s, len, pos);
      if (pos >= len) return false;
      if (s[pos] == ',') {
        ++pos;
        skipWhitespace(s, len, pos);
        if (pos < len && s[pos] == '}') return false;  // trailing comma
        continue;
      }
      if (s[pos] == '}') {
        ++pos;
        break;
      }
      return false;
    }
    skipWhitespace(s, len, pos);
    if (pos != len) return false;
    return normalizeSession(session);
  }
};

}  // namespace

bool normalizeSession(Session* session) {
  if (session == nullptr) return false;
  if (session->start <= 0 || session->secs == 0) return false;
  if (session->tz < -720) session->tz = -720;
  if (session->tz > 840) session->tz = 840;
  if (session->from > 10000) session->from = 10000;
  if (session->to > 10000) session->to = 10000;
  session->doc[kMaxDocBytes] = '\0';
  session->title[kMaxTitleBytes] = '\0';
  session->path[kMaxPathBytes] = '\0';
  return true;
}

bool parseSessionLine(const char* line, const size_t length, Session* out) {
  if (line == nullptr || out == nullptr) return false;
  std::memset(out, 0, sizeof(*out));
  LineParser parser;
  parser.s = line;
  parser.len = length;
  parser.pos = 0;
  parser.session = out;
  return parser.parse();
}

int64_t floorDiv(const int64_t value, const int64_t divisor) {
  int64_t quotient = value / divisor;
  const int64_t remainder = value % divisor;
  if (remainder != 0 && ((remainder < 0) != (divisor < 0))) --quotient;
  return quotient;
}

int64_t localDayForSession(const int64_t start, const int32_t tzMinutes) {
  const int64_t offset = static_cast<int64_t>(tzMinutes) * 60;
  int64_t localEpoch = 0;
  if (offset > 0 && start > INT64_MAX - offset) {
    localEpoch = INT64_MAX;
  } else {
    localEpoch = start + offset;
  }
  return floorDiv(localEpoch, kSecondsPerDay);
}

void civilDate(const int64_t day, int64_t* year, uint8_t* month, uint8_t* dayOfMonth) {
  // Howard Hinnant's civil-from-days algorithm (proleptic Gregorian).
  const int64_t z = day + 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const uint64_t doe = static_cast<uint64_t>(z - era * 146097);
  const uint64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const int64_t y = static_cast<int64_t>(yoe) + era * 400;
  const uint64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const uint64_t mp = (5 * doy + 2) / 153;
  const uint8_t d = static_cast<uint8_t>(doy - (153 * mp + 2) / 5 + 1);
  const uint8_t m = static_cast<uint8_t>(mp < 10 ? mp + 3 : mp - 9);
  if (year != nullptr) *year = y + (m <= 2 ? 1 : 0);
  if (month != nullptr) *month = m;
  if (dayOfMonth != nullptr) *dayOfMonth = d;
}

void formatDate(const int64_t day, char* out, const size_t capacity) {
  if (out == nullptr || capacity == 0) return;
  int64_t year = 0;
  uint8_t month = 0;
  uint8_t date = 0;
  civilDate(day, &year, &month, &date);
  if (year >= 0 && year <= 9999) {
    std::snprintf(out, capacity, "%04lld-%02u-%02u", static_cast<long long>(year), static_cast<unsigned>(month),
                  static_cast<unsigned>(date));
  } else if (year < 0) {
    const unsigned long long absYear = static_cast<unsigned long long>(-year);
    std::snprintf(out, capacity, "-%04llu-%02u-%02u", absYear, static_cast<unsigned>(month),
                  static_cast<unsigned>(date));
  } else {
    std::snprintf(out, capacity, "%lld-%02u-%02u", static_cast<long long>(year), static_cast<unsigned>(month),
                  static_cast<unsigned>(date));
  }
}

void formatDuration(const uint64_t seconds, char* out, const size_t capacity) {
  if (out == nullptr || capacity == 0) return;
  if (seconds < 60) {
    std::snprintf(out, capacity, "<1m");
  } else if (seconds < 3600) {
    std::snprintf(out, capacity, "%llum", static_cast<unsigned long long>(seconds / 60));
  } else {
    const uint64_t hours = seconds / 3600;
    const uint64_t minutes = (seconds % 3600) / 60;
    std::snprintf(out, capacity, "%lluh %02llum", static_cast<unsigned long long>(hours),
                  static_cast<unsigned long long>(minutes));
  }
}

void formatProgress(const uint16_t basisPoints, char* out, const size_t capacity) {
  if (out == nullptr || capacity == 0) return;
  uint16_t clamped = basisPoints;
  if (clamped > 10000) clamped = 10000;
  const unsigned whole = clamped / 100;
  const unsigned tenth = (clamped % 100) / 10;
  std::snprintf(out, capacity, "%u.%u%%", whole, tenth);
}

struct Aggregator::Impl {
  BookStats books[kMaxBooks];
  DayStats days[kMaxDays];
  Session scratch;
  BookStats sortScratch;

  uint32_t bookCount;
  uint32_t dayCount;

  uint64_t totalSeconds;
  uint64_t sessionCount;
  int64_t firstStart;
  int64_t lastStart;
  bool hasSessions;

  uint64_t activeDays;
  int64_t latestDay;
  bool hasLatestDay;
  int64_t latestSessionDay;
  char lastReadBookTitle[kMaxTitleBytes + 1];
  int64_t lastReadStart;
  uint64_t lastReadOrder;
  bool hasLastRead;

  bool bookOverflow;
  uint64_t otherBookSeconds;
  uint64_t otherBookSessions;

  bool dayOverflow;
  uint64_t olderDaySeconds;
  uint64_t olderDaySessions;

  uint64_t sequence;

  uint32_t findDay(const int64_t day) const {
    uint32_t low = 0;
    uint32_t high = dayCount;
    while (low < high) {
      const uint32_t mid = low + (high - low) / 2;
      if (days[mid].day < day)
        low = mid + 1;
      else
        high = mid;
    }
    if (low < dayCount && days[low].day == day) return low;
    return kMaxDays + 1;
  }

  uint32_t lowerBoundDay(const int64_t day) const {
    uint32_t low = 0;
    uint32_t high = dayCount;
    while (low < high) {
      const uint32_t mid = low + (high - low) / 2;
      if (days[mid].day < day)
        low = mid + 1;
      else
        high = mid;
    }
    return low;
  }

  uint32_t findBook(const char* key) const {
    for (uint32_t i = 0; i < bookCount; ++i) {
      if (std::strcmp(books[i].key, key) == 0) return i;
    }
    return kMaxBooks + 1;
  }

  void addDay(const int64_t day, const uint32_t secs) {
    uint32_t index = findDay(day);
    if (index < dayCount) {
      days[index].totalSeconds += secs;
      days[index].sessionCount += 1;
      return;
    }
    ++activeDays;
    if (dayCount < kMaxDays) {
      index = lowerBoundDay(day);
      for (uint32_t i = dayCount; i > index; --i) days[i] = days[i - 1];
      days[index] = DayStats{day, secs, 1};
      ++dayCount;
      return;
    }
    // Table full: retain the most recent 1024 distinct dates.
    if (day > days[0].day) {
      olderDaySeconds += days[0].totalSeconds;
      olderDaySessions += days[0].sessionCount;
      dayOverflow = true;
      for (uint32_t i = 1; i < dayCount; ++i) days[i - 1] = days[i];
      --dayCount;
      index = lowerBoundDay(day);
      for (uint32_t i = dayCount; i > index; --i) days[i] = days[i - 1];
      days[index] = DayStats{day, secs, 1};
      ++dayCount;
    } else {
      olderDaySeconds += secs;
      olderDaySessions += 1;
      dayOverflow = true;
    }
  }

  void addBookOrOverflow(const int64_t start, const uint32_t secs, const int32_t tz, const uint16_t to, const char* doc,
                         const char* title, const char* path) {
    const uint64_t order = ++sequence;
    const int64_t localDay = localDayForSession(start, tz);

    if (hasSessions) {
      if (start < firstStart) firstStart = start;
      if (start > lastStart) lastStart = start;
    } else {
      firstStart = start;
      lastStart = start;
    }
    hasSessions = true;
    totalSeconds += secs;
    sessionCount += 1;

    const char* key = kUnknownBookKey;
    BookKeySource source = BookKeySource::Unknown;
    if (path[0] != '\0') {
      key = path;
      source = BookKeySource::Path;
    } else if (doc[0] != '\0') {
      key = doc;
      source = BookKeySource::Doc;
    } else if (title[0] != '\0') {
      key = title;
      source = BookKeySource::Title;
    }

    uint32_t bookIndex = findBook(key);
    if (bookIndex >= bookCount) {
      if (bookCount < kMaxBooks) {
        BookStats& book = books[bookCount++];
        std::memset(&book, 0, sizeof(book));
        copyBounded(book.key, sizeof(book.key), key);
        book.keySource = source;
        book.totalSeconds = secs;
        book.sessionCount = 1;
        book.firstStart = start;
        book.lastStart = start;
        book.firstDay = localDay;
        book.lastDay = localDay;
        book.lastTo = to;
        book.newestStart = start;
        book.newestOrder = order;
        book.reached100 = to >= 10000;
        if (title[0] != '\0') copyBounded(book.title, sizeof(book.title), title);
      } else {
        bookOverflow = true;
        otherBookSeconds += secs;
        otherBookSessions += 1;
      }
    } else {
      BookStats& book = books[bookIndex];
      book.totalSeconds += secs;
      book.sessionCount += 1;
      if (start < book.firstStart) {
        book.firstStart = start;
        book.firstDay = localDay;
      }
      if (start > book.lastStart) {
        book.lastStart = start;
        book.lastDay = localDay;
      }
      if (to >= 10000) book.reached100 = true;
      if (start > book.newestStart || (start == book.newestStart && order > book.newestOrder)) {
        book.newestStart = start;
        book.newestOrder = order;
        book.lastTo = to;
        if (title[0] != '\0') copyBounded(book.title, sizeof(book.title), title);
      }
    }

    if (!hasLastRead || start > lastReadStart || (start == lastReadStart && order > lastReadOrder)) {
      hasLastRead = true;
      lastReadStart = start;
      lastReadOrder = order;
      latestSessionDay = localDayForSession(start, tz);
      if (bookIndex < bookCount) {
        const BookStats& newestBook = books[bookIndex];
        resolveDisplayTitle(newestBook.title, newestBook.key, newestBook.keySource, lastReadBookTitle,
                            sizeof(lastReadBookTitle));
      } else {
        resolveDisplayTitle(title, path[0] != '\0' ? path : (doc[0] != '\0' ? doc : kUnknownBookKey),
                            path[0] != '\0'
                                ? BookKeySource::Path
                                : (doc[0] != '\0' ? BookKeySource::Doc
                                                  : (title[0] != '\0' ? BookKeySource::Title : BookKeySource::Unknown)),
                            lastReadBookTitle, sizeof(lastReadBookTitle));
        if (path[0] == '\0' && doc[0] == '\0' && title[0] == '\0') {
          copyBounded(lastReadBookTitle, sizeof(lastReadBookTitle), kUnknownBookTitle);
        }
      }
    }

    addDay(localDay, secs);
    if (!hasLatestDay || localDay > latestDay) {
      latestDay = localDay;
      hasLatestDay = true;
    }
  }
};

bool Aggregator::begin(const Allocator& allocator) {
  if (initialized_) end();
  allocator_ = allocator;
  outOfMemory_ = false;
  if (allocator_.alloc == nullptr || allocator_.free == nullptr) {
    outOfMemory_ = true;
    return false;
  }
  void* raw = allocator_.alloc(sizeof(Impl), allocator_.user);
  if (raw == nullptr) {
    outOfMemory_ = true;
    return false;
  }
  impl_ = static_cast<Impl*>(raw);
  std::memset(impl_, 0, sizeof(Impl));
  line_ = static_cast<char*>(allocator_.alloc(kLineBufferBytes + 1, allocator_.user));
  if (line_ == nullptr) {
    allocator_.free(impl_, allocator_.user);
    impl_ = nullptr;
    outOfMemory_ = true;
    return false;
  }
  read_ = static_cast<uint8_t*>(allocator_.alloc(kReadBufferBytes, allocator_.user));
  if (read_ == nullptr) {
    allocator_.free(line_, allocator_.user);
    line_ = nullptr;
    allocator_.free(impl_, allocator_.user);
    impl_ = nullptr;
    outOfMemory_ = true;
    return false;
  }
  lineLength_ = 0;
  discardingLine_ = false;
  malformedLines_ = 0;
  overlongLines_ = 0;
  partialLines_ = 0;
  emptyLines_ = 0;
  initialized_ = true;
  return true;
}

bool Aggregator::begin(void* (*alloc)(size_t bytes, void* user), void (*free)(void* pointer, void* user), void* user) {
  Allocator allocator;
  allocator.alloc = alloc;
  allocator.free = free;
  allocator.user = user;
  return begin(allocator);
}

void Aggregator::end() {
  if (impl_ != nullptr && allocator_.free != nullptr) allocator_.free(impl_, allocator_.user);
  if (line_ != nullptr && allocator_.free != nullptr) allocator_.free(line_, allocator_.user);
  if (read_ != nullptr && allocator_.free != nullptr) allocator_.free(read_, allocator_.user);
  impl_ = nullptr;
  line_ = nullptr;
  read_ = nullptr;
  initialized_ = false;
  lineLength_ = 0;
  discardingLine_ = false;
  outOfMemory_ = false;
  allocator_ = Allocator{};
}

bool Aggregator::consumeLine(const char* line, const size_t length) {
  if (!initialized_ || impl_ == nullptr || line == nullptr) return false;
  if (!parseSessionLine(line, length, &impl_->scratch)) {
    ++malformedLines_;
    return false;
  }
  return addSession(impl_->scratch);
}

bool Aggregator::addSession(const Session& session) {
  if (!initialized_ || impl_ == nullptr) return false;
  if (session.start <= 0 || session.secs == 0) return false;
  int32_t tz = session.tz;
  if (tz < -720) tz = -720;
  if (tz > 840) tz = 840;
  uint16_t from = session.from > 10000 ? 10000 : session.from;
  uint16_t to = session.to > 10000 ? 10000 : session.to;
  (void)from;
  impl_->addBookOrOverflow(session.start, session.secs, tz, to, session.doc, session.title, session.path);
  return true;
}

void Aggregator::feed(const char* bytes, const size_t length) {
  if (!initialized_ || impl_ == nullptr || bytes == nullptr) return;
  for (size_t i = 0; i < length; ++i) {
    const char c = bytes[i];
    if (c == '\n') {
      if (discardingLine_) {
        ++overlongLines_;
        discardingLine_ = false;
        lineLength_ = 0;
      } else {
        size_t n = lineLength_;
        if (n > 0 && line_[n - 1] == '\r') --n;
        if (n == 0) {
          ++emptyLines_;
        } else {
          line_[n] = '\0';
          consumeLine(line_, n);
        }
        lineLength_ = 0;
      }
      continue;
    }
    if (discardingLine_) continue;
    if (lineLength_ >= kLineBufferBytes) {
      discardingLine_ = true;
      lineLength_ = 0;
      continue;
    }
    line_[lineLength_++] = c;
  }
}

void Aggregator::finishInput() {
  if (!initialized_ || impl_ == nullptr) return;
  if (lineLength_ > 0 || discardingLine_) {
    ++partialLines_;
    lineLength_ = 0;
    discardingLine_ = false;
  }
  finalize();
}

LoadStatus Aggregator::loadFromReader(const ChunkReader& reader, uint32_t* bytesRead) {
  if (bytesRead != nullptr) *bytesRead = 0;
  if (!initialized_ || impl_ == nullptr || read_ == nullptr) return LoadStatus::NotInitialized;
  if (reader.read == nullptr) return LoadStatus::NotInitialized;
  for (;;) {
    if (reader.shouldAbort != nullptr && reader.shouldAbort(reader.context)) {
      finishInput();
      return LoadStatus::Cancelled;
    }
    const int32_t got = reader.read(reader.context, read_, kReadBufferBytes);
    if (got < 0) {
      const bool cancelled = reader.shouldAbort != nullptr && reader.shouldAbort(reader.context);
      finishInput();
      return cancelled ? LoadStatus::Cancelled : LoadStatus::ReadError;
    }
    if (got == 0) {
      if (reader.shouldAbort != nullptr && reader.shouldAbort(reader.context)) {
        finishInput();
        return LoadStatus::Cancelled;
      }
      finishInput();
      return LoadStatus::Complete;
    }
    if (static_cast<uint32_t>(got) > kReadBufferBytes) {
      finishInput();
      return LoadStatus::ReadError;
    }
    feed(reinterpret_cast<const char*>(read_), static_cast<size_t>(got));
    if (bytesRead != nullptr) *bytesRead += static_cast<uint32_t>(got);
  }
}

void Aggregator::finalize() {
  if (!initialized_ || impl_ == nullptr) return;
  for (uint32_t i = 0; i < impl_->bookCount; ++i) fillBookFallback(impl_->books[i]);
  // Insertion sort: at most 256 records, deterministic and allocation-free.
  for (uint32_t i = 1; i < impl_->bookCount; ++i) {
    impl_->sortScratch = impl_->books[i];
    BookStats& item = impl_->sortScratch;
    uint32_t j = i;
    while (j > 0) {
      const BookStats& prev = impl_->books[j - 1];
      bool before = false;
      if (item.totalSeconds != prev.totalSeconds) {
        before = item.totalSeconds > prev.totalSeconds;
      } else {
        const int cmp = std::strcmp(item.title, prev.title);
        if (cmp != 0)
          before = cmp < 0;
        else
          before = std::strcmp(item.key, prev.key) < 0;
      }
      if (!before) break;
      impl_->books[j] = impl_->books[j - 1];
      --j;
    }
    impl_->books[j] = item;
  }
}

void Aggregator::snapshot(Summary* out) const {
  if (out == nullptr) return;
  std::memset(out, 0, sizeof(*out));
  if (!initialized_ || impl_ == nullptr) return;
  out->totalSeconds = impl_->totalSeconds;
  out->sessionCount = impl_->sessionCount;
  out->booksCount = impl_->bookCount;
  out->activeDays = impl_->activeDays;
  out->firstStart = impl_->firstStart;
  out->lastStart = impl_->lastStart;
  out->hasSessions = impl_->hasSessions;
  out->latestDay = impl_->latestDay;
  out->latestSessionDay = impl_->latestSessionDay;
  copyBounded(out->lastReadBookTitle, sizeof(out->lastReadBookTitle), impl_->lastReadBookTitle);
  out->bookOverflow = impl_->bookOverflow;
  out->otherBookSeconds = impl_->otherBookSeconds;
  out->otherBookSessions = impl_->otherBookSessions;
  out->dayOverflow = impl_->dayOverflow;
  out->olderDaySeconds = impl_->olderDaySeconds;
  out->olderDaySessions = impl_->olderDaySessions;
}

uint32_t Aggregator::bookCount() const { return (initialized_ && impl_ != nullptr) ? impl_->bookCount : 0; }

const BookStats* Aggregator::bookAt(const uint32_t index) const {
  if (!initialized_ || impl_ == nullptr || index >= impl_->bookCount) return nullptr;
  return &impl_->books[index];
}

uint32_t Aggregator::dayCount() const { return (initialized_ && impl_ != nullptr) ? impl_->dayCount : 0; }

const DayStats* Aggregator::dayAt(const uint32_t indexOldestFirst) const {
  if (!initialized_ || impl_ == nullptr || indexOldestFirst >= impl_->dayCount) return nullptr;
  return &impl_->days[indexOldestFirst];
}

const DayStats* Aggregator::dayNewest(const uint32_t indexNewestFirst) const {
  if (!initialized_ || impl_ == nullptr || indexNewestFirst >= impl_->dayCount) return nullptr;
  return &impl_->days[impl_->dayCount - 1 - indexNewestFirst];
}

uint64_t Aggregator::secondsOnDay(const int64_t day) const {
  if (!initialized_ || impl_ == nullptr) return 0;
  const uint32_t index = impl_->findDay(day);
  if (index >= impl_->dayCount) return 0;
  return impl_->days[index].totalSeconds;
}

uint64_t Aggregator::latestStreak() const {
  if (!initialized_ || impl_ == nullptr || impl_->dayCount == 0) return 0;
  uint64_t streak = 1;
  int64_t expected = impl_->days[impl_->dayCount - 1].day - 1;
  for (uint32_t i = impl_->dayCount - 1; i > 0; --i) {
    if (impl_->days[i - 1].day != expected) break;
    ++streak;
    --expected;
  }
  return streak;
}

bool Aggregator::latestStreakTruncated() const {
  if (!initialized_ || impl_ == nullptr) return false;
  if (!impl_->dayOverflow || impl_->dayCount == 0) return false;
  return latestStreak() == impl_->dayCount;
}

uint64_t Aggregator::longestStreak() const {
  if (!initialized_ || impl_ == nullptr || impl_->dayCount == 0) return 0;
  uint64_t best = 1;
  uint64_t run = 1;
  for (uint32_t i = 1; i < impl_->dayCount; ++i) {
    if (impl_->days[i].day == impl_->days[i - 1].day + 1)
      ++run;
    else
      run = 1;
    if (run > best) best = run;
  }
  return best;
}

void Aggregator::resolveBookTitle(const BookStats& book, char* out, const size_t capacity) const {
  resolveDisplayTitle(book.title, book.key, book.keySource, out, capacity);
}

}  // namespace readingstats
