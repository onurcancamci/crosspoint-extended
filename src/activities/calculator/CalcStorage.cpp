#include "CalcStorage.h"

#include <HalStorage.h>

#include <cstring>
#include <string>

#include "CalcStorageFormat.h"

namespace calc {
namespace {

constexpr char kConfigPath[] = "/.crosspoint/calc.cfg";
constexpr char kHistoryPath[] = "/.crosspoint/calc.hist";
constexpr int kHistoryReadCap = 16384;

void writeText(HalFile& file, const char* text) {
  if (text == nullptr) return;
  file.write(reinterpret_cast<const uint8_t*>(text), std::strlen(text));
}

}  // namespace

bool loadConfig(CalcConfig& config) {
  config = CalcConfig{};
  if (!Storage.exists(kConfigPath)) return false;
  std::string saved;
  if (!Storage.readFileToString("CALC", kConfigPath, 160, saved) || saved.empty()) return false;
  return parseConfigText(saved.c_str(), config);
}

void saveConfig(const CalcConfig& config) {
  char line[128];
  if (formatConfigText(config, line, sizeof(line)) == 0) return;
  Storage.writeFile(kConfigPath, String(line));
}

int loadHistory(HistoryEntry* entries, const int capacity) {
  if (entries == nullptr || capacity <= 0) return 0;
  if (!Storage.exists(kHistoryPath)) return 0;
  std::string saved;
  if (!Storage.readFileToString("CALC", kHistoryPath, kHistoryReadCap, saved) || saved.empty()) return 0;
  return parseHistoryText(saved.data(), saved.size(), entries, capacity);
}

void saveHistory(const HistoryEntry* entries, const int count) {
  if (entries == nullptr && count > 0) return;
  HalFile file;
  if (!Storage.openFileForWrite("CALC", kHistoryPath, file)) return;
  writeText(file, "CALC1\n");
  for (int i = 0; i < count && i < kMaxHistoryEntries; ++i) {
    writeText(file, entries[i].expression);
    writeText(file, "\t");
    writeText(file, entries[i].result);
    writeText(file, "\n");
  }
}

}  // namespace calc
