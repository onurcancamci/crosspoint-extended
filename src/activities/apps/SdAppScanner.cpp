#include "SdAppScanner.h"

#include <HalStorage.h>
#include <Logging.h>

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

bool readFileAt(void* ctx, const uint32_t offset, void* buffer, const uint32_t length) {
  auto* file = static_cast<HalFile*>(ctx);
  if (file == nullptr || !file->seekSet(offset)) return false;
  return file->read(buffer, length) == static_cast<int>(length);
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
        if (appruntime::parseMetadataFromReader(reader, app.metadata, error)) {
          app.validMetadata = true;
          app.displayName = app.metadata.name;
        } else {
          LOG_ERR("APPS", "Invalid app %s: %s%s%s", app.path.c_str(), appruntime::errorName(error.error),
                  error.detail[0] != '\0' ? " - " : "", error.detail);
        }
      }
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
