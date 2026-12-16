#include "SdAppScanner.h"

#include <HalMemory.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cstring>

namespace {

bool hasBinExtension(const char* name) {
  const size_t length = std::strlen(name);
  if (length <= 4) return false;
  const char* ext = name + length - 4;
  return ext[0] == '.' && (ext[1] == 'b' || ext[1] == 'B') && (ext[2] == 'i' || ext[2] == 'I') &&
         (ext[3] == 'n' || ext[3] == 'N');
}

std::string stemOf(const char* name) {
  std::string stem(name);
  if (stem.size() > 4) stem.resize(stem.size() - 4);
  return stem;
}

struct AppBytes {
  HalMemory::PsramBuffer psram;
  std::unique_ptr<uint8_t[]> fallback;
  uint8_t* data = nullptr;
  size_t size = 0;
};

bool readWholeFile(const std::string& path, AppBytes& out) {
  HalFile file = Storage.open(path.c_str(), O_RDONLY);
  if (!file || !file.isOpen() || file.isDirectory()) return false;
  const uint64_t size64 = file.fileSize64();
  if (size64 == 0 || size64 > appruntime::kMaxAppFileBytes) return false;
  const size_t size = static_cast<size_t>(size64);
  if (HalMemory::getPsramHeap().totalBytes > 0) {
    out.psram = HalMemory::allocatePsram(size);
    out.data = out.psram.get();
  }
  if (out.data == nullptr) {
    out.fallback = makeUniqueNoThrow<uint8_t[]>(size);
    if (!out.fallback) return false;
    out.data = out.fallback.get();
  }
  out.size = size;
  const int read = file.read(out.data, size);
  return read == static_cast<int>(size);
}

}  // namespace

void scanSdApps(std::vector<SdAppEntry>& out) {
  out.clear();
  HalFile dir = Storage.open("/Apps");
  if (!dir || !dir.isDirectory()) return;

  dir.rewindDirectory();
  char name[128];
  for (HalFile entry = dir.openNextFile(); entry; entry = dir.openNextFile()) {
    if (entry.isDirectory()) continue;
    const size_t nameLen = entry.getName(name, sizeof(name));
    if (nameLen == 0 || name[0] == '.' || !hasBinExtension(name)) continue;

    SdAppEntry app;
    app.path = std::string("/Apps/") + name;
    app.displayName = stemOf(name);
    AppBytes bytes;
    if (readWholeFile(app.path, bytes)) {
      appruntime::AppErrorInfo error{};
      if (appruntime::parseMetadata(bytes.data, bytes.size, app.metadata, error)) {
        app.validMetadata = true;
        app.displayName = app.metadata.name;
      } else {
        LOG_ERR("APPS", "Invalid app %s: %s%s%s", app.path.c_str(), appruntime::errorName(error.error),
                error.detail[0] != '\0' ? " - " : "", error.detail);
      }
    } else {
      LOG_ERR("APPS", "Cannot read app file %s", app.path.c_str());
    }
    out.push_back(std::move(app));
  }

  std::sort(out.begin(), out.end(), [](const SdAppEntry& a, const SdAppEntry& b) {
    const size_t n = std::min(a.displayName.size(), b.displayName.size());
    for (size_t i = 0; i < n; ++i) {
      const unsigned char ca = static_cast<unsigned char>(a.displayName[i]);
      const unsigned char cb = static_cast<unsigned char>(b.displayName[i]);
      const unsigned char la = ca >= 'A' && ca <= 'Z' ? ca + 32 : ca;
      const unsigned char lb = cb >= 'A' && cb <= 'Z' ? cb + 32 : cb;
      if (la != lb) return la < lb;
    }
    return a.displayName.size() < b.displayName.size();
  });
}
