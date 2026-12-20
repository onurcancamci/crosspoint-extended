#pragma once

#include <AppElf.h>
#include <StreamingJsonParser.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "SdAppCache.h"

constexpr const char* kAppStoreCatalogCachePath = "/.crosspoint/app-store.json";
constexpr const char* kAppStoreCatalogCacheTmpPath = "/.crosspoint/app-store.json.tmp";
constexpr size_t kAppStoreMaxCatalogBytes = 64 * 1024;
constexpr size_t kAppStoreMaxCatalogEntries = 64;
constexpr size_t kAppStoreMaxIdBytes = 31;
constexpr size_t kAppStoreMaxNameBytes = 47;
constexpr size_t kAppStoreMaxDownloadUrlBytes = 1024;
constexpr uint32_t kAppStoreMaxAppVersion = 65535;
constexpr const char* kAppStoreAppsDir = "/Apps";
constexpr const char* kAppStoreDataRoot = "/.crosspoint/apps";

namespace appstore {

struct CatalogApp {
  std::string id;
  std::string name;
  uint16_t version = 0;
  uint32_t requiredAbi = 0;
  uint32_t size = 0;
  std::string sha256;
  std::string downloadUrl;
};

struct Catalog {
  std::vector<CatalogApp> apps;
};

// Streaming catalog parser. The input is consumed in bounded chunks; entries
// are validated individually and invalid entries are skipped without
// invalidating the rest of the catalog. A catalog-level error (bad root,
// missing schema/apps, too many bytes/entries, truncated JSON) makes finish()
// return false.
class CatalogParser {
 public:
  CatalogParser();
  CatalogParser(const CatalogParser&) = delete;
  CatalogParser& operator=(const CatalogParser&) = delete;

  void feed(const char* data, size_t len);
  bool finish(Catalog& out);
  size_t bytesRead() const { return bytesRead_; }

 private:
  enum class Container : uint8_t { Object, Array };
  enum class Key : uint8_t {
    None,
    Schema,
    Apps,
    Id,
    Name,
    Version,
    RequiredAbi,
    Size,
    Sha256,
    DownloadUrl,
  };
  enum class FieldState : uint8_t { Missing, Valid, Invalid };
  enum class ValueKind : uint8_t { String, Number, Bool, Null };

  struct PendingEntry {
    FieldState idState = FieldState::Missing;
    FieldState nameState = FieldState::Missing;
    FieldState versionState = FieldState::Missing;
    FieldState requiredAbiState = FieldState::Missing;
    FieldState sizeState = FieldState::Missing;
    FieldState shaState = FieldState::Missing;
    FieldState downloadUrlState = FieldState::Missing;
    char id[64] = {};
    size_t idLen = 0;
    char name[128] = {};
    size_t nameLen = 0;
    char sha256[80] = {};
    size_t sha256Len = 0;
    char downloadUrl[kAppStoreMaxDownloadUrlBytes] = {};
    size_t downloadUrlLen = 0;
    uint32_t versionValue = 0;
    uint32_t requiredAbiValue = 0;
    uint32_t sizeValue = 0;
    bool invalid = false;
  };

  static void onKey(void* ctx, const char* key, size_t len);
  static void onString(void* ctx, const char* value, size_t len);
  static void onStringPrefix(void* ctx, const char* value, size_t len);
  static void onNumber(void* ctx, const char* value, size_t len);
  static void onBool(void* ctx, bool value);
  static void onNull(void* ctx);
  static void onObjectStart(void* ctx);
  static void onObjectEnd(void* ctx);
  static void onArrayStart(void* ctx);
  static void onArrayEnd(void* ctx);

  void push(Container container);
  void pop();
  bool inRootObject() const { return depth_ == 1 && stack_[0] == Container::Object && !rootClosed_; }
  bool inEntryObject() const {
    return depth_ == 3 && stack_[0] == Container::Object && stack_[1] == Container::Array &&
           stack_[2] == Container::Object && inEntry_;
  }
  bool inAppsArray() const { return depth_ == 2 && appsArrayDepth_ == 2 && stack_[1] == Container::Array; }
  void resetEntry();
  void markEntryFieldInvalid();
  void markRootError();
  void addEntry();
  void countArrayScalarEntry();
  bool fieldValueAllowed(const Key key, const bool stringValue);
  static bool parseStrictUint(const char* text, size_t len, uint32_t maxValue, uint32_t& out);
  void handleScalar(ValueKind kind, const char* text, size_t len, bool overflow);

  StreamingJsonParser parser_;
  Container stack_[40]{};
  uint8_t depth_ = 0;
  Key currentKey_ = Key::None;
  uint8_t keyDepth_ = 0;
  bool rootStarted_ = false;
  bool rootClosed_ = false;
  bool rootError_ = false;
  bool schemaSeen_ = false;
  bool schemaValid_ = false;
  bool appsArraySeen_ = false;
  bool appsArrayClosed_ = false;
  uint8_t appsArrayDepth_ = 0;
  bool inEntry_ = false;
  PendingEntry entry_;
  size_t entriesSeen_ = 0;
  size_t bytesRead_ = 0;
  bool tooLarge_ = false;
  Catalog catalog_;
};

bool isValidAppId(const std::string& id);
bool validateCatalogApp(const CatalogApp& app, std::string* reason = nullptr);

// Catalog/installed merge and status classification.
enum class AppStoreStatus : uint8_t {
  Install,
  Incompatible,
  UpdateAvailable,
  UpdateIncompatible,
  UpToDate,
  Installed,
  Unmanaged,
};

struct StoreRow {
  std::string id;
  std::string name;
  uint16_t installedVersion = 0;
  bool installed = false;
  bool hasCatalog = false;
  CatalogApp catalog;
  AppStoreStatus status = AppStoreStatus::Unmanaged;
  // Only set for invalid/unmanaged /Apps/*.bin entries.
  std::string unmanagedPath;
  // Every installed /Apps/*.bin path that belongs to this valid app id group.
  std::vector<std::string> installedPaths;
};

bool hasCompatibleUpdate(const StoreRow& row);
std::vector<StoreRow> mergeCatalogAndInstalled(const std::vector<SdAppEntry>& installed, const Catalog& catalog,
                                               uint32_t hostAbi = appruntime::kHostAbiVersion);
uint32_t countAvailableUpdates(const std::vector<SdAppEntry>& installed, const Catalog& catalog,
                               uint32_t hostAbi = appruntime::kHostAbiVersion);
const CatalogApp* findCatalogApp(const Catalog& catalog, const std::string& id);

// Path safety and delete-target helpers.
bool isSafeAppsFilePath(const std::string& path);
bool isSafeAppDataDirPath(const std::string& path);
std::string canonicalAppPath(const std::string& id);
std::string appDataDirPath(const std::string& id);
std::string appTempDownloadPath(const std::string& id);
// Returns the /Apps binary paths to remove. Unmanaged rows return only their
// own file; valid installed rows return every grouped binary. Unsafe paths are
// rejected.
std::vector<std::string> uninstallTargets(const StoreRow& row);
// Returns false (and leaves outDir empty) when the row has no safe id or is an
// unmanaged file.
bool appDataDeleteTarget(const StoreRow& row, std::string& outDir);

}  // namespace appstore
