#pragma once

#include <cstddef>
#include <cstdint>

#include "../../include/crosspoint_apps/cp_app.h"

namespace appruntime {

// Maximum storage path buffer size, including the trailing NUL. Paths longer
// than this are rejected by the unscoped storage path APIs.
constexpr size_t kMaxAppStoragePathBytes = 200;
constexpr size_t kMaxAppStorageTempPathBytes = kMaxAppStoragePathBytes + 4;

// Copies a complete input snapshot into a caller-provided structure using the
// caller's struct_size. Older ABI v1 callers (32-byte snapshot) receive only
// the v1 prefix; newer callers receive the appended ABI v2 touch/swipe fields.
void copyInputSnapshot(const cp_input_snapshot_t& source, cp_input_snapshot_t* caller);

// Absolute SD path validation for ABI v2 unscoped storage: must start with '/',
// contain no empty, '.' or '..' segments, no trailing slash, no control bytes
// or backslashes, and fit in kMaxAppStoragePathBytes including the NUL.
bool validAbsoluteStoragePath(const char* path);

// Builds "<path>.tmp" in out. Returns false if path is invalid or out is too
// small.
bool makeStorageTempPath(const char* path, char* out, size_t outSize);

// Builds the parent directory of an absolute path ("/file" -> "/"). Returns
// false if path is invalid or out is too small.
bool makeStorageParentPath(const char* path, char* out, size_t outSize);

// Minimal filesystem operations the path helpers need. Firmware wires these to
// HalStorage; host tests use an in-memory implementation.
struct StoragePathOps {
  void* ctx = nullptr;
  bool (*ensureDirectory)(void* ctx, const char* path) = nullptr;
  bool (*removePath)(void* ctx, const char* path) = nullptr;
  bool (*replaceFile)(void* ctx, const char* tmpPath, const char* path) = nullptr;
};

// Validates an absolute path, computes its temp path, and creates its parent
// directory (except "/") before a write is opened.
bool prepareStorageWritePath(const StoragePathOps& ops, const char* path, char* tmpPath, size_t tmpPathSize);

// Commits a completed temp file over path, removing the temp file if replace
// fails.
bool commitStorageWrite(const StoragePathOps& ops, const char* tmpPath, const char* path);

bool deleteStoragePath(const StoragePathOps& ops, const char* path);
bool mkdirStoragePath(const StoragePathOps& ops, const char* path);

}  // namespace appruntime
