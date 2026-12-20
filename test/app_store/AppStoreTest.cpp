#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "AppStoreLogic.h"

namespace {

using appstore::AppStoreStatus;
using appstore::Catalog;
using appstore::CatalogApp;
using appstore::CatalogParser;
using appstore::StoreRow;

const char* kValidSha = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

std::string validEntry(
    const std::string& id, const std::string& name = "App", const int version = 1, const int abi = 2,
    const size_t size = 1234, const std::string& sha = kValidSha,
    const std::string& url = "https://github.com/onurcancamci/crosspoint-extended/releases/download/v1/app.bin") {
  char number[64];
  std::string entry = "{\"id\":\"" + id + "\",\"name\":\"" + name + "\"";
  std::snprintf(number, sizeof(number), ",\"version\":%d,\"required_abi\":%d,\"size\":%zu", version, abi, size);
  entry += number;
  entry += ",\"sha256\":\"" + sha + "\",\"download_url\":\"" + url + "\"}";
  return entry;
}

std::string catalogJson(const std::vector<std::string>& entries) {
  std::string json = "{\"schema\":1,\"apps\":[";
  for (size_t i = 0; i < entries.size(); ++i) {
    if (i > 0) json += ",";
    json += entries[i];
  }
  json += "]}";
  return json;
}

bool parseCatalog(const std::string& json, Catalog& out, const size_t chunkSize = 0) {
  CatalogParser parser;
  if (chunkSize == 0) {
    parser.feed(json.data(), json.size());
  } else {
    for (size_t offset = 0; offset < json.size(); offset += chunkSize) {
      parser.feed(json.data() + offset, std::min(chunkSize, json.size() - offset));
    }
  }
  return parser.finish(out);
}

SdAppEntry installed(const std::string& id, const std::string& name, const uint16_t version,
                     const std::string& filename = {}) {
  SdAppEntry entry;
  entry.path = "/Apps/" + (filename.empty() ? id + ".bin" : filename);
  entry.displayName = name;
  entry.metadataValid = true;
  entry.appId = id;
  entry.appVersion = version;
  entry.requiredAbi = 2;
  return entry;
}

SdAppEntry invalidInstalled(const std::string& filename) {
  SdAppEntry entry;
  entry.path = "/Apps/" + filename;
  entry.displayName = filename.substr(0, filename.size() - 4);
  entry.metadataValid = false;
  return entry;
}

CatalogApp catalogApp(const std::string& id, const std::string& name, const uint16_t version, const uint32_t abi = 2) {
  CatalogApp app;
  app.id = id;
  app.name = name;
  app.version = version;
  app.requiredAbi = abi;
  app.size = 1234;
  app.sha256 = kValidSha;
  app.downloadUrl = "https://example.com/" + id + ".bin";
  return app;
}

TEST(AppStoreCatalog, ParsesValidCatalogAndIgnoresUnknownFields) {
  const std::string json =
      "{\"schema\":1,\"extra\":{\"nested\":[1,2,{\"x\":true}]},\"apps\":["
      "{\"id\":\"calculator\",\"name\":\"Calculator\",\"version\":1,\"required_abi\":2,\"size\":12345,"
      "\"sha256\":\"0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF\","
      "\"download_url\":\"https://example.com/calculator.bin\",\"unknown\":{\"deep\":[\"x\"]}},"
      "{\"id\":\"chess\",\"name\":\"Chess\",\"version\":2,\"required_abi\":2,\"size\":2048,"
      "\"sha256\":\"" +
      std::string(kValidSha) +
      "\",\"download_url\":\"https://example.com/chess.bin\"}"
      "],\"trailing\":null}";

  Catalog catalog;
  ASSERT_TRUE(parseCatalog(json, catalog, 7));
  ASSERT_EQ(catalog.apps.size(), 2u);
  EXPECT_EQ(catalog.apps[0].id, "calculator");
  EXPECT_EQ(catalog.apps[0].name, "Calculator");
  EXPECT_EQ(catalog.apps[0].version, 1u);
  EXPECT_EQ(catalog.apps[0].requiredAbi, 2u);
  EXPECT_EQ(catalog.apps[0].size, 12345u);
  EXPECT_EQ(catalog.apps[0].sha256, kValidSha);  // normalized to lowercase
  EXPECT_EQ(catalog.apps[0].downloadUrl, "https://example.com/calculator.bin");
  EXPECT_EQ(catalog.apps[1].id, "chess");
  EXPECT_EQ(catalog.apps[1].version, 2u);
}

TEST(AppStoreCatalog, RejectsBadRootAndMalformedJson) {
  Catalog catalog;
  EXPECT_FALSE(parseCatalog("[]", catalog));
  EXPECT_FALSE(parseCatalog("{\"schema\":2,\"apps\":[]}", catalog));
  EXPECT_FALSE(parseCatalog("{\"schema\":\"1\",\"apps\":[]}", catalog));
  EXPECT_FALSE(parseCatalog("{\"schema\":1,\"apps\":{}}", catalog));
  EXPECT_FALSE(parseCatalog("{\"schema\":1}", catalog));
  EXPECT_FALSE(parseCatalog("{\"apps\":[]}", catalog));
  EXPECT_FALSE(parseCatalog("{\"schema\":1,\"apps\":[", catalog));
  EXPECT_FALSE(parseCatalog("{\"schema\":1,\"apps\":[]", catalog));
  EXPECT_FALSE(parseCatalog("{\"schema\":1,\"apps\":[]} trailing", catalog));
  EXPECT_FALSE(parseCatalog("", catalog));
  EXPECT_TRUE(catalog.apps.empty());

  EXPECT_TRUE(parseCatalog("{\"schema\":1,\"apps\":[]}", catalog));
  EXPECT_TRUE(catalog.apps.empty());
}

TEST(AppStoreCatalog, EnforcesBodyAndEntryLimits) {
  Catalog catalog;
  const std::string valid = catalogJson({validEntry("app")});
  EXPECT_TRUE(parseCatalog(valid, catalog));

  std::string oversized = valid;
  oversized.append(kAppStoreMaxCatalogBytes - oversized.size() + 1, ' ');
  EXPECT_FALSE(parseCatalog(oversized, catalog));

  std::vector<std::string> entries;
  entries.reserve(kAppStoreMaxCatalogEntries);
  for (size_t i = 0; i < kAppStoreMaxCatalogEntries; ++i) {
    entries.push_back(validEntry("app" + std::to_string(i)));
  }
  EXPECT_TRUE(parseCatalog(catalogJson(entries), catalog));
  EXPECT_EQ(catalog.apps.size(), kAppStoreMaxCatalogEntries);

  entries.push_back(validEntry("overflow"));
  EXPECT_FALSE(parseCatalog(catalogJson(entries), catalog));
}

TEST(AppStoreCatalog, SkipsInvalidEntriesAndDuplicateIds) {
  const std::string tooLongName(48, 'A');
  const std::string tooLongId(32, 'a');
  const std::vector<std::string> entries = {
      validEntry("good", "Good", 1, 2, 100),
      validEntry("", "Empty id"),
      validEntry(".", "Dot id"),
      validEntry("..", "Dotdot id"),
      validEntry("bad/id", "Slash id"),
      validEntry(tooLongId, "Long id"),
      validEntry("emptyname", "", 1),
      validEntry("longname", tooLongName, 1),
      validEntry("badversion0", "App", 0),
      validEntry("badversionhigh", "App", 65536),
      validEntry("badabi", "App", 1, 0),
      validEntry("badsize0", "App", 1, 2, 0),
      validEntry("badsizebig", "App", 1, 2, appruntime::kMaxAppFileBytes + 1),
      validEntry("badsha", "App", 1, 2, 100, "abc"),
      validEntry("badshahex", "App", 1, 2, 100, std::string(64, 'z')),
      validEntry("badurlhttp", "App", 1, 2, 100, kValidSha, "http://example.com/app.bin"),
      validEntry("badurlrel", "App", 1, 2, 100, kValidSha, "/app.bin"),
      "123",
      "{\"id\":\"missingfields\",\"name\":\"Missing\"}",
      validEntry("good", "Duplicate", 2, 2, 100),
      validEntry("edge", "Edge", 65535, 2, appruntime::kMaxAppFileBytes),
  };

  Catalog catalog;
  ASSERT_TRUE(parseCatalog(catalogJson(entries), catalog));
  ASSERT_EQ(catalog.apps.size(), 2u);
  EXPECT_EQ(catalog.apps[0].id, "good");
  EXPECT_EQ(catalog.apps[0].name, "Good");
  EXPECT_EQ(catalog.apps[0].version, 1u);
  EXPECT_EQ(catalog.apps[1].id, "edge");
  EXPECT_EQ(catalog.apps[1].version, 65535u);
  EXPECT_EQ(catalog.apps[1].size, appruntime::kMaxAppFileBytes);
}

TEST(AppStoreMerge, ClassifiesCatalogAndInstalledStatuses) {
  Catalog catalog;
  catalog.apps = {
      catalogApp("install", "Install App", 1, 2), catalogApp("incompat", "Incompat App", 1, 3),
      catalogApp("update", "Update App", 2, 2),   catalogApp("upincompat", "Update Incompat", 3, 3),
      catalogApp("uptodate", "Up To Date", 2, 2), catalogApp("newer", "Installed Newer", 1, 2),
  };
  const std::vector<SdAppEntry> installedEntries = {
      installed("update", "Update App", 1),
      installed("upincompat", "Update Incompat", 1),
      installed("uptodate", "Up To Date", 2),
      installed("newer", "Installed Newer", 3),
      installed("installedonly", "Installed Only", 4),
      invalidInstalled("broken.bin"),
  };

  const std::vector<StoreRow> rows =
      appstore::mergeCatalogAndInstalled(installedEntries, catalog, appruntime::kHostAbiVersion);
  auto find = [&](const std::string& id) -> const StoreRow* {
    for (const auto& row : rows) {
      if (row.id == id) return &row;
    }
    return nullptr;
  };

  const StoreRow* install = find("install");
  ASSERT_NE(install, nullptr);
  EXPECT_EQ(install->status, AppStoreStatus::Install);
  EXPECT_TRUE(install->hasCatalog);
  EXPECT_FALSE(install->installed);

  const StoreRow* incompat = find("incompat");
  ASSERT_NE(incompat, nullptr);
  EXPECT_EQ(incompat->status, AppStoreStatus::Incompatible);

  const StoreRow* update = find("update");
  ASSERT_NE(update, nullptr);
  EXPECT_EQ(update->status, AppStoreStatus::UpdateAvailable);
  EXPECT_EQ(update->installedVersion, 1u);
  EXPECT_TRUE(appstore::hasCompatibleUpdate(*update));

  const StoreRow* upincompat = find("upincompat");
  ASSERT_NE(upincompat, nullptr);
  EXPECT_EQ(upincompat->status, AppStoreStatus::UpdateIncompatible);
  EXPECT_FALSE(appstore::hasCompatibleUpdate(*upincompat));

  const StoreRow* uptodate = find("uptodate");
  ASSERT_NE(uptodate, nullptr);
  EXPECT_EQ(uptodate->status, AppStoreStatus::UpToDate);

  const StoreRow* newer = find("newer");
  ASSERT_NE(newer, nullptr);
  EXPECT_EQ(newer->status, AppStoreStatus::UpToDate);

  const StoreRow* installedOnly = find("installedonly");
  ASSERT_NE(installedOnly, nullptr);
  EXPECT_EQ(installedOnly->status, AppStoreStatus::Installed);
  EXPECT_FALSE(installedOnly->hasCatalog);
  EXPECT_EQ(installedOnly->installedVersion, 4u);

  bool sawBroken = false;
  for (const auto& row : rows) {
    if (row.status == AppStoreStatus::Unmanaged) {
      sawBroken = true;
      EXPECT_EQ(row.name, "broken.bin");
      EXPECT_EQ(row.unmanagedPath, "/Apps/broken.bin");
      EXPECT_FALSE(row.installed);
    }
  }
  EXPECT_TRUE(sawBroken);
  EXPECT_EQ(appstore::countAvailableUpdates(installedEntries, catalog), 1u);
}

TEST(AppStoreMerge, GroupsDuplicateInstalledCopiesAndUsesHighestVersion) {
  Catalog catalog;
  catalog.apps = {catalogApp("calc", "Calculator", 4, 2)};
  const std::vector<SdAppEntry> installedEntries = {
      installed("calc", "Calculator Old", 1, "calc-old.bin"),
      installed("calc", "Calculator New", 3, "calc-new.bin"),
  };
  const std::vector<StoreRow> rows = appstore::mergeCatalogAndInstalled(installedEntries, catalog);
  ASSERT_EQ(rows.size(), 1u);
  EXPECT_EQ(rows[0].status, AppStoreStatus::UpdateAvailable);
  EXPECT_EQ(rows[0].installedVersion, 3u);
  EXPECT_EQ(rows[0].installedPaths.size(), 2u);
  EXPECT_EQ(rows[0].name, "Calculator New");
  const auto targets = appstore::uninstallTargets(rows[0]);
  EXPECT_EQ(targets.size(), 2u);
  EXPECT_NE(std::find(targets.begin(), targets.end(), "/Apps/calc-old.bin"), targets.end());
  EXPECT_NE(std::find(targets.begin(), targets.end(), "/Apps/calc-new.bin"), targets.end());
}

TEST(AppStoreMerge, VersionBoundariesSortingAndNoDowngrade) {
  Catalog catalog;
  catalog.apps = {
      catalogApp("max", "charlie", 65535, 2),
      catalogApp("min", "Bravo", 1, 2),
  };
  const std::vector<SdAppEntry> installedEntries = {
      installed("max", "charlie", 1, "max.bin"),
      installed("min", "Bravo", 65535, "min.bin"),
  };
  const std::vector<StoreRow> rows = appstore::mergeCatalogAndInstalled(installedEntries, catalog);
  ASSERT_EQ(rows.size(), 2u);
  EXPECT_EQ(rows[0].name, "Bravo");
  EXPECT_EQ(rows[0].status, AppStoreStatus::UpToDate);  // installed 65535 >= catalog 1
  EXPECT_EQ(rows[1].name, "charlie");
  EXPECT_EQ(rows[1].status, AppStoreStatus::UpdateAvailable);  // installed 1 < catalog 65535
}

TEST(AppStorePaths, RejectsTraversalAndUnsafeTargets) {
  EXPECT_TRUE(appstore::isValidAppId("calculator"));
  EXPECT_TRUE(appstore::isValidAppId("App-1_2.3"));
  EXPECT_FALSE(appstore::isValidAppId(""));
  EXPECT_FALSE(appstore::isValidAppId("."));
  EXPECT_FALSE(appstore::isValidAppId(".."));
  EXPECT_FALSE(appstore::isValidAppId("a/b"));
  EXPECT_FALSE(appstore::isValidAppId("a\\b"));
  EXPECT_FALSE(appstore::isValidAppId(std::string(32, 'a')));

  EXPECT_EQ(appstore::canonicalAppPath("calc"), "/Apps/calc.bin");
  EXPECT_EQ(appstore::appDataDirPath("calc"), "/.crosspoint/apps/calc");
  EXPECT_EQ(appstore::appTempDownloadPath("calc"), "/Apps/.appstore-calc.tmp");
  EXPECT_TRUE(appstore::canonicalAppPath("").empty());
  EXPECT_TRUE(appstore::canonicalAppPath("../escape").empty());
  EXPECT_TRUE(appstore::appDataDirPath("a/b").empty());
  EXPECT_TRUE(appstore::appTempDownloadPath("..").empty());

  EXPECT_TRUE(appstore::isSafeAppsFilePath("/Apps/calc.bin"));
  EXPECT_FALSE(appstore::isSafeAppsFilePath(""));
  EXPECT_FALSE(appstore::isSafeAppsFilePath("Apps/calc.bin"));
  EXPECT_FALSE(appstore::isSafeAppsFilePath("/Apps/"));
  EXPECT_FALSE(appstore::isSafeAppsFilePath("/Apps/."));
  EXPECT_FALSE(appstore::isSafeAppsFilePath("/Apps/.."));
  EXPECT_FALSE(appstore::isSafeAppsFilePath("/Apps/../calc.bin"));
  EXPECT_FALSE(appstore::isSafeAppsFilePath("/Apps/sub/calc.bin"));
  EXPECT_FALSE(appstore::isSafeAppsFilePath("/Other/calc.bin"));
  EXPECT_FALSE(appstore::isSafeAppsFilePath("/Apps/a\\b.bin"));

  EXPECT_TRUE(appstore::isSafeAppDataDirPath("/.crosspoint/apps/calc"));
  EXPECT_FALSE(appstore::isSafeAppDataDirPath("/.crosspoint/apps/"));
  EXPECT_FALSE(appstore::isSafeAppDataDirPath("/.crosspoint/apps/.."));
  EXPECT_FALSE(appstore::isSafeAppDataDirPath("/.crosspoint/apps/../escape"));
  EXPECT_FALSE(appstore::isSafeAppDataDirPath("/.crosspoint/apps/calc/extra"));
  EXPECT_FALSE(appstore::isSafeAppDataDirPath("/Other/calc"));

  StoreRow unmanaged;
  unmanaged.status = AppStoreStatus::Unmanaged;
  unmanaged.unmanagedPath = "/Apps/../evil.bin";
  EXPECT_TRUE(appstore::uninstallTargets(unmanaged).empty());
  unmanaged.unmanagedPath = "/Apps/broken.bin";
  const auto unmanagedTargets = appstore::uninstallTargets(unmanaged);
  ASSERT_EQ(unmanagedTargets.size(), 1u);
  EXPECT_EQ(unmanagedTargets[0], "/Apps/broken.bin");
  std::string outDir;
  EXPECT_FALSE(appstore::appDataDeleteTarget(unmanaged, outDir));
  EXPECT_TRUE(outDir.empty());

  StoreRow installedRow;
  installedRow.id = "calc";
  installedRow.installed = true;
  installedRow.status = AppStoreStatus::Installed;
  installedRow.installedPaths = {"/Apps/calc.bin", "/Apps/../escape.bin"};
  const auto targets = appstore::uninstallTargets(installedRow);
  ASSERT_EQ(targets.size(), 1u);
  EXPECT_EQ(targets[0], "/Apps/calc.bin");
  EXPECT_TRUE(appstore::appDataDeleteTarget(installedRow, outDir));
  EXPECT_EQ(outDir, "/.crosspoint/apps/calc");

  installedRow.id = "../escape";
  EXPECT_FALSE(appstore::appDataDeleteTarget(installedRow, outDir));
  EXPECT_TRUE(outDir.empty());
  EXPECT_TRUE(appstore::uninstallTargets(installedRow).empty());
}

}  // namespace
