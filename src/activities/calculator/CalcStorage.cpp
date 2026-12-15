#include "CalcStorage.h"

#include <HalStorage.h>

#include <cstdio>
#include <cstring>
#include <string>

#include "CalcEngine.h"
#include "CalcEval.h"
#include "CalcFormat.h"
#include "CalcStorageFormat.h"

namespace calc {
namespace {

constexpr char kConfigPath[] = "/.crosspoint/calc.cfg";
constexpr char kHistoryPath[] = "/.crosspoint/calc.hist";
constexpr char kVarsPath[] = "/.crosspoint/calc.vars";
constexpr int kHistoryReadCap = 32768;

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
  if (!Storage.readFileToString("CALC", kHistoryPath, kHistoryReadCap, saved) || saved.empty()) return -1;
  size_t header = 5;
  if (saved.size() < header || std::memcmp(saved.data(), "CALC1", header) != 0) return -1;
  if (header < saved.size() && saved[header] == '\r') ++header;
  if (header >= saved.size() || saved[header] != '\n') return -1;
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

bool loadVars(EvalContext& context, Ast& ast, EngineResult& scratch) {
  if (!Storage.exists(kVarsPath)) return false;
  std::string saved;
  if (!Storage.readFileToString("CALC", kVarsPath, 24576, saved) || saved.empty()) return false;
  SavedDefinitionsView view;
  if (!parseVarsText(saved.data(), saved.size(), view)) return false;
  for (int i = 0; i < view.count; ++i) {
    if (view.function[i]) {
      evaluateStatement(saved.data() + view.start[i], view.length[i], context, ast, scratch);
      continue;
    }
    char raw[kMaxSavedDefinitionBytes + 1];
    const int length = view.length[i] < kMaxSavedDefinitionBytes ? view.length[i] : kMaxSavedDefinitionBytes;
    std::memcpy(raw, saved.data() + view.start[i], static_cast<size_t>(length));
    raw[length] = '\0';
    char* hash = std::strchr(raw, '#');
    char* equals = std::strchr(raw, '=');
    if (equals == nullptr) continue;
    char kind = '?';
    if (hash != nullptr && hash < equals) {
      kind = hash[1];
      std::memmove(hash, equals, std::strlen(equals) + 1);
      equals = hash;
    }
    if (kind == 's') {
      char name[40] = {};
      size_t nameLength = static_cast<size_t>(equals - raw);
      if (nameLength >= sizeof(name)) continue;
      std::memcpy(name, raw, nameLength);
      name[nameLength] = '\0';
      const char* value = equals + 1;
      char wrapped[kMaxSavedDefinitionBytes + 32];
      const int written = std::snprintf(wrapped, sizeof(wrapped), "%s = simplify(%s)", name, value);
      if (written <= 0 || static_cast<size_t>(written) >= sizeof(wrapped)) continue;
      evaluateStatement(wrapped, written, context, ast, scratch);
    } else if (kind == 't') {
      continue;
    } else {
      evaluateStatement(raw, static_cast<int>(std::strlen(raw)), context, ast, scratch);
    }
  }
  return view.count > 0;
}

void saveVars(const EvalContext& context) {
  HalFile file;
  if (!Storage.openFileForWrite("CALC", kVarsPath, file)) return;
  writeText(file, "CALC1\n");
  for (int i = 0; i < context.variableCount; ++i) {
    const Variable& variable = context.variables[i];
    char name[40];
    if (variable.name[0] != '\0') {
      std::snprintf(name, sizeof(name), "%s", variable.name);
    } else {
      int length = 0;
      if (variable.symbol < 0x80) {
        name[length++] = static_cast<char>(variable.symbol);
      } else if (variable.symbol < 0x800) {
        name[length++] = static_cast<char>(0xC0 | (variable.symbol >> 6));
        name[length++] = static_cast<char>(0x80 | (variable.symbol & 0x3F));
      } else if (variable.symbol < 0x10000) {
        name[length++] = static_cast<char>(0xE0 | (variable.symbol >> 12));
        name[length++] = static_cast<char>(0x80 | ((variable.symbol >> 6) & 0x3F));
        name[length++] = static_cast<char>(0x80 | (variable.symbol & 0x3F));
      }
      name[length] = '\0';
    }
    if (name[0] == '\0') continue;
    char value[128];
    if (formatValue(variable.value, &context.workspace, value, sizeof(value), context.format) <= 0) continue;
    char kind = '?';
    switch (variable.value.kind) {
      case ValueKind::Real:
        kind = 'd';
        break;
      case ValueKind::Rational:
        kind = 'r';
        break;
      case ValueKind::Complex:
        kind = 'c';
        break;
      case ValueKind::Bool:
        kind = 'b';
        break;
      case ValueKind::List:
        kind = 'l';
        break;
      case ValueKind::Matrix:
        kind = 'm';
        break;
      case ValueKind::Unit:
        kind = 'u';
        break;
      case ValueKind::Symbolic:
        kind = 's';
        break;
      case ValueKind::Text:
        continue;
      default:
        continue;
    }
    char line[kMaxSavedDefinitionBytes + 1];
    const int written = std::snprintf(line, sizeof(line), "V %s#%c=%s\n", name, kind, value);
    if (written <= 0 || static_cast<size_t>(written) >= sizeof(line)) continue;
    writeText(file, line);
  }
  for (int i = 0; i < context.functionCount; ++i) {
    const UserFunction& function = context.functions[i];
    if (!function.used) continue;
    char line[kMaxSavedDefinitionBytes + 16];
    int used = std::snprintf(line, sizeof(line), "F %s(", function.name);
    if (used <= 0 || static_cast<size_t>(used) >= sizeof(line)) continue;
    for (int p = 0; p < function.paramCount; ++p) {
      const int written = std::snprintf(line + used, sizeof(line) - static_cast<size_t>(used), "%s%s",
                                        p == 0 ? "" : ",", function.params[p]);
      if (written <= 0 || static_cast<size_t>(written) >= sizeof(line) - static_cast<size_t>(used)) break;
      used += written;
    }
    const int written = std::snprintf(line + used, sizeof(line) - static_cast<size_t>(used), ")=%s\n", function.body);
    if (written <= 0 || static_cast<size_t>(written) >= sizeof(line) - static_cast<size_t>(used)) continue;
    writeText(file, line);
  }
}

}  // namespace calc
