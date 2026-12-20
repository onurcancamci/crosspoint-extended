#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// Persistent SD app listing cache. The encoding/comparison helpers in
// SdAppCache.cpp are HAL-free so they can be exercised by host unit tests.

constexpr const char* kSdAppsCachePath = "/.crosspoint/apps.cache";
constexpr const char* kSdAppsCacheTmpPath = "/.crosspoint/apps.cache.tmp";

constexpr char kSdAppsCacheMagic[4] = {'C', 'P', 'A', 'C'};
constexpr uint16_t kSdAppsCacheFormatVersion = 2;
constexpr size_t kSdAppsCacheHeaderBytes = 12;

// Directory names are read through the scanner's 128-byte buffer, so an
// eligible filename is at most 127 bytes. Resolved display names are either a
// metadata name (AppMetadata::name is 48 bytes, 47 bytes + NUL) or the filename
// stem, so 127 bytes covers both while keeping the record compact.
constexpr size_t kSdAppMaxFilenameBytes = 127;
constexpr size_t kSdAppPathPrefixBytes = 6;  // "/Apps/"
constexpr size_t kSdAppMaxPathBytes = kSdAppPathPrefixBytes + kSdAppMaxFilenameBytes;
constexpr size_t kSdAppMaxDisplayNameBytes = 127;
constexpr size_t kSdAppMaxCachedEntries = 256;
// Per record: pathLen+path, fileSize, mtime, displayNameLen+displayName,
// flags, appVersion, requiredAbi, idLen+id.
constexpr size_t kSdAppsCacheRecordOverheadBytes = 1 + 8 + 4 + 1 + 1 + 2 + 4 + 1;
constexpr size_t kSdAppsCacheMaxFileBytes =
    kSdAppsCacheHeaderBytes +
    kSdAppMaxCachedEntries * (kSdAppsCacheRecordOverheadBytes + kSdAppMaxPathBytes + kSdAppMaxDisplayNameBytes + 31);

struct SdAppListingEntry {
  std::string path;
  uint64_t fileSize = 0;
  uint32_t modificationTime = 0;
};

struct SdAppEntry {
  std::string path;
  uint64_t fileSize = 0;
  uint32_t modificationTime = 0;
  std::string displayName;
  // Parsed .crosspoint_app metadata. metadataValid is false for invalid or
  // unreadable files, which have no appId/version/ABI.
  bool metadataValid = false;
  std::string appId;
  uint16_t appVersion = 0;
  uint32_t requiredAbi = 0;
};

enum class SdAppsListStatus : uint8_t {
  Ok,
  Missing,
  IoError,
};

enum class SdAppsLoadAction : uint8_t {
  UseCache,
  ScanAndWrite,
  ShowEmpty,
};

bool isEligibleSdAppName(const char* name);
std::string sdAppStemFromName(const char* name);
bool makeSdAppListingEntry(const char* name, bool isDirectory, uint64_t fileSize, uint32_t modificationTime,
                           SdAppListingEntry& out);
void sortSdAppEntries(std::vector<SdAppEntry>& entries);

// Order-independent multiset comparison of the cached records' path/size/mtime
// against the filtered live listing.
bool sdAppCacheMatchesListing(const std::vector<SdAppEntry>& cached, const std::vector<SdAppListingEntry>& listing);

bool computeSdAppCacheSize(const std::vector<SdAppEntry>& entries, size_t& outSize);
bool encodeSdAppCache(const std::vector<SdAppEntry>& entries, uint8_t* out, size_t outSize);
bool parseSdAppCache(const uint8_t* data, size_t size, std::vector<SdAppEntry>& out);
bool serializeSdAppCache(const std::vector<SdAppEntry>& entries, std::vector<uint8_t>& out);

SdAppsLoadAction decideSdAppsLoad(SdAppsListStatus listingStatus, bool cacheValid, bool cacheMatches);
