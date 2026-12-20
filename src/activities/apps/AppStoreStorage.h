#pragma once

#include <AppElf.h>

#include <string>

#include "AppStoreLogic.h"

namespace appstore {

enum class AppVerifyError : uint8_t {
  Ok,
  OpenFailed,
  SizeMismatch,
  ShaMismatch,
  InvalidMetadata,
  MetadataMismatch,
  IncompatibleAbi,
};

// Parse a schema-v1 catalog file with the bounded streaming parser. Returns
// false on file I/O, size, JSON or catalog-level validation failure.
bool parseCatalogFile(const char* path, Catalog& out);

// Read the cached catalog; a missing or invalid cache is ignored and an
// invalid cache file is removed.
bool loadCatalogCache(Catalog& out);
// Write the catalog atomically to /.crosspoint/app-store.json.
bool saveCatalogCache(const Catalog& catalog);

bool computeFileSha256Hex(const char* path, std::string& outHex);
AppVerifyError verifyAppFile(const char* path, const CatalogApp& entry, appruntime::AppMetadata* metadataOut = nullptr);

// Remove stale /Apps/.appstore-* files left by an interrupted transfer.
void cleanupStaleAppStoreTemps();
// Remove other /Apps/*.bin files whose metadata id equals the installed id.
void cleanupDuplicateAppBinaries(const std::string& id, const std::string& canonicalPath);

}  // namespace appstore
