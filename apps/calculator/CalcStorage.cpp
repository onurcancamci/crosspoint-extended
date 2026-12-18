#include "CalcStorage.h"

#include <crosspoint_apps/cp_app.h>

#include <cstdio>
#include <cstring>
#include <string>

#include "CalcEngine.h"
#include "CalcEval.h"
#include "CalcFormat.h"
#include "CalcStorageFormat.h"

namespace calc {
namespace {

constexpr char kStateDir[] = "/.crosspoint/apps/calculator";
constexpr char kConfigPath[] = "/.crosspoint/apps/calculator/calc.cfg";
constexpr char kHistoryPath[] = "/.crosspoint/apps/calculator/calc.hist";
constexpr char kVarsPath[] = "/.crosspoint/apps/calculator/calc.vars";
constexpr int kHistoryReadCap = 32768;

void writeText(cp_file_t file, const char* text) {
  if (text == nullptr) return;
  cp_storage_write(file, text, static_cast<uint32_t>(std::strlen(text)));
}

bool readFileText(const char* path, const size_t cap, std::string& out, bool& exists) {
  out.clear();
  exists = false;
  cp_file_t file = cp_storage_open_path(path, CP_STORAGE_READ);
  if (file == CP_FILE_INVALID) return false;
  exists = true;
  const int32_t size = cp_storage_size(file);
  if (size <= 0 || static_cast<uint32_t>(size) > cap) {
    cp_storage_close(file);
    return false;
  }
  out.resize(static_cast<size_t>(size));
  const int32_t read = cp_storage_read(file, out.data(), static_cast<uint32_t>(size));
  cp_storage_close(file);
  return read == size && !out.empty();
}

}  // namespace

void ensureStorage() { cp_storage_mkdir(kStateDir); }

bool loadConfig(CalcConfig& config) {
  config = CalcConfig{};
  std::string saved;
  bool exists = false;
  if (!readFileText(kConfigPath, 160, saved, exists) || saved.empty()) return false;
  return parseConfigText(saved.c_str(), config);
}

void saveConfig(const CalcConfig& config) {
  char line[128];
  if (formatConfigText(config, line, sizeof(line)) == 0) return;
  cp_file_t file = cp_storage_open_path(kConfigPath, CP_STORAGE_WRITE);
  if (file == CP_FILE_INVALID) return;
  writeText(file, line);
  cp_storage_close(file);
}

int loadHistory(HistoryEntry* entries, const int capacity) {
  if (entries == nullptr || capacity <= 0) return 0;
  std::string saved;
  bool exists = false;
  if (!readFileText(kHistoryPath, kHistoryReadCap, saved, exists)) return exists ? -1 : 0;
  size_t header = 5;
  if (saved.size() < header || std::memcmp(saved.data(), "CALC1", header) != 0) return -1;
  if (header < saved.size() && saved[header] == '\r') ++header;
  if (header >= saved.size() || saved[header] != '\n') return -1;
  return parseHistoryText(saved.data(), saved.size(), entries, capacity);
}

void saveHistory(const HistoryEntry* entries, const int count) {
  if (entries == nullptr && count > 0) return;
  cp_file_t file = cp_storage_open_path(kHistoryPath, CP_STORAGE_WRITE);
  if (file == CP_FILE_INVALID) return;
  writeText(file, "CALC1\n");
  for (int i = 0; i < count && i < kMaxHistoryEntries; ++i) {
    writeText(file, entries[i].expression);
    writeText(file, "\t");
    writeText(file, entries[i].result);
    writeText(file, "\n");
  }
  cp_storage_close(file);
}

bool loadVars(EvalContext& context, Ast& ast, EngineResult& scratch) {
  std::string saved;
  bool exists = false;
  if (!readFileText(kVarsPath, 24576, saved, exists) || saved.empty()) return false;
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
  cp_file_t file = cp_storage_open_path(kVarsPath, CP_STORAGE_WRITE);
  if (file == CP_FILE_INVALID) return;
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
  cp_storage_close(file);
}

}  // namespace calc
