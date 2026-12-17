#include "AppHostSupport.h"

#include <cstring>

namespace appruntime {
namespace {

bool isSlashSeparatedSegmentEnd(const char c) { return c == '/' || c == '\0'; }

bool isDirectorySegment(const char* path, const size_t end, const size_t length) {
  if (length == 1 && path[end - 1] == '.') return true;
  if (length == 2 && path[end - 2] == '.' && path[end - 1] == '.') return true;
  return false;
}

}  // namespace

void copyInputSnapshot(const cp_input_snapshot_t& source, cp_input_snapshot_t* caller) {
  if (caller == nullptr) return;
  const uint32_t sourceSize = static_cast<uint32_t>(sizeof(source));
  const uint32_t requestedSize = caller->struct_size;
  const uint32_t copySize = requestedSize < sourceSize ? requestedSize : sourceSize;
  if (copySize >= sizeof(uint32_t)) {
    std::memcpy(caller, &source, copySize);
    caller->struct_size = copySize;
  }
}

bool validAbsoluteStoragePath(const char* path) {
  if (path == nullptr || path[0] != '/') return false;
  const size_t length = std::strlen(path);
  if (length < 2 || length >= kMaxAppStoragePathBytes) return false;
  if (path[length - 1] == '/') return false;

  size_t segmentStart = 1;
  for (size_t i = 1; i <= length; ++i) {
    const char c = path[i];
    if (!isSlashSeparatedSegmentEnd(c)) {
      const unsigned char uc = static_cast<unsigned char>(c);
      if (uc < 0x20 || uc == 0x7F || c == '\\') return false;
      continue;
    }
    const size_t segmentLength = i - segmentStart;
    if (segmentLength == 0) return false;
    if (isDirectorySegment(path, i, segmentLength)) return false;
    segmentStart = i + 1;
  }
  return true;
}

bool makeStorageTempPath(const char* path, char* out, size_t outSize) {
  if (!validAbsoluteStoragePath(path) || out == nullptr) return false;
  const size_t length = std::strlen(path);
  if (length + 5 > outSize) return false;
  std::memcpy(out, path, length);
  std::memcpy(out + length, ".tmp", 5);
  return true;
}

bool makeStorageParentPath(const char* path, char* out, size_t outSize) {
  if (!validAbsoluteStoragePath(path) || out == nullptr) return false;
  const char* lastSlash = std::strrchr(path, '/');
  if (lastSlash == nullptr) return false;
  const size_t parentLength = static_cast<size_t>(lastSlash - path);
  if (parentLength == 0) {
    if (outSize < 2) return false;
    out[0] = '/';
    out[1] = '\0';
    return true;
  }
  if (parentLength + 1 > outSize) return false;
  std::memcpy(out, path, parentLength);
  out[parentLength] = '\0';
  return true;
}

bool prepareStorageWritePath(const StoragePathOps& ops, const char* path, char* tmpPath, size_t tmpPathSize) {
  if (ops.ensureDirectory == nullptr) return false;
  if (!validAbsoluteStoragePath(path)) return false;
  if (!makeStorageTempPath(path, tmpPath, tmpPathSize)) return false;

  char parent[kMaxAppStoragePathBytes];
  if (!makeStorageParentPath(path, parent, sizeof(parent))) return false;
  if (std::strcmp(parent, "/") != 0 && !ops.ensureDirectory(ops.ctx, parent)) return false;
  return true;
}

bool commitStorageWrite(const StoragePathOps& ops, const char* tmpPath, const char* path) {
  if (ops.replaceFile == nullptr || tmpPath == nullptr || path == nullptr) return false;
  if (ops.replaceFile(ops.ctx, tmpPath, path)) return true;
  if (ops.removePath != nullptr) ops.removePath(ops.ctx, tmpPath);
  return false;
}

bool deleteStoragePath(const StoragePathOps& ops, const char* path) {
  if (ops.removePath == nullptr || !validAbsoluteStoragePath(path)) return false;
  char tmpPath[kMaxAppStorageTempPathBytes];
  if (makeStorageTempPath(path, tmpPath, sizeof(tmpPath))) {
    ops.removePath(ops.ctx, tmpPath);
  }
  return ops.removePath(ops.ctx, path);
}

bool mkdirStoragePath(const StoragePathOps& ops, const char* path) {
  if (ops.ensureDirectory == nullptr || !validAbsoluteStoragePath(path)) return false;
  return ops.ensureDirectory(ops.ctx, path);
}

}  // namespace appruntime
