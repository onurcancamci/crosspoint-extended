#include "SdAppScanner.h"

#include <AppElf.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>

#include <utility>

namespace {
bool readFileAt(void* ctx, const uint32_t offset, void* buffer, const uint32_t length) {
  auto* file = static_cast<HalFile*>(ctx);
  if (file == nullptr || !file->seekSet(offset)) return false;
  return file->read(buffer, length) == static_cast<int>(length);
}
}  // namespace

SdAppsListStatus listSdApps(std::vector<SdAppListingEntry>& out) {
  out.clear();
  HalFile dir = Storage.open("/Apps");
  if (!dir || !dir.isDirectory()) {
    if (Storage.exists("/Apps")) return SdAppsListStatus::IoError;
    HalFile root = Storage.open("/");
    if (!root || !root.isDirectory()) return SdAppsListStatus::IoError;
    return SdAppsListStatus::Missing;
  }

  dir.rewindDirectory();
  char name[128];
  for (HalFile entry = dir.openNextFile(); entry; entry = dir.openNextFile()) {
    if (entry.isDirectory()) continue;
    const size_t nameLen = entry.getName(name, sizeof(name));
    if (nameLen == 0) continue;

    SdAppListingEntry item;
    if (!makeSdAppListingEntry(name, false, entry.fileSize64(), entry.modificationTime(), item)) continue;
    out.push_back(std::move(item));
  }

#ifndef SIMULATOR
  if (dir.error() != 0) {
    out.clear();
    LOG_ERR("APPS", "Error reading /Apps listing");
    return SdAppsListStatus::IoError;
  }
#endif
  return SdAppsListStatus::Ok;
}

void scanSdApps(const std::vector<SdAppListingEntry>& listing, std::vector<SdAppEntry>& out) {
  out.clear();
  out.reserve(listing.size());
  for (const SdAppListingEntry& candidate : listing) {
    SdAppEntry app;
    app.path = candidate.path;
    app.fileSize = candidate.fileSize;
    app.modificationTime = candidate.modificationTime;

    const char* filename = candidate.path.c_str() + kSdAppPathPrefixBytes;
    app.displayName = sdAppStemFromName(filename);

    HalFile file = Storage.open(app.path.c_str(), O_RDONLY);
    appruntime::AppErrorInfo error{};
    if (!file || !file.isOpen() || file.isDirectory()) {
      LOG_ERR("APPS", "Cannot open app file %s", app.path.c_str());
    } else {
      const uint64_t size64 = file.fileSize64();
      if (size64 == 0 || size64 > appruntime::kMaxAppFileBytes) {
        LOG_ERR("APPS", "Invalid app %s: %s (%llu bytes)", app.path.c_str(),
                size64 > appruntime::kMaxAppFileBytes ? appruntime::errorName(appruntime::AppError::TooLarge)
                                                      : appruntime::errorName(appruntime::AppError::Truncated),
                static_cast<unsigned long long>(size64));
      } else {
        appruntime::AppFileReader reader{&file, size64, &readFileAt};
        appruntime::AppMetadata metadata{};
        if (appruntime::parseMetadataFromReader(reader, metadata, error)) {
          app.displayName = metadata.name;
          app.metadataValid = true;
          app.appId = metadata.id;
          app.appVersion = metadata.appVersion;
          app.requiredAbi = metadata.requiredAbi;
        } else {
          LOG_ERR("APPS", "Invalid app %s: %s%s%s", app.path.c_str(), appruntime::errorName(error.error),
                  error.detail[0] != '\0' ? " - " : "", error.detail);
        }
      }
    }
    out.push_back(std::move(app));
  }

  sortSdAppEntries(out);
}

bool readSdAppsCache(std::vector<SdAppEntry>& out) {
  out.clear();
  HalFile file = Storage.open(kSdAppsCachePath, O_RDONLY);
  if (!file || !file.isOpen() || file.isDirectory()) return false;
  const uint64_t size64 = file.fileSize64();
  if (size64 < kSdAppsCacheHeaderBytes || size64 > kSdAppsCacheMaxFileBytes) return false;
  const size_t size = static_cast<size_t>(size64);
  auto data = makeUniqueNoThrow<uint8_t[]>(size);
  if (!data) {
    LOG_ERR("APPS", "OOM reading app cache");
    return false;
  }
  if (file.read(data.get(), size) != static_cast<int>(size)) {
    LOG_ERR("APPS", "Short read of app cache");
    return false;
  }
  if (!parseSdAppCache(data.get(), size, out)) {
    LOG_DBG("APPS", "Ignoring invalid app cache");
    out.clear();
    return false;
  }
  return true;
}

bool writeSdAppsCache(const std::vector<SdAppEntry>& entries) {
  size_t size = 0;
  if (!computeSdAppCacheSize(entries, size)) {
    LOG_ERR("APPS", "App cache is too large to encode");
    return false;
  }
  auto data = makeUniqueNoThrow<uint8_t[]>(size);
  if (!data || !encodeSdAppCache(entries, data.get(), size)) {
    LOG_ERR("APPS", "OOM encoding app cache");
    return false;
  }
  if (!Storage.ensureDirectoryExists("/.crosspoint")) {
    LOG_ERR("APPS", "Cannot create /.crosspoint for app cache");
    return false;
  }

  HalFile file = Storage.open(kSdAppsCacheTmpPath, O_WRONLY | O_CREAT | O_TRUNC);
  if (!file || !file.isOpen() || file.isDirectory()) {
    LOG_ERR("APPS", "Cannot open app cache temp file");
    return false;
  }
  const size_t written = file.write(data.get(), size);
  file.flush();
  const bool closed = file.close();
  if (written != size || !closed) {
    Storage.remove(kSdAppsCacheTmpPath);
    LOG_ERR("APPS", "Failed to write app cache temp file");
    return false;
  }
  if (!Storage.replaceFile(kSdAppsCacheTmpPath, kSdAppsCachePath)) {
    Storage.remove(kSdAppsCacheTmpPath);
    LOG_ERR("APPS", "Failed to replace app cache");
    return false;
  }
  return true;
}

void loadSdApps(std::vector<SdAppEntry>& out) {
  out.clear();
  std::vector<SdAppListingEntry> listing;
  const SdAppsListStatus listingStatus = listSdApps(listing);
  if (listingStatus == SdAppsListStatus::IoError) {
    LOG_ERR("APPS", "Cannot list /Apps");
    return;
  }

  std::vector<SdAppEntry> cached;
  const bool cacheValid = readSdAppsCache(cached);
  const bool cacheMatches = cacheValid && sdAppCacheMatchesListing(cached, listing);
  const SdAppsLoadAction action = decideSdAppsLoad(listingStatus, cacheValid, cacheMatches);
  if (action == SdAppsLoadAction::UseCache) {
    sortSdAppEntries(cached);
    out = std::move(cached);
    LOG_DBG("APPS", "Loaded %zu apps from cache", out.size());
    return;
  }
  if (action == SdAppsLoadAction::ShowEmpty) return;

  scanSdApps(listing, out);
  if (!writeSdAppsCache(out))
    LOG_ERR("APPS", "Failed to update app cache");
  else
    LOG_DBG("APPS", "Scanned and cached %zu apps", out.size());
}
