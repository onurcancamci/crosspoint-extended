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
  int parsed = std::sscanf(text, "%d %d %lf %lf %lf %lf", &version, &angle, &xmin, &xmax, &ymin, &ymax);
  if (parsed != 6) return false;
  if (version != kConfigVersion || angle < 0 || angle > 2) return false;
  if (!std::isfinite(xmin) || !std::isfinite(xmax) || !std::isfinite(ymin) || !std::isfinite(ymax)) return false;
  if (xmin >= xmax || ymin >= ymax) return false;
  out.angleMode = static_cast<AngleMode>(angle);
  out.xmin = xmin;
  out.xmax = xmax;
  out.ymin = ymin;
  out.ymax = ymax;

  // Optional trailing format fields (older files stop after the window).
  int mode = 0;
  int digits = 0;
  int places = 0;
  int base = 0;
  int bitWidth = 0;
  int polar = 0;
  int grid = 1;
  const int formatParsed = std::sscanf(text, "%*d %*d %*lf %*lf %*lf %*lf %d %d %d %d %d %d %d", &mode, &digits,
                                       &places, &base, &bitWidth, &polar, &grid);
  if (formatParsed >= 1 && mode >= 0 && mode <= 5) {
    out.format.mode = static_cast<NumberFormatMode>(mode);
  }
  if (formatParsed >= 2 && digits >= 1 && digits <= 17) out.format.significantDigits = static_cast<uint8_t>(digits);
  if (formatParsed >= 3 && places >= 0 && places <= 9) out.format.decimalPlaces = static_cast<uint8_t>(places);
  if (formatParsed >= 4 && base >= 0 && base <= 3) out.format.base = static_cast<NumberBase>(base);
  if (formatParsed >= 5 && (bitWidth == 32 || bitWidth == 64)) out.format.bitWidth = static_cast<uint8_t>(bitWidth);
  if (formatParsed >= 6) out.format.complexPolar = polar != 0;
  if (formatParsed >= 7) out.graphGrid = grid != 0;
  return true;
}

int formatConfigText(const CalcConfig& config, char* out, const size_t size) {
  if (out == nullptr || size == 0) return 0;
  const int written = std::snprintf(
      out, size, "%d %d %.12g %.12g %.12g %.12g %d %d %d %d %d %d %d\n", kConfigVersion,
      static_cast<int>(config.angleMode), config.xmin, config.xmax, config.ymin, config.ymax,
      static_cast<int>(config.format.mode), static_cast<int>(config.format.significantDigits),
      static_cast<int>(config.format.decimalPlaces), static_cast<int>(config.format.base),
      static_cast<int>(config.format.bitWidth), config.format.complexPolar ? 1 : 0, config.graphGrid ? 1 : 0);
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

bool parseVarsText(const char* text, const size_t length, SavedDefinitionsView& out) {
  out = SavedDefinitionsView{};
  if (text == nullptr || length < 6) return false;
  if (std::memcmp(text, "CALC1", 5) != 0) return false;
  size_t cursor = 5;
  if (cursor < length && text[cursor] == '\r') ++cursor;
  if (cursor >= length || text[cursor] != '\n') return false;
  ++cursor;
  while (cursor < length && out.count < kMaxSavedDefinitions) {
    const char* lineStart = text + cursor;
    size_t lineLength = 0;
    while (cursor + lineLength < length && lineStart[lineLength] != '\n') ++lineLength;
    size_t contentLength = lineLength;
    if (contentLength > 0 && lineStart[contentLength - 1] == '\r') --contentLength;
    if (contentLength >= 3 && (lineStart[0] == 'V' || lineStart[0] == 'F') && lineStart[1] == ' ') {
      const char* payload = lineStart + 2;
      size_t payloadLength = contentLength - 2;
      bool valid = false;
      for (size_t i = 0; i < payloadLength; ++i) {
        if (payload[i] == '=') {
          valid = true;
          break;
        }
      }
      if (valid && payloadLength > 1 && payloadLength <= kMaxSavedDefinitionBytes) {
        out.start[out.count] = static_cast<int>((payload - text));
        out.length[out.count] = static_cast<int>(payloadLength);
        out.function[out.count] = lineStart[0] == 'F';
        ++out.count;
      }
    }
    cursor += lineLength;
    if (cursor < length && text[cursor] == '\n') {
      ++cursor;
    } else {
      break;
    }
  }
  return true;
}

}  // namespace calc
