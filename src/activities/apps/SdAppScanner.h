#pragma once

#include <vector>

#include "SdAppCache.h"

// Lists /Apps top-level *.bin files from directory entries only (name, size,
// mtime). Treats a missing /Apps as a valid empty listing, while an open/read
// error returns IoError so callers do not overwrite a previous cache.
SdAppsListStatus listSdApps(std::vector<SdAppListingEntry>& out);

// Runs the full ELF metadata scan for the given listing. Files with unreadable
// or invalid ELF/metadata are still listed (by file stem) so selecting them can
// show the loader's rejection message.
void scanSdApps(const std::vector<SdAppListingEntry>& listing, std::vector<SdAppEntry>& out);

bool readSdAppsCache(std::vector<SdAppEntry>& out);
bool writeSdAppsCache(const std::vector<SdAppEntry>& entries);

// Loads the Apps menu contents using the persistent cache when it matches the
// live /Apps listing, otherwise scans metadata and rewrites the cache.
void loadSdApps(std::vector<SdAppEntry>& out);
