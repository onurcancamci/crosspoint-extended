#pragma once

#include <AppElf.h>

#include <string>
#include <vector>

struct SdAppEntry {
  std::string path;
  std::string displayName;
  appruntime::AppMetadata metadata{};
  bool validMetadata = false;
};

// Scans /Apps/*.bin without loading or executing apps. Files with unreadable
// or invalid ELF/metadata are still listed (by file name) so selecting them can
// show the loader's rejection message.
void scanSdApps(std::vector<SdAppEntry>& out);
