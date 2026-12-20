#include "AppStoreStorage.h"

#include <HalStorage.h>
#include <Logging.h>
#include <mbedtls/sha256.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>
#include <vector>

#include "SdAppScanner.h"

namespace appstore {
namespace {

bool readFileAt(void* ctx, const uint32_t offset, void* buffer, const uint32_t length) {
  auto* file = static_cast<HalFile*>(ctx);
  if (file == nullptr || !file->seekSet(offset)) return false;
  return file->read(buffer, length) == static_cast<int>(length);
}

char lowerAscii(const char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

class JsonFileWriter {
 public:
  explicit JsonFileWriter(HalFile& file) : file_(file) {}

  bool raw(const char* data, const size_t len) {
    const char* cursor = data;
    size_t remaining = len;
    while (remaining > 0) {
      if (used_ == sizeof(buffer_)) {
        if (!flushBuffer()) return false;
      }
      const size_t chunk = std::min(remaining, sizeof(buffer_) - used_);
      std::memcpy(buffer_ + used_, cursor, chunk);
      used_ += chunk;
      cursor += chunk;
      remaining -= chunk;
    }
    return true;
  }

  bool raw(const char* text) { return raw(text, std::strlen(text)); }

  bool quoted(const std::string& text) {
    if (!raw("\"", 1)) return false;
    static const char hex[] = "0123456789abcdef";
    for (const char rawChar : text) {
      const unsigned char c = static_cast<unsigned char>(rawChar);
      if (c == '"' || c == '\\') {
        char escaped[2] = {'\\', static_cast<char>(c)};
        if (!raw(escaped, 2)) return false;
      } else if (c == '\b') {
        if (!raw("\\b", 2)) return false;
      } else if (c == '\f') {
        if (!raw("\\f", 2)) return false;
      } else if (c == '\n') {
        if (!raw("\\n", 2)) return false;
      } else if (c == '\r') {
        if (!raw("\\r", 2)) return false;
      } else if (c == '\t') {
        if (!raw("\\t", 2)) return false;
      } else if (c < 0x20) {
        char escaped[6] = {'\\', 'u', '0', '0', hex[(c >> 4) & 0xF], hex[c & 0xF]};
        if (!raw(escaped, 6)) return false;
      } else {
        const char byte = rawChar;
        if (!raw(&byte, 1)) return false;
      }
    }
    return raw("\"", 1);
  }

  bool flush() { return flushBuffer(); }

 private:
  bool flushBuffer() {
    if (!ok_) return false;
    if (used_ > 0) {
      if (file_.write(buffer_, used_) != used_) ok_ = false;
      used_ = 0;
    }
    return ok_;
  }

  HalFile& file_;
  char buffer_[256] = {};
  size_t used_ = 0;
  bool ok_ = true;
};

}  // namespace

bool parseCatalogFile(const char* path, Catalog& out) {
  out = {};
  if (path == nullptr || *path == '\0') return false;
  HalFile file;
  if (!Storage.openFileForRead("APPSTORE", path, file) || !file.isOpen() || file.isDirectory()) {
    LOG_ERR("APPSTORE", "Cannot open catalog file %s", path);
    return false;
  }
  const uint64_t size64 = file.fileSize64();
  if (size64 == 0 || size64 > kAppStoreMaxCatalogBytes) {
    LOG_ERR("APPSTORE", "Catalog %s is %llu bytes (max %zu)", path, static_cast<unsigned long long>(size64),
            kAppStoreMaxCatalogBytes);
    return false;
  }

  CatalogParser parser;
  uint8_t buffer[256];
  bool readOk = true;
  while (true) {
    const int read = file.read(buffer, sizeof(buffer));
    if (read < 0) {
      readOk = false;
      break;
    }
    if (read == 0) break;
    parser.feed(reinterpret_cast<const char*>(buffer), static_cast<size_t>(read));
  }
  file.close();
  if (!readOk) {
    LOG_ERR("APPSTORE", "Read error while parsing catalog %s", path);
    return false;
  }
  if (parser.bytesRead() != size64) {
    LOG_ERR("APPSTORE", "Short read while parsing catalog %s", path);
    return false;
  }
  Catalog parsed;
  if (!parser.finish(parsed)) {
    LOG_ERR("APPSTORE", "Invalid app catalog %s", path);
    return false;
  }
  out = std::move(parsed);
  return true;
}

bool loadCatalogCache(Catalog& out) {
  out = {};
  Catalog parsed;
  if (parseCatalogFile(kAppStoreCatalogCachePath, parsed)) {
    out = std::move(parsed);
    return true;
  }
  if (Storage.exists(kAppStoreCatalogCachePath)) {
    if (!Storage.remove(kAppStoreCatalogCachePath)) {
      LOG_ERR("APPSTORE", "Could not remove invalid catalog cache");
    }
  }
  return false;
}

bool saveCatalogCache(const Catalog& catalog) {
  if (!Storage.ensureDirectoryExists("/.crosspoint")) {
    LOG_ERR("APPSTORE", "Cannot create /.crosspoint for catalog cache");
    return false;
  }
  Storage.remove(kAppStoreCatalogCacheTmpPath);
  HalFile file = Storage.open(kAppStoreCatalogCacheTmpPath, O_WRONLY | O_CREAT | O_TRUNC);
  if (!file || !file.isOpen() || file.isDirectory()) {
    LOG_ERR("APPSTORE", "Cannot open catalog cache temp file");
    return false;
  }

  bool ok = true;
  {
    JsonFileWriter writer(file);
    ok = writer.raw("{\"schema\":1,\"apps\":[");
    bool first = true;
    for (const CatalogApp& app : catalog.apps) {
      CatalogApp normalized = app;
      for (char& c : normalized.sha256) c = lowerAscii(c);
      if (!validateCatalogApp(normalized)) {
        LOG_ERR("APPSTORE", "Dropping invalid catalog entry while saving cache");
        continue;
      }
      if (!first) ok = ok && writer.raw(",", 1);
      first = false;
      ok = ok && writer.raw("{\"id\":", 6) && writer.quoted(normalized.id);
      ok = ok && writer.raw(",\"name\":", 8) && writer.quoted(normalized.name);
      char number[64];
      std::snprintf(number, sizeof(number), ",\"version\":%u", static_cast<unsigned>(normalized.version));
      ok = ok && writer.raw(number, std::strlen(number));
      std::snprintf(number, sizeof(number), ",\"required_abi\":%lu",
                    static_cast<unsigned long>(normalized.requiredAbi));
      ok = ok && writer.raw(number, std::strlen(number));
      std::snprintf(number, sizeof(number), ",\"size\":%lu", static_cast<unsigned long>(normalized.size));
      ok = ok && writer.raw(number, std::strlen(number));
      ok = ok && writer.raw(",\"sha256\":", 10) && writer.quoted(normalized.sha256);
      ok = ok && writer.raw(",\"download_url\":", 16) && writer.quoted(normalized.downloadUrl);
      ok = ok && writer.raw("}", 1);
      if (!ok) break;
    }
    ok = ok && writer.raw("]}\n", 3);
    ok = ok && writer.flush();
  }
  file.flush();
  const bool closed = file.close();
  if (!ok || !closed) {
    Storage.remove(kAppStoreCatalogCacheTmpPath);
    LOG_ERR("APPSTORE", "Failed to write catalog cache temp file");
    return false;
  }
  if (!Storage.replaceFile(kAppStoreCatalogCacheTmpPath, kAppStoreCatalogCachePath)) {
    Storage.remove(kAppStoreCatalogCacheTmpPath);
    LOG_ERR("APPSTORE", "Failed to replace catalog cache");
    return false;
  }
  return true;
}

bool computeFileSha256Hex(const char* path, std::string& outHex) {
  outHex.clear();
  if (path == nullptr) return false;
  HalFile file = Storage.open(path, O_RDONLY);
  if (!file || !file.isOpen() || file.isDirectory()) return false;

  mbedtls_sha256_context ctx;
  mbedtls_sha256_init(&ctx);
  bool ok = mbedtls_sha256_starts(&ctx, 0) == 0;
  uint8_t buffer[256];
  while (ok) {
    const int read = file.read(buffer, sizeof(buffer));
    if (read < 0) {
      ok = false;
      break;
    }
    if (read == 0) break;
    if (mbedtls_sha256_update(&ctx, buffer, static_cast<size_t>(read)) != 0) {
      ok = false;
      break;
    }
  }
  file.close();

  uint8_t digest[32] = {};
  if (ok && mbedtls_sha256_finish(&ctx, digest) != 0) ok = false;
  mbedtls_sha256_free(&ctx);
  if (!ok) return false;

  static const char hexDigits[] = "0123456789abcdef";
  char hex[65];
  for (size_t i = 0; i < sizeof(digest); ++i) {
    hex[i * 2] = hexDigits[(digest[i] >> 4) & 0xF];
    hex[i * 2 + 1] = hexDigits[digest[i] & 0xF];
  }
  hex[64] = '\0';
  outHex.assign(hex, 64);
  return true;
}

AppVerifyError verifyAppFile(const char* path, const CatalogApp& entry, appruntime::AppMetadata* metadataOut) {
  if (path == nullptr || !validateCatalogApp(entry)) return AppVerifyError::InvalidMetadata;

  {
    HalFile file = Storage.open(path, O_RDONLY);
    if (!file || !file.isOpen() || file.isDirectory()) return AppVerifyError::OpenFailed;
    const uint64_t size64 = file.fileSize64();
    if (size64 != entry.size || size64 == 0 || size64 > appruntime::kMaxAppFileBytes) {
      LOG_ERR("APPSTORE", "Size mismatch for %s: got %llu expected %lu", path, static_cast<unsigned long long>(size64),
              static_cast<unsigned long>(entry.size));
      return AppVerifyError::SizeMismatch;
    }
    file.close();
  }

  std::string actualSha;
  if (!computeFileSha256Hex(path, actualSha)) return AppVerifyError::OpenFailed;
  bool sameSha = actualSha.size() == entry.sha256.size();
  for (size_t i = 0; sameSha && i < actualSha.size(); ++i) {
    if (actualSha[i] != lowerAscii(entry.sha256[i])) sameSha = false;
  }
  if (!sameSha) {
    LOG_ERR("APPSTORE", "SHA-256 mismatch for %s: got %s expected %s", path, actualSha.c_str(), entry.sha256.c_str());
    return AppVerifyError::ShaMismatch;
  }

  HalFile file = Storage.open(path, O_RDONLY);
  if (!file || !file.isOpen() || file.isDirectory()) return AppVerifyError::OpenFailed;
  appruntime::AppFileReader reader{&file, file.fileSize64(), &readFileAt};
  appruntime::AppMetadata metadata{};
  appruntime::AppErrorInfo error{};
  if (!appruntime::parseMetadataFromReader(reader, metadata, error)) {
    LOG_ERR("APPSTORE", "Invalid metadata in %s: %s", path, appruntime::errorName(error.error));
    return AppVerifyError::InvalidMetadata;
  }
  file.close();

  if (std::strcmp(metadata.id, entry.id.c_str()) != 0 || metadata.appVersion != entry.version ||
      metadata.requiredAbi != entry.requiredAbi) {
    LOG_ERR("APPSTORE", "Metadata mismatch for %s: id=%s version=%u abi=%lu", path, metadata.id,
            static_cast<unsigned>(metadata.appVersion), static_cast<unsigned long>(metadata.requiredAbi));
    return AppVerifyError::MetadataMismatch;
  }
  if (metadata.requiredAbi == 0 || metadata.requiredAbi > appruntime::kHostAbiVersion) {
    LOG_ERR("APPSTORE", "Incompatible ABI for %s: %lu > %lu", path, static_cast<unsigned long>(metadata.requiredAbi),
            static_cast<unsigned long>(appruntime::kHostAbiVersion));
    return AppVerifyError::IncompatibleAbi;
  }
  if (metadataOut != nullptr) *metadataOut = metadata;
  return AppVerifyError::Ok;
}

void cleanupStaleAppStoreTemps() {
  HalFile dir = Storage.open("/Apps");
  if (!dir || !dir.isOpen() || !dir.isDirectory()) return;
  dir.rewindDirectory();
  char name[128];
  for (HalFile entry = dir.openNextFile(); entry; entry = dir.openNextFile()) {
    if (entry.isDirectory()) continue;
    const size_t len = entry.getName(name, sizeof(name));
    if (len < 11 || std::strncmp(name, ".appstore-", 10) != 0) continue;
    std::string path = "/Apps/";
    path.append(name, len);
    if (!Storage.remove(path.c_str())) {
      LOG_ERR("APPSTORE", "Could not remove stale temp file %s", path.c_str());
    } else {
      LOG_DBG("APPSTORE", "Removed stale temp file %s", path.c_str());
    }
  }
}

void cleanupDuplicateAppBinaries(const std::string& id, const std::string& canonicalPath) {
  if (!isValidAppId(id)) return;
  std::vector<SdAppListingEntry> listing;
  if (listSdApps(listing) != SdAppsListStatus::Ok) return;
  std::vector<SdAppEntry> entries;
  scanSdApps(listing, entries);
  for (const SdAppEntry& entry : entries) {
    if (!entry.metadataValid || entry.appId != id || entry.path == canonicalPath) continue;
    if (!Storage.remove(entry.path.c_str())) {
      LOG_ERR("APPSTORE", "Could not remove duplicate app binary %s", entry.path.c_str());
    } else {
      LOG_DBG("APPSTORE", "Removed duplicate app binary %s", entry.path.c_str());
    }
  }
}

}  // namespace appstore
