#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "SdAppCache.h"

namespace {

SdAppEntry makeEntry(const std::string& filename, const uint64_t size, const uint32_t mtime,
                     const std::string& displayName) {
  SdAppEntry entry;
  entry.path = "/Apps/" + filename;
  entry.fileSize = size;
  entry.modificationTime = mtime;
  entry.displayName = displayName;
  return entry;
}

SdAppListingEntry makeListing(const std::string& filename, const uint64_t size, const uint32_t mtime) {
  SdAppListingEntry entry;
  entry.path = "/Apps/" + filename;
  entry.fileSize = size;
  entry.modificationTime = mtime;
  return entry;
}

void expectEntryEq(const SdAppEntry& a, const SdAppEntry& b) {
  EXPECT_EQ(a.path, b.path);
  EXPECT_EQ(a.fileSize, b.fileSize);
  EXPECT_EQ(a.modificationTime, b.modificationTime);
  EXPECT_EQ(a.displayName, b.displayName);
  EXPECT_EQ(a.metadataValid, b.metadataValid);
  EXPECT_EQ(a.appId, b.appId);
  EXPECT_EQ(a.appVersion, b.appVersion);
  EXPECT_EQ(a.requiredAbi, b.requiredAbi);
}

void writeU32(std::vector<uint8_t>& data, const size_t offset, const uint32_t value) {
  for (int i = 0; i < 4; ++i) data[offset + i] = static_cast<uint8_t>((value >> (8 * i)) & 0xFF);
}

}  // namespace

TEST(SdAppCache, SerializationRoundTrip) {
  SdAppEntry calculator = makeEntry("calculator.bin", 12345, 0x12345678, "Calculator");
  calculator.metadataValid = true;
  calculator.appId = "calculator";
  calculator.appVersion = 3;
  calculator.requiredAbi = 2;
  const std::vector<SdAppEntry> entries = {
      calculator,
      makeEntry("tally.BIN", 999, 0, "tally"),
      makeEntry("bad file.bin", 0, 42, "bad file"),
  };
  std::vector<uint8_t> data;
  ASSERT_TRUE(serializeSdAppCache(entries, data));
  ASSERT_GE(data.size(), kSdAppsCacheHeaderBytes);
  EXPECT_EQ(std::memcmp(data.data(), kSdAppsCacheMagic, sizeof(kSdAppsCacheMagic)), 0);

  std::vector<SdAppEntry> parsed;
  ASSERT_TRUE(parseSdAppCache(data.data(), data.size(), parsed));
  ASSERT_EQ(parsed.size(), entries.size());
  for (size_t i = 0; i < entries.size(); ++i) expectEntryEq(parsed[i], entries[i]);

  std::vector<uint8_t> empty;
  ASSERT_TRUE(serializeSdAppCache({}, empty));
  std::vector<SdAppEntry> parsedEmpty;
  ASSERT_TRUE(parseSdAppCache(empty.data(), empty.size(), parsedEmpty));
  EXPECT_TRUE(parsedEmpty.empty());
}

TEST(SdAppCache, RejectsBadMagicAndUnsupportedVersion) {
  std::vector<uint8_t> data;
  ASSERT_TRUE(serializeSdAppCache({makeEntry("a.bin", 10, 20, "A")}, data));

  std::vector<uint8_t> badMagic = data;
  badMagic[0] = 'X';
  std::vector<SdAppEntry> out = {makeEntry("stale.bin", 1, 1, "Stale")};
  EXPECT_FALSE(parseSdAppCache(badMagic.data(), badMagic.size(), out));
  EXPECT_TRUE(out.empty());

  std::vector<uint8_t> oldVersion = data;
  oldVersion[4] = static_cast<uint8_t>(kSdAppsCacheFormatVersion + 1);
  EXPECT_FALSE(parseSdAppCache(oldVersion.data(), oldVersion.size(), out));

  std::vector<uint8_t> badReserved = data;
  badReserved[6] = 1;
  EXPECT_FALSE(parseSdAppCache(badReserved.data(), badReserved.size(), out));
}

