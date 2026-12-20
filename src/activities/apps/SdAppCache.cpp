#include "SdAppCache.h"

#include <algorithm>
#include <cstring>
#include <utility>

namespace {

bool hasBinExtension(const char* name) {
  const size_t length = std::strlen(name);
  if (length <= 4) return false;
  const char* ext = name + length - 4;
  return ext[0] == '.' && (ext[1] == 'b' || ext[1] == 'B') && (ext[2] == 'i' || ext[2] == 'I') &&
         (ext[3] == 'n' || ext[3] == 'N');
}

bool validPath(const std::string& path) {
  if (path.size() <= kSdAppPathPrefixBytes || path.size() > kSdAppMaxPathBytes) return false;
  if (path.compare(0, kSdAppPathPrefixBytes, "/Apps/") != 0) return false;
  if (path.find('\0') != std::string::npos) return false;
  const char* filename = path.c_str() + kSdAppPathPrefixBytes;
  if (std::strchr(filename, '/') != nullptr) return false;
  return isEligibleSdAppName(filename);
}

bool validDisplayName(const std::string& name) {
  if (name.empty() || name.size() > kSdAppMaxDisplayNameBytes) return false;
  return name.find('\0') == std::string::npos;
}

bool validAppId(const std::string& id) {
  if (id.empty() || id.size() > 31 || id == "." || id == "..") return false;
  for (const char c : id) {
    const bool ok =
        (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
    if (!ok) return false;
  }
  return true;
}

bool validMetadata(const SdAppEntry& entry) {
  if (!entry.metadataValid) return entry.appId.empty() && entry.appVersion == 0 && entry.requiredAbi == 0;
  return validAppId(entry.appId);
}

bool validEntry(const SdAppEntry& entry) {
  return validPath(entry.path) && validDisplayName(entry.displayName) && validMetadata(entry);
}

void writeU16(uint8_t* out, const size_t offset, const uint16_t value) {
  out[offset] = static_cast<uint8_t>(value & 0xFF);
  out[offset + 1] = static_cast<uint8_t>((value >> 8) & 0xFF);
}

void writeU32(uint8_t* out, const size_t offset, const uint32_t value) {
  for (int i = 0; i < 4; ++i) out[offset + i] = static_cast<uint8_t>((value >> (8 * i)) & 0xFF);
}

void writeU64(uint8_t* out, const size_t offset, const uint64_t value) {
  for (int i = 0; i < 8; ++i) out[offset + i] = static_cast<uint8_t>((value >> (8 * i)) & 0xFF);
}

uint16_t readU16(const uint8_t* data, const size_t offset) {
  return static_cast<uint16_t>(data[offset]) | (static_cast<uint16_t>(data[offset + 1]) << 8);
}

uint32_t readU32(const uint8_t* data, const size_t offset) {
  uint32_t value = 0;
  for (int i = 3; i >= 0; --i) value = (value << 8) | data[offset + i];
  return value;
}

uint64_t readU64(const uint8_t* data, const size_t offset) {
  uint64_t value = 0;
  for (int i = 7; i >= 0; --i) value = (value << 8) | data[offset + i];
  return value;
}

unsigned char lowerAscii(const unsigned char c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

}  // namespace

bool isEligibleSdAppName(const char* name) {
  if (name == nullptr || name[0] == '\0' || name[0] == '.') return false;
  return hasBinExtension(name);
}

std::string sdAppStemFromName(const char* name) {
  std::string stem(name != nullptr ? name : "");
  if (stem.size() > 4) stem.resize(stem.size() - 4);
  return stem;
}

bool makeSdAppListingEntry(const char* name, const bool isDirectory, const uint64_t fileSize,
                           const uint32_t modificationTime, SdAppListingEntry& out) {
  if (isDirectory || !isEligibleSdAppName(name)) return false;
  if (std::strlen(name) > kSdAppMaxFilenameBytes) return false;
  out.path.assign("/Apps/");
  out.path += name;
  out.fileSize = fileSize;
  out.modificationTime = modificationTime;
  return true;
}

void sortSdAppEntries(std::vector<SdAppEntry>& entries) {
  std::sort(entries.begin(), entries.end(), [](const SdAppEntry& a, const SdAppEntry& b) {
    const size_t n = std::min(a.displayName.size(), b.displayName.size());
    for (size_t i = 0; i < n; ++i) {
      const unsigned char ca = lowerAscii(static_cast<unsigned char>(a.displayName[i]));
      const unsigned char cb = lowerAscii(static_cast<unsigned char>(b.displayName[i]));
      if (ca != cb) return ca < cb;
    }
    if (a.displayName.size() != b.displayName.size()) return a.displayName.size() < b.displayName.size();
    return a.path < b.path;
  });
}

bool sdAppCacheMatchesListing(const std::vector<SdAppEntry>& cached, const std::vector<SdAppListingEntry>& listing) {
  if (cached.size() != listing.size()) return false;
  if (cached.empty()) return true;
  std::vector<uint8_t> matched(listing.size(), 0);
  for (const SdAppEntry& entry : cached) {
    bool found = false;
    for (size_t i = 0; i < listing.size(); ++i) {
      if (matched[i] != 0) continue;
      const SdAppListingEntry& live = listing[i];
      if (entry.path == live.path && entry.fileSize == live.fileSize &&
          entry.modificationTime == live.modificationTime) {
        matched[i] = 1;
        found = true;
        break;
      }
    }
    if (!found) return false;
  }
  return true;
}

bool computeSdAppCacheSize(const std::vector<SdAppEntry>& entries, size_t& outSize) {
  if (entries.size() > kSdAppMaxCachedEntries) return false;
  size_t total = kSdAppsCacheHeaderBytes;
  for (const SdAppEntry& entry : entries) {
    if (!validEntry(entry)) return false;
    total += kSdAppsCacheRecordOverheadBytes + entry.path.size() + entry.displayName.size() + entry.appId.size();
    if (total > kSdAppsCacheMaxFileBytes) return false;
  }
  outSize = total;
  return true;
}

bool encodeSdAppCache(const std::vector<SdAppEntry>& entries, uint8_t* out, size_t outSize) {
  size_t expectedSize = 0;
  if (out == nullptr || !computeSdAppCacheSize(entries, expectedSize) || outSize != expectedSize) return false;

  std::memcpy(out, kSdAppsCacheMagic, sizeof(kSdAppsCacheMagic));
  writeU16(out, 4, kSdAppsCacheFormatVersion);
  writeU16(out, 6, 0);
  writeU32(out, 8, static_cast<uint32_t>(entries.size()));

  size_t offset = kSdAppsCacheHeaderBytes;
  for (const SdAppEntry& entry : entries) {
    out[offset++] = static_cast<uint8_t>(entry.path.size());
    std::memcpy(out + offset, entry.path.data(), entry.path.size());
    offset += entry.path.size();
    writeU64(out, offset, entry.fileSize);
    offset += 8;
    writeU32(out, offset, entry.modificationTime);
    offset += 4;
    out[offset++] = static_cast<uint8_t>(entry.displayName.size());
    std::memcpy(out + offset, entry.displayName.data(), entry.displayName.size());
    offset += entry.displayName.size();
    out[offset++] = entry.metadataValid ? 1 : 0;
    writeU16(out, offset, entry.appVersion);
    offset += 2;
    writeU32(out, offset, entry.requiredAbi);
    offset += 4;
    out[offset++] = static_cast<uint8_t>(entry.appId.size());
    if (!entry.appId.empty()) {
      std::memcpy(out + offset, entry.appId.data(), entry.appId.size());
      offset += entry.appId.size();
    }
  }
  return offset == expectedSize;
}

bool parseSdAppCache(const uint8_t* data, const size_t size, std::vector<SdAppEntry>& out) {
  out.clear();
  if (data == nullptr || size < kSdAppsCacheHeaderBytes || size > kSdAppsCacheMaxFileBytes) return false;
  if (std::memcmp(data, kSdAppsCacheMagic, sizeof(kSdAppsCacheMagic)) != 0) return false;
  if (readU16(data, 4) != kSdAppsCacheFormatVersion) return false;
  if (readU16(data, 6) != 0) return false;
  const uint32_t count = readU32(data, 8);
  if (count > kSdAppMaxCachedEntries) return false;

  std::vector<SdAppEntry> parsed;
  parsed.reserve(count);
  size_t offset = kSdAppsCacheHeaderBytes;
  for (uint32_t i = 0; i < count; ++i) {
    if (offset >= size) return false;
    const size_t pathLen = data[offset++];
    if (pathLen == 0 || pathLen > kSdAppMaxPathBytes || pathLen > size - offset) return false;
    SdAppEntry entry;
    entry.path.assign(reinterpret_cast<const char*>(data + offset), pathLen);
    offset += pathLen;
    if (!validPath(entry.path)) return false;

    if (size - offset < 8 + 4 + 1) return false;
    entry.fileSize = readU64(data, offset);
    offset += 8;
    entry.modificationTime = readU32(data, offset);
    offset += 4;

    const size_t nameLen = data[offset++];
    if (nameLen == 0 || nameLen > kSdAppMaxDisplayNameBytes || nameLen > size - offset) return false;
    entry.displayName.assign(reinterpret_cast<const char*>(data + offset), nameLen);
    offset += nameLen;
    if (!validDisplayName(entry.displayName)) return false;

    if (size - offset < 1 + 2 + 4 + 1) return false;
    const uint8_t flags = data[offset++];
    if (flags > 1) return false;
    entry.metadataValid = (flags & 1) != 0;
    entry.appVersion = readU16(data, offset);
    offset += 2;
    entry.requiredAbi = readU32(data, offset);
    offset += 4;
    const size_t idLen = data[offset++];
    if (idLen > 31 || idLen > size - offset) return false;
    if (idLen > 0) entry.appId.assign(reinterpret_cast<const char*>(data + offset), idLen);
    offset += idLen;
    if (entry.metadataValid && idLen == 0) return false;
    if (!entry.metadataValid && idLen != 0) return false;
    if (!validMetadata(entry)) return false;

    parsed.push_back(std::move(entry));
  }
  if (offset != size) return false;
  out = std::move(parsed);
  return true;
}

bool serializeSdAppCache(const std::vector<SdAppEntry>& entries, std::vector<uint8_t>& out) {
  size_t size = 0;
  if (!computeSdAppCacheSize(entries, size)) {
    out.clear();
    return false;
  }
  out.assign(size, 0);
  return encodeSdAppCache(entries, out.data(), out.size());
}

SdAppsLoadAction decideSdAppsLoad(SdAppsListStatus listingStatus, const bool cacheValid, const bool cacheMatches) {
  if (listingStatus == SdAppsListStatus::IoError) return SdAppsLoadAction::ShowEmpty;
  if (cacheValid && cacheMatches) return SdAppsLoadAction::UseCache;
  return SdAppsLoadAction::ScanAndWrite;
}
