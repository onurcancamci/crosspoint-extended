#pragma once

#include <cstddef>
#include <cstdint>

namespace appruntime {

constexpr uint32_t kHostAbiVersion = 2;
constexpr uint32_t kMaxAppFileBytes = 4U * 1024U * 1024U;
// C++ SDK apps carry per-function/per-COMDAT sections and relocations; the
// pinned toolchain emits several hundred for Calculator/Chess/Sudoku. Keep a
// bounded cap for malformed files while accepting real C++ app binaries.
constexpr uint16_t kMaxElfSections = 4096;
constexpr uint32_t kMaxInitArrayRanges = 8;

struct AppMetadata {
  char id[32] = {};
  char name[48] = {};
  uint16_t appVersion = 0;
  uint32_t requiredAbi = 0;
};

enum class AppError : uint8_t {
  Ok = 0,
  InvalidElf,
  Truncated,
  TooLarge,
  UnsupportedElf,
  InvalidSectionTable,
  MissingMetadata,
  InvalidMetadata,
  UnsupportedAbi,
  MissingEntry,
  MissingSymbol,
  UnsupportedRelocation,
  InvalidRelocation,
  AllocationFailed,
  UnsupportedPlatform,
};

struct AppErrorInfo {
  AppError error = AppError::Ok;
  char detail[80] = {};
};

const char* errorName(AppError error);

struct HostSymbol {
  const char* name;
  uint32_t address;
};

struct HostSymbolTable {
  const HostSymbol* symbols = nullptr;
  uint32_t count = 0;
  uint32_t abiVersion = 0;
};

// The loader writes code through writePtr (the CPU data-bus view) and resolves
// code pointers to execAddr (the instruction-bus view of the same memory, if
// the platform has separate aliases). Data is addressed directly by addr.
struct AppMemory {
  void* ctx = nullptr;
  bool (*allocExec)(void* ctx, uint32_t size, uint32_t alignment, uint8_t** writePtr, uint32_t* execAddr) = nullptr;
  bool (*allocData)(void* ctx, uint32_t size, uint32_t alignment, uint8_t** addrPtr) = nullptr;
  void (*freeExec)(void* ctx, uint8_t* writePtr) = nullptr;
  void (*freeData)(void* ctx, uint8_t* dataPtr) = nullptr;
  // Optional: called after all sections and relocations are written and before
  // the entry point is returned. Platforms that execute code through a second
  // mapping (e.g. PSRAM mapped on the instruction bus) commit caches here.
  bool (*commitExec)(void* ctx, uint8_t* writePtr, uint32_t execAddr, uint32_t size) = nullptr;
};

struct InitArrayRange {
  uint8_t* entries = nullptr;
  uint32_t count = 0;
};

struct LoadedApp {
  uint8_t* execWritePtr = nullptr;
  uint8_t* dataPtr = nullptr;
  uint32_t execBase = 0;
  uint32_t dataBase = 0;
  uint32_t codeSize = 0;
  uint32_t dataSize = 0;
  uint32_t entryAddress = 0;
  InitArrayRange initArrays[kMaxInitArrayRanges]{};
  uint32_t initArrayRangeCount = 0;
  AppMetadata metadata{};
};

// Reads and validates only the ELF metadata. `data` holds the whole app file.
bool parseMetadata(const uint8_t* data, size_t size, AppMetadata& out, AppErrorInfo& error);

// Bounded random-access reader used by the scanner so listing large apps does
// not load the whole file. readAt must fill exactly `length` bytes from
// `offset` (already range-checked against size) and return false on I/O error.
struct AppFileReader {
  void* ctx = nullptr;
  uint64_t size = 0;
  bool (*readAt)(void* ctx, uint32_t offset, void* buffer, uint32_t length) = nullptr;
};

// Reads and validates only the ELF header, section table, section-name table
// and .crosspoint_app metadata through reader with bounded reads.
bool parseMetadataFromReader(const AppFileReader& reader, AppMetadata& out, AppErrorInfo& error);

// Invoked for each non-null .init_array entry after relocation, in section and
// table order. The firmware callback calls the constructor at entryAddress;
// host tests use it to verify discovery/order without executing Xtensa code.
using InitArrayInvoke = void (*)(void* ctx, uint32_t entryAddress);
void runInitArray(const LoadedApp& app, InitArrayInvoke invoke, void* ctx);

// Validates the ELF, loads SHF_ALLOC sections into executable/data memory,
// resolves undefined symbols from `hosts`, applies Xtensa RELA relocations and
// returns the entry address. The file bytes are no longer needed afterwards.
bool loadApp(const uint8_t* data, size_t size, const HostSymbolTable& hosts, const AppMemory& memory, LoadedApp& out,
             AppErrorInfo& error);

void unloadApp(LoadedApp& app, const AppMemory& memory);

}  // namespace appruntime