TEST(SdAppCache, RejectsTruncatedAndTrailingBytes) {
  std::vector<uint8_t> data;
  ASSERT_TRUE(serializeSdAppCache({makeEntry("a.bin", 10, 20, "Alpha")}, data));

  for (size_t size = 0; size < data.size(); ++size) {
    std::vector<SdAppEntry> out;
    EXPECT_FALSE(parseSdAppCache(data.data(), size, out)) << "size=" << size;
    EXPECT_TRUE(out.empty());
  }

  std::vector<uint8_t> trailing = data;
  trailing.push_back(0);
  std::vector<SdAppEntry> out;
  EXPECT_FALSE(parseSdAppCache(trailing.data(), trailing.size(), out));
}

TEST(SdAppCache, RejectsOversizedAndMalformedRecords) {
  const SdAppEntry valid = makeEntry("a.bin", 10, 20, "Alpha");
  std::vector<uint8_t> data;
  ASSERT_TRUE(serializeSdAppCache({valid}, data));

  std::vector<SdAppEntry> out;
  std::vector<uint8_t> tooMany = data;
  writeU32(tooMany, 8, static_cast<uint32_t>(kSdAppMaxCachedEntries + 1));
  EXPECT_FALSE(parseSdAppCache(tooMany.data(), tooMany.size(), out));

  std::vector<uint8_t> oversizedPath = data;
  oversizedPath[kSdAppsCacheHeaderBytes] = static_cast<uint8_t>(kSdAppMaxPathBytes + 1);
  EXPECT_FALSE(parseSdAppCache(oversizedPath.data(), oversizedPath.size(), out));

  const size_t pathLen = data[kSdAppsCacheHeaderBytes];
  const size_t displayLenOffset = kSdAppsCacheHeaderBytes + 1 + pathLen + 8 + 4;
  std::vector<uint8_t> oversizedName = data;
  oversizedName[displayLenOffset] = static_cast<uint8_t>(kSdAppMaxDisplayNameBytes + 1);
  EXPECT_FALSE(parseSdAppCache(oversizedName.data(), oversizedName.size(), out));

  std::vector<uint8_t> oversizedFile(kSdAppsCacheMaxFileBytes + 1, 0);
  EXPECT_FALSE(parseSdAppCache(oversizedFile.data(), oversizedFile.size(), out));

  // Serializer also refuses entries that would violate the format bounds.
  std::vector<uint8_t> encoded;
  EXPECT_FALSE(serializeSdAppCache({makeEntry(std::string(128, 'a') + ".bin", 1, 1, "Long")}, encoded));
  EXPECT_FALSE(
      serializeSdAppCache({makeEntry("a.bin", 1, 1, std::string(kSdAppMaxDisplayNameBytes + 1, 'A'))}, encoded));
  EXPECT_FALSE(serializeSdAppCache({makeEntry("notes.txt", 1, 1, "Notes")}, encoded));
  EXPECT_FALSE(serializeSdAppCache({makeEntry(".hidden.bin", 1, 1, "Hidden")}, encoded));
  EXPECT_FALSE(serializeSdAppCache({makeEntry("a.bin", 1, 1, "")}, encoded));

  std::vector<SdAppEntry> tooManyEntries;
  for (size_t i = 0; i <= kSdAppMaxCachedEntries; ++i) {
    tooManyEntries.push_back(makeEntry("app" + std::to_string(i) + ".bin", i, i, "App" + std::to_string(i)));
  }
  EXPECT_FALSE(serializeSdAppCache(tooManyEntries, encoded));
}

TEST(SdAppCache, ListingFilterSkipsDirectoriesDotfilesAndNonBinNames) {
  SdAppListingEntry entry;
  EXPECT_TRUE(makeSdAppListingEntry("tally.bin", false, 100, 7, entry));
  EXPECT_EQ(entry.path, "/Apps/tally.bin");
  EXPECT_EQ(entry.fileSize, 100u);
  EXPECT_EQ(entry.modificationTime, 7u);
  EXPECT_TRUE(makeSdAppListingEntry("Chess.BIN", false, 1, 2, entry));
  EXPECT_EQ(entry.path, "/Apps/Chess.BIN");

  EXPECT_FALSE(makeSdAppListingEntry(nullptr, false, 1, 1, entry));
  EXPECT_FALSE(makeSdAppListingEntry("", false, 1, 1, entry));
  EXPECT_FALSE(makeSdAppListingEntry(".hidden.bin", false, 1, 1, entry));
  EXPECT_FALSE(makeSdAppListingEntry("notes.txt", false, 1, 1, entry));
  EXPECT_FALSE(makeSdAppListingEntry("archive.bin.bak", false, 1, 1, entry));
  EXPECT_FALSE(makeSdAppListingEntry("bin", false, 1, 1, entry));
  EXPECT_FALSE(makeSdAppListingEntry(".bin", false, 1, 1, entry));
  EXPECT_FALSE(makeSdAppListingEntry("folder.bin", true, 0, 0, entry));
  EXPECT_FALSE(makeSdAppListingEntry((std::string(128, 'a') + ".bin").c_str(), false, 1, 1, entry));
}

