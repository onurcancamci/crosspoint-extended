#include "CalcStorageFormat.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace calc {
namespace {

constexpr int kConfigVersion = 1;

void copyBounded(char* destination, const size_t capacity, const char* source, const size_t length) {
  if (capacity == 0) return;
  const size_t count = length < capacity - 1 ? length : capacity - 1;
  if (count > 0 && source != nullptr) std::memcpy(destination, source, count);
  destination[count] = '\0';
}

}  // namespace

bool parseConfigText(const char* text, CalcConfig& out) {
  out = CalcConfig{};
  if (text == nullptr || text[0] == '\0') return false;
  int version = 0;
  int angle = 0;
  double xmin = 0.0;
  double xmax = 0.0;
  double ymin = 0.0;
  double ymax = 0.0;
  if (std::sscanf(text, "%d %d %lf %lf %lf %lf", &version, &angle, &xmin, &xmax, &ymin, &ymax) != 6) return false;
  if (version != kConfigVersion || angle < 0 || angle > 2) return false;
  if (!std::isfinite(xmin) || !std::isfinite(xmax) || !std::isfinite(ymin) || !std::isfinite(ymax)) return false;
  if (xmin >= xmax || ymin >= ymax) return false;
  out.angleMode = static_cast<AngleMode>(angle);
  out.xmin = xmin;
  out.xmax = xmax;
  out.ymin = ymin;
  out.ymax = ymax;
  return true;
}

int formatConfigText(const CalcConfig& config, char* out, const size_t size) {
  if (out == nullptr || size == 0) return 0;
  const int written =
      std::snprintf(out, size, "%d %d %.12g %.12g %.12g %.12g\n", kConfigVersion, static_cast<int>(config.angleMode),
                    config.xmin, config.xmax, config.ymin, config.ymax);
  if (written <= 0 || static_cast<size_t>(written) >= size) {
    out[0] = '\0';
    return 0;
  }
  return written;
}

int parseHistoryText(const char* text, const size_t length, HistoryEntry* entries, const int capacity) {
  if (text == nullptr || length < 6 || entries == nullptr || capacity <= 0) return 0;
  if (length < 5 || std::memcmp(text, "CALC1", 5) != 0) return 0;
  size_t cursor = 5;
  if (cursor < length && text[cursor] == '\r') ++cursor;
  if (cursor >= length || text[cursor] != '\n') return 0;
  ++cursor;

  int count = 0;
  while (cursor < length && count < capacity) {
    const char* lineStart = text + cursor;
    size_t lineLength = 0;
    while (cursor + lineLength < length && lineStart[lineLength] != '\n') ++lineLength;
    size_t contentLength = lineLength;
    if (contentLength > 0 && lineStart[contentLength - 1] == '\r') --contentLength;
    if (contentLength > 0) {
      const char* tab = static_cast<const char*>(std::memchr(lineStart, '\t', contentLength));
      if (tab != nullptr) {
        const size_t exprLength = static_cast<size_t>(tab - lineStart);
        const size_t resultOffset = exprLength + 1;
        const size_t resultLength = contentLength > resultOffset ? contentLength - resultOffset : 0;
        copyBounded(entries[count].expression, sizeof(entries[count].expression), lineStart, exprLength);
        copyBounded(entries[count].result, sizeof(entries[count].result), tab + 1, resultLength);
        ++count;
      }
    }
    cursor += lineLength;
    if (cursor < length && text[cursor] == '\n')
      ++cursor;
    else
      break;
  }
  return count;
}

}  // namespace calc
