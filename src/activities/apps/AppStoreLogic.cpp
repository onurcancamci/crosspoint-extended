#include "AppStoreLogic.h"

#include <Logging.h>
#include <StreamingJsonParser.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <limits>
#include <utility>

namespace appstore {
namespace {

bool isUpperAscii(const char c) { return c >= 'A' && c <= 'Z'; }
bool isDigit(const char c) { return c >= '0' && c <= '9'; }
bool isHex(const char c) { return isDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
char lowerAscii(const char c) { return isUpperAscii(c) ? static_cast<char>(c - 'A' + 'a') : c; }

bool isSafeRelativeComponent(const std::string& name) {
  if (name.empty() || name == "." || name == "..") return false;
  for (const char c : name) {
    const unsigned char uc = static_cast<unsigned char>(c);
    if (c == '/' || c == '\\' || uc < 0x20 || uc == 0x7F) return false;
  }
  return true;
}

bool caseInsensitiveNameLess(const std::string& a, const std::string& b) {
  const size_t n = std::min(a.size(), b.size());
  for (size_t i = 0; i < n; ++i) {
    const unsigned char ca = static_cast<unsigned char>(lowerAscii(a[i]));
    const unsigned char cb = static_cast<unsigned char>(lowerAscii(b[i]));
    if (ca != cb) return ca < cb;
  }
  if (a.size() != b.size()) return a.size() < b.size();
  return a < b;
}

std::string basenameOf(const std::string& path) {
  const size_t slash = path.rfind('/');
  return slash == std::string::npos ? path : path.substr(slash + 1);
}

}  // namespace

bool isValidAppId(const std::string& id) {
  if (id.empty() || id.size() > kAppStoreMaxIdBytes || id == "." || id == "..") return false;
  for (const char c : id) {
    const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || isDigit(c) || c == '-' || c == '_' || c == '.';
    if (!ok) return false;
  }
  return true;
}

bool validateCatalogApp(const CatalogApp& app, std::string* reason) {
  const auto fail = [reason](const char* why) {
    if (reason != nullptr) *reason = why;
    return false;
  };
  if (!isValidAppId(app.id)) return fail("invalid id");
  if (app.name.empty() || app.name.size() > kAppStoreMaxNameBytes) return fail("invalid name");
  if (app.name.find('\0') != std::string::npos) return fail("invalid name");
  if (app.version == 0) return fail("invalid version");
  if (app.requiredAbi == 0) return fail("invalid required_abi");
  if (app.size == 0 || app.size > appruntime::kMaxAppFileBytes) return fail("invalid size");
  if (app.sha256.size() != 64) return fail("invalid sha256");
  for (const char c : app.sha256) {
    if (!isHex(c)) return fail("invalid sha256");
  }
  if (app.sha256.find('\0') != std::string::npos) return fail("invalid sha256");
  if (app.downloadUrl.size() <= 8 || app.downloadUrl.compare(0, 8, "https://") != 0)
    return fail("download_url must be an absolute https URL");
  if (app.downloadUrl.size() > kAppStoreMaxDownloadUrlBytes) return fail("download_url too long");
  for (const char c : app.downloadUrl) {
    const unsigned char uc = static_cast<unsigned char>(c);
    if (uc <= 0x20 || uc == 0x7F) return fail("download_url contains invalid characters");
  }
  return true;
}

// --- Streaming parser -------------------------------------------------------

CatalogParser::CatalogParser()
    : parser_(JsonCallbacks{this, &CatalogParser::onKey, &CatalogParser::onString, &CatalogParser::onNumber,
                            &CatalogParser::onBool, &CatalogParser::onNull, &CatalogParser::onObjectStart,
                            &CatalogParser::onObjectEnd, &CatalogParser::onArrayStart, &CatalogParser::onArrayEnd,
                            &CatalogParser::onStringPrefix}) {}

void CatalogParser::feed(const char* data, size_t len) {
  if (data == nullptr || len == 0) return;
  bytesRead_ += len;
  if (bytesRead_ > kAppStoreMaxCatalogBytes) {
    tooLarge_ = true;
    return;
  }
  for (size_t i = 0; i < len; ++i) {
    const char c = data[i];
    if (rootClosed_) {
      if (c != ' ' && c != '\t' && c != '\r' && c != '\n') rootError_ = true;
      continue;
    }
    parser_.feed(&c, 1);
    if (parser_.hasError()) rootError_ = true;
  }
}

bool CatalogParser::finish(Catalog& out) {
  out.apps.clear();
  const bool parserOk = !parser_.hasError();
  const bool ok = !tooLarge_ && !rootError_ && parserOk && rootStarted_ && rootClosed_ && depth_ == 0 && schemaValid_ &&
                  appsArraySeen_ && appsArrayClosed_;
  if (!ok) return false;
  out = std::move(catalog_);
  return true;
}

void CatalogParser::push(const Container container) {
  if (depth_ >= 40) {
    rootError_ = true;
    return;
  }
  stack_[depth_++] = container;
}

void CatalogParser::pop() {
  if (depth_ > 0) --depth_;
}

void CatalogParser::markRootError() { rootError_ = true; }

void CatalogParser::resetEntry() { entry_ = PendingEntry{}; }

void CatalogParser::markEntryFieldInvalid() {
  entry_.invalid = true;
  switch (currentKey_) {
    case Key::Id:
      entry_.idState = FieldState::Invalid;
      break;
    case Key::Name:
      entry_.nameState = FieldState::Invalid;
      break;
    case Key::Version:
      entry_.versionState = FieldState::Invalid;
      break;
    case Key::RequiredAbi:
      entry_.requiredAbiState = FieldState::Invalid;
      break;
    case Key::Size:
      entry_.sizeState = FieldState::Invalid;
      break;
    case Key::Sha256:
      entry_.shaState = FieldState::Invalid;
      break;
    case Key::DownloadUrl:
      entry_.downloadUrlState = FieldState::Invalid;
      break;
    default:
      break;
  }
}

void CatalogParser::countArrayScalarEntry() {
  ++entriesSeen_;
  if (entriesSeen_ > kAppStoreMaxCatalogEntries) rootError_ = true;
  LOG_ERR("APPSTORE", "Skipping non-object catalog entry at index %zu", entriesSeen_ - 1);
}

bool CatalogParser::parseStrictUint(const char* text, const size_t len, const uint32_t maxValue, uint32_t& out) {
  if (text == nullptr || len == 0 || len > 10) return false;
  uint64_t value = 0;
  for (size_t i = 0; i < len; ++i) {
    if (!isDigit(text[i])) return false;
    value = value * 10 + static_cast<unsigned>(text[i] - '0');
    if (value > maxValue) return false;
  }
  out = static_cast<uint32_t>(value);
  return true;
}

void CatalogParser::addEntry() {
  if (entry_.invalid) {
    LOG_ERR("APPSTORE", "Skipping malformed catalog entry");
    return;
  }
  if (entry_.idState != FieldState::Valid || entry_.nameState != FieldState::Valid ||
      entry_.versionState != FieldState::Valid || entry_.requiredAbiState != FieldState::Valid ||
      entry_.sizeState != FieldState::Valid || entry_.shaState != FieldState::Valid ||
      entry_.downloadUrlState != FieldState::Valid) {
    LOG_ERR("APPSTORE", "Skipping incomplete catalog entry");
    return;
  }
  if (entry_.idLen == 0 || entry_.nameLen == 0 || entry_.sha256Len != 64 || entry_.downloadUrlLen == 0) return;

  CatalogApp app;
  app.id.assign(entry_.id, entry_.idLen);
  app.name.assign(entry_.name, entry_.nameLen);
  app.version = static_cast<uint16_t>(entry_.versionValue);
  app.requiredAbi = entry_.requiredAbiValue;
  app.size = entry_.sizeValue;
  app.sha256.assign(entry_.sha256, entry_.sha256Len);
  for (char& c : app.sha256) c = lowerAscii(c);
  app.downloadUrl.assign(entry_.downloadUrl, entry_.downloadUrlLen);

  std::string why;
  if (!validateCatalogApp(app, &why)) {
    LOG_ERR("APPSTORE", "Skipping invalid catalog entry %s: %s", app.id.c_str(), why.c_str());
    return;
  }
  for (const CatalogApp& existing : catalog_.apps) {
    if (existing.id == app.id) {
      LOG_ERR("APPSTORE", "Skipping duplicate catalog id %s", app.id.c_str());
      return;
    }
  }
  catalog_.apps.push_back(std::move(app));
}

void CatalogParser::onKey(void* ctx, const char* key, const size_t len) {
  auto* self = static_cast<CatalogParser*>(ctx);
  self->currentKey_ = Key::None;
  self->keyDepth_ = self->depth_;
  if (self->inRootObject()) {
    if (len == 6 && std::memcmp(key, "schema", 6) == 0)
      self->currentKey_ = Key::Schema;
    else if (len == 4 && std::memcmp(key, "apps", 4) == 0)
      self->currentKey_ = Key::Apps;
    return;
  }
  if (self->inEntryObject()) {
    if (len == 2 && std::memcmp(key, "id", 2) == 0)
      self->currentKey_ = Key::Id;
    else if (len == 4 && std::memcmp(key, "name", 4) == 0)
      self->currentKey_ = Key::Name;
    else if (len == 7 && std::memcmp(key, "version", 7) == 0)
      self->currentKey_ = Key::Version;
    else if (len == 12 && std::memcmp(key, "required_abi", 12) == 0)
      self->currentKey_ = Key::RequiredAbi;
    else if (len == 4 && std::memcmp(key, "size", 4) == 0)
      self->currentKey_ = Key::Size;
    else if (len == 6 && std::memcmp(key, "sha256", 6) == 0)
      self->currentKey_ = Key::Sha256;
    else if (len == 12 && std::memcmp(key, "download_url", 12) == 0)
      self->currentKey_ = Key::DownloadUrl;
  }
}

void CatalogParser::onObjectStart(void* ctx) {
  auto* self = static_cast<CatalogParser*>(ctx);
  if (self->depth_ == 0) {
    if (self->rootStarted_) self->rootError_ = true;
    self->rootStarted_ = true;
    self->currentKey_ = Key::None;
    self->push(Container::Object);
    return;
  }
  if (self->inRootObject()) {
    if (self->currentKey_ == Key::Schema || self->currentKey_ == Key::Apps) self->rootError_ = true;
    self->currentKey_ = Key::None;
    self->push(Container::Object);
    return;
  }
  if (self->inEntryObject()) {
    if (self->currentKey_ != Key::None) self->markEntryFieldInvalid();
    self->currentKey_ = Key::None;
    self->push(Container::Object);
    return;
  }
  if (self->inAppsArray()) {
    ++self->entriesSeen_;
    if (self->entriesSeen_ > kAppStoreMaxCatalogEntries) self->rootError_ = true;
    self->resetEntry();
    self->inEntry_ = true;
    self->currentKey_ = Key::None;
    self->push(Container::Object);
    return;
  }
  self->currentKey_ = Key::None;
  self->push(Container::Object);
}

void CatalogParser::onObjectEnd(void* ctx) {
  auto* self = static_cast<CatalogParser*>(ctx);
  if (self->depth_ == 0) {
    self->rootError_ = true;
    return;
  }
  if (self->depth_ == 3 && self->inEntryObject()) {
    self->addEntry();
    self->inEntry_ = false;
    self->currentKey_ = Key::None;
  }
  if (self->depth_ == 2 && self->appsArrayDepth_ == 2 && self->stack_[1] == Container::Array) {
    self->appsArrayClosed_ = true;
    self->appsArrayDepth_ = 0;
  }
  if (self->depth_ == 1 && self->stack_[0] == Container::Object && self->rootStarted_) {
    self->rootClosed_ = true;
    self->currentKey_ = Key::None;
  }
  self->pop();
}

void CatalogParser::onArrayStart(void* ctx) {
  auto* self = static_cast<CatalogParser*>(ctx);
  if (self->depth_ == 0) {
    self->rootError_ = true;
    self->push(Container::Array);
    return;
  }
  if (self->inRootObject()) {
    if (self->currentKey_ == Key::Apps && self->keyDepth_ == 1) {
      if (self->appsArraySeen_) self->rootError_ = true;
      self->appsArraySeen_ = true;
      self->appsArrayClosed_ = false;
      self->appsArrayDepth_ = static_cast<uint8_t>(self->depth_ + 1);
      self->currentKey_ = Key::None;
      self->push(Container::Array);
      return;
    }
    if (self->currentKey_ == Key::Schema && self->keyDepth_ == 1) self->rootError_ = true;
    self->currentKey_ = Key::None;
    self->push(Container::Array);
    return;
  }
  if (self->inEntryObject()) {
    if (self->currentKey_ != Key::None) self->markEntryFieldInvalid();
    self->currentKey_ = Key::None;
    self->push(Container::Array);
    return;
  }
  if (self->inAppsArray()) {
    self->countArrayScalarEntry();
    self->currentKey_ = Key::None;
    self->push(Container::Array);
    return;
  }
  self->currentKey_ = Key::None;
  self->push(Container::Array);
}

void CatalogParser::onArrayEnd(void* ctx) {
  auto* self = static_cast<CatalogParser*>(ctx);
  if (self->depth_ == 0) {
    self->rootError_ = true;
    return;
  }
  if (self->depth_ == 2 && self->appsArrayDepth_ == 2 && self->stack_[1] == Container::Array) {
    self->appsArrayClosed_ = true;
    self->appsArrayDepth_ = 0;
  }
  self->currentKey_ = Key::None;
  self->pop();
}

void CatalogParser::onString(void* ctx, const char* value, const size_t len) {
  static_cast<CatalogParser*>(ctx)->handleScalar(ValueKind::String, value, len, false);
}

void CatalogParser::onStringPrefix(void* ctx, const char* value, const size_t len) {
  static_cast<CatalogParser*>(ctx)->handleScalar(ValueKind::String, value, len, true);
}

void CatalogParser::onNumber(void* ctx, const char* value, const size_t len) {
  static_cast<CatalogParser*>(ctx)->handleScalar(ValueKind::Number, value, len, false);
}

void CatalogParser::onBool(void* ctx, const bool) {
  static_cast<CatalogParser*>(ctx)->handleScalar(ValueKind::Bool, nullptr, 0, false);
}

void CatalogParser::onNull(void* ctx) {
  static_cast<CatalogParser*>(ctx)->handleScalar(ValueKind::Null, nullptr, 0, false);
}

void CatalogParser::handleScalar(const ValueKind kind, const char* text, const size_t len, const bool overflow) {
  if (depth_ == 0) {
    rootError_ = true;
    return;
  }
  if (inRootObject()) {
    if (keyDepth_ != depth_) return;
    if (currentKey_ == Key::Schema) {
      schemaSeen_ = true;
      uint32_t value = 0;
      if (kind == ValueKind::Number && !overflow && parseStrictUint(text, len, 1, value) && value == 1) {
        schemaValid_ = true;
      } else {
        schemaValid_ = false;
        rootError_ = true;
      }
    } else if (currentKey_ == Key::Apps) {
      rootError_ = true;
    }
    currentKey_ = Key::None;
    return;
  }
  if (inEntryObject()) {
    if (keyDepth_ != depth_ || currentKey_ == Key::None) return;
    const Key key = currentKey_;
    currentKey_ = Key::None;
    if (key == Key::Id || key == Key::Name || key == Key::Sha256 || key == Key::DownloadUrl) {
      if (kind != ValueKind::String || overflow || text == nullptr) {
        markEntryFieldInvalid();
        entry_.invalid = true;
        return;
      }
      char* dst = nullptr;
      size_t* dstLen = nullptr;
      size_t capacity = 0;
      if (key == Key::Id) {
        dst = entry_.id;
        dstLen = &entry_.idLen;
        capacity = sizeof(entry_.id);
      } else if (key == Key::Name) {
        dst = entry_.name;
        dstLen = &entry_.nameLen;
        capacity = sizeof(entry_.name);
      } else if (key == Key::Sha256) {
        dst = entry_.sha256;
        dstLen = &entry_.sha256Len;
        capacity = sizeof(entry_.sha256);
      } else {
        dst = entry_.downloadUrl;
        dstLen = &entry_.downloadUrlLen;
        capacity = sizeof(entry_.downloadUrl);
      }
      if (len >= capacity) {
        entry_.invalid = true;
        if (key == Key::Id) entry_.idState = FieldState::Invalid;
        if (key == Key::Name) entry_.nameState = FieldState::Invalid;
        if (key == Key::Sha256) entry_.shaState = FieldState::Invalid;
        if (key == Key::DownloadUrl) entry_.downloadUrlState = FieldState::Invalid;
        return;
      }
      if (len > 0) std::memcpy(dst, text, len);
      dst[len] = '\0';
      *dstLen = len;
      switch (key) {
        case Key::Id:
          entry_.idState = FieldState::Valid;
          break;
        case Key::Name:
          entry_.nameState = FieldState::Valid;
          break;
        case Key::Sha256:
          entry_.shaState = FieldState::Valid;
          break;
        case Key::DownloadUrl:
          entry_.downloadUrlState = FieldState::Valid;
          break;
        default:
          break;
      }
      return;
    }
    if (key == Key::Version || key == Key::RequiredAbi || key == Key::Size) {
      if (kind != ValueKind::Number || overflow) {
        markEntryFieldInvalid();
        entry_.invalid = true;
        return;
      }
      const uint32_t maxValue = key == Key::Version       ? kAppStoreMaxAppVersion
                                : key == Key::RequiredAbi ? std::numeric_limits<uint32_t>::max()
                                                          : static_cast<uint32_t>(appruntime::kMaxAppFileBytes);
      uint32_t value = 0;
      if (!parseStrictUint(text, len, maxValue, value)) {
        markEntryFieldInvalid();
        entry_.invalid = true;
        return;
      }
      if (key == Key::Version) {
        entry_.versionValue = value;
        entry_.versionState = FieldState::Valid;
      } else if (key == Key::RequiredAbi) {
        entry_.requiredAbiValue = value;
        entry_.requiredAbiState = FieldState::Valid;
      } else {
        entry_.sizeValue = value;
        entry_.sizeState = FieldState::Valid;
      }
      return;
    }
    return;
  }
  if (inAppsArray()) {
    countArrayScalarEntry();
    currentKey_ = Key::None;
    return;
  }
  // Scalar inside an ignored nested object/array.
  currentKey_ = Key::None;
}

// --- Merge / status --------------------------------------------------------

bool hasCompatibleUpdate(const StoreRow& row) { return row.status == AppStoreStatus::UpdateAvailable; }

const CatalogApp* findCatalogApp(const Catalog& catalog, const std::string& id) {
  for (const CatalogApp& app : catalog.apps) {
    if (app.id == id) return &app;
  }
  return nullptr;
}

std::vector<StoreRow> mergeCatalogAndInstalled(const std::vector<SdAppEntry>& installed, const Catalog& catalog,
                                               const uint32_t hostAbi) {
  struct InstalledGroup {
    std::vector<const SdAppEntry*> files;
  };
  std::vector<StoreRow> rows;
  std::vector<InstalledGroup> groups;
  std::vector<std::string> groupIds;

  const auto findGroup = [&](const std::string& id) -> int {
    for (size_t i = 0; i < groupIds.size(); ++i) {
      if (groupIds[i] == id) return static_cast<int>(i);
    }
    return -1;
  };

  for (const SdAppEntry& entry : installed) {
    if (!entry.metadataValid || !isValidAppId(entry.appId)) {
      StoreRow row;
      row.name = basenameOf(entry.path);
      row.status = AppStoreStatus::Unmanaged;
      row.unmanagedPath = entry.path;
      rows.push_back(std::move(row));
      continue;
    }
    if (!isSafeAppsFilePath(entry.path)) continue;
    int index = findGroup(entry.appId);
    if (index < 0) {
      index = static_cast<int>(groups.size());
      groups.push_back(InstalledGroup{});
      groupIds.push_back(entry.appId);
    }
    groups[static_cast<size_t>(index)].files.push_back(&entry);
  }

  std::vector<bool> groupUsed(groups.size(), false);
  for (const CatalogApp& app : catalog.apps) {
    if (!validateCatalogApp(app)) continue;
    const int groupIndex = findGroup(app.id);
    StoreRow row;
    row.id = app.id;
    row.hasCatalog = true;
    row.catalog = app;
    if (groupIndex >= 0) {
      groupUsed[static_cast<size_t>(groupIndex)] = true;
      const auto& files = groups[static_cast<size_t>(groupIndex)].files;
      row.installed = true;
      const SdAppEntry* best = nullptr;
      for (const SdAppEntry* file : files) {
        row.installedPaths.push_back(file->path);
        if (best == nullptr || file->appVersion > best->appVersion ||
            (file->appVersion == best->appVersion && file->path < best->path)) {
          best = file;
        }
      }
      row.installedVersion = best != nullptr ? best->appVersion : 0;
      row.name = best != nullptr && !best->displayName.empty() ? best->displayName : app.name;
      if (app.version > row.installedVersion) {
        row.status = app.requiredAbi <= hostAbi ? AppStoreStatus::UpdateAvailable : AppStoreStatus::UpdateIncompatible;
      } else {
        row.status = AppStoreStatus::UpToDate;
      }
    } else {
      row.name = app.name;
      row.status = app.requiredAbi <= hostAbi ? AppStoreStatus::Install : AppStoreStatus::Incompatible;
    }
    rows.push_back(std::move(row));
  }

  for (size_t i = 0; i < groups.size(); ++i) {
    if (groupUsed[i]) continue;
    const auto& files = groups[i].files;
    if (files.empty()) continue;
    StoreRow row;
    row.id = groupIds[i];
    row.installed = true;
    row.status = AppStoreStatus::Installed;
    const SdAppEntry* best = nullptr;
    for (const SdAppEntry* file : files) {
      row.installedPaths.push_back(file->path);
      if (best == nullptr || file->appVersion > best->appVersion ||
          (file->appVersion == best->appVersion && file->path < best->path)) {
        best = file;
      }
    }
    row.installedVersion = best != nullptr ? best->appVersion : 0;
    row.name = best != nullptr && !best->displayName.empty() ? best->displayName : row.id;
    rows.push_back(std::move(row));
  }

  std::sort(rows.begin(), rows.end(), [](const StoreRow& a, const StoreRow& b) {
    if (caseInsensitiveNameLess(a.name, b.name)) return true;
    if (caseInsensitiveNameLess(b.name, a.name)) return false;
    if (a.id != b.id) return a.id < b.id;
    return a.unmanagedPath < b.unmanagedPath;
  });
  return rows;
}

uint32_t countAvailableUpdates(const std::vector<SdAppEntry>& installed, const Catalog& catalog,
                               const uint32_t hostAbi) {
  const std::vector<StoreRow> rows = mergeCatalogAndInstalled(installed, catalog, hostAbi);
  uint32_t count = 0;
  for (const StoreRow& row : rows) {
    if (hasCompatibleUpdate(row)) ++count;
  }
  return count;
}

// --- Paths and delete targets ----------------------------------------------

bool isSafeAppsFilePath(const std::string& path) {
  constexpr size_t prefixLen = 6;  // "/Apps/"
  if (path.size() <= prefixLen || path.size() > kSdAppMaxPathBytes) return false;
  if (path.compare(0, prefixLen, "/Apps/") != 0) return false;
  const std::string filename = path.substr(prefixLen);
  return isSafeRelativeComponent(filename);
}

bool isSafeAppDataDirPath(const std::string& path) {
  const std::string prefix = std::string(kAppStoreDataRoot) + "/";
  if (path.size() <= prefix.size() || path.compare(0, prefix.size(), prefix) != 0) return false;
  const std::string id = path.substr(prefix.size());
  return isValidAppId(id);
}

std::string canonicalAppPath(const std::string& id) {
  if (!isValidAppId(id)) return {};
  std::string path = "/Apps/";
  path += id;
  path += ".bin";
  return path;
}

std::string appDataDirPath(const std::string& id) {
  if (!isValidAppId(id)) return {};
  std::string path = kAppStoreDataRoot;
  path += "/";
  path += id;
  return path;
}

std::string appTempDownloadPath(const std::string& id) {
  if (!isValidAppId(id)) return {};
  std::string path = "/Apps/.appstore-";
  path += id;
  path += ".tmp";
  return path;
}

std::vector<std::string> uninstallTargets(const StoreRow& row) {
  std::vector<std::string> targets;
  if (row.status == AppStoreStatus::Unmanaged) {
    if (isSafeAppsFilePath(row.unmanagedPath)) targets.push_back(row.unmanagedPath);
    return targets;
  }
  if (!row.installed || !isValidAppId(row.id)) return targets;
  for (const std::string& path : row.installedPaths) {
    if (isSafeAppsFilePath(path)) targets.push_back(path);
  }
  return targets;
}

bool appDataDeleteTarget(const StoreRow& row, std::string& outDir) {
  outDir.clear();
  if (row.status == AppStoreStatus::Unmanaged || !row.installed || !isValidAppId(row.id)) return false;
  const std::string dir = appDataDirPath(row.id);
  if (!isSafeAppDataDirPath(dir)) return false;
  outDir = dir;
  return true;
}

}  // namespace appstore