TEST(SdAppCache, ListingComparisonIsOrderIndependent) {
  std::vector<SdAppEntry> cached = {
      makeEntry("alpha.bin", 10, 100, "Alpha"),
      makeEntry("beta.bin", 20, 200, "Beta"),
  };
  std::vector<SdAppListingEntry> listing = {
      makeListing("beta.bin", 20, 200),
      makeListing("alpha.bin", 10, 100),
  };
  EXPECT_TRUE(sdAppCacheMatchesListing(cached, listing));

  std::vector<SdAppEntry> emptyCache;
  std::vector<SdAppListingEntry> emptyListing;
  EXPECT_TRUE(sdAppCacheMatchesListing(emptyCache, emptyListing));
  EXPECT_FALSE(sdAppCacheMatchesListing(cached, emptyListing));
  EXPECT_FALSE(sdAppCacheMatchesListing(emptyCache, listing));
}

TEST(SdAppCache, ListingComparisonDetectsPathSizeAndMtimeChanges) {
  const std::vector<SdAppEntry> cached = {makeEntry("alpha.bin", 10, 100, "Alpha")};

  EXPECT_FALSE(sdAppCacheMatchesListing(cached, {makeListing("renamed.bin", 10, 100)}));
  EXPECT_TRUE(sdAppCacheMatchesListing(cached, {makeListing("alpha.bin", 10, 100)}));
  EXPECT_FALSE(sdAppCacheMatchesListing(cached, {makeListing("alpha.bin", 11, 100)}));
  EXPECT_FALSE(sdAppCacheMatchesListing(cached, {makeListing("alpha.bin", 10, 101)}));
  EXPECT_FALSE(sdAppCacheMatchesListing(cached, {makeListing("alpha.bin", 10, 100), makeListing("extra.bin", 1, 2)}));
}

TEST(SdAppCache, DecisionLogic) {
  EXPECT_EQ(decideSdAppsLoad(SdAppsListStatus::IoError, true, true), SdAppsLoadAction::ShowEmpty);
  EXPECT_EQ(decideSdAppsLoad(SdAppsListStatus::IoError, false, false), SdAppsLoadAction::ShowEmpty);

  EXPECT_EQ(decideSdAppsLoad(SdAppsListStatus::Ok, true, true), SdAppsLoadAction::UseCache);
  EXPECT_EQ(decideSdAppsLoad(SdAppsListStatus::Missing, true, true), SdAppsLoadAction::UseCache);
  EXPECT_EQ(decideSdAppsLoad(SdAppsListStatus::Ok, true, false), SdAppsLoadAction::ScanAndWrite);
  EXPECT_EQ(decideSdAppsLoad(SdAppsListStatus::Ok, false, true), SdAppsLoadAction::ScanAndWrite);
  EXPECT_EQ(decideSdAppsLoad(SdAppsListStatus::Missing, false, false), SdAppsLoadAction::ScanAndWrite);
}

TEST(SdAppCache, SortIsCaseInsensitiveByDisplayName) {
  std::vector<SdAppEntry> entries = {
      makeEntry("c.bin", 1, 1, "charlie"),
      makeEntry("b.bin", 1, 1, "Bravo"),
      makeEntry("a.bin", 1, 1, "alpha"),
  };
  sortSdAppEntries(entries);
  ASSERT_EQ(entries.size(), 3u);
  EXPECT_EQ(entries[0].displayName, "alpha");
  EXPECT_EQ(entries[1].displayName, "Bravo");
  EXPECT_EQ(entries[2].displayName, "charlie");
}
