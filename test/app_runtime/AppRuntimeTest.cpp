#include <AppElf.h>
#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

using appruntime::AppError;
using appruntime::AppErrorInfo;
using appruntime::AppMemory;
using appruntime::AppMetadata;
using appruntime::HostSymbol;
using appruntime::HostSymbolTable;
using appruntime::LoadedApp;

constexpr uint32_t kShfWrite = 0x1;
constexpr uint32_t kShfAlloc = 0x2;
constexpr uint32_t kShfExec = 0x4;
constexpr uint32_t kShtProgbits = 1;
constexpr uint32_t kShtSymtab = 2;
constexpr uint32_t kShtStrtab = 3;
constexpr uint32_t kShtRela = 4;
constexpr uint32_t kShtNobits = 8;
constexpr uint32_t kShtInitArray = 14;

void put16(std::vector<uint8_t>& out, size_t off, uint16_t value) {
  out[off] = static_cast<uint8_t>(value);
  out[off + 1] = static_cast<uint8_t>(value >> 8);
}

void put32(std::vector<uint8_t>& out, size_t off, uint32_t value) {
  out[off] = static_cast<uint8_t>(value);
  out[off + 1] = static_cast<uint8_t>(value >> 8);
  out[off + 2] = static_cast<uint8_t>(value >> 16);
  out[off + 3] = static_cast<uint8_t>(value >> 24);
}

uint32_t get32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}

struct SectionSpec {
  std::string name;
  uint32_t type = 0;
  uint32_t flags = 0;
  std::vector<uint8_t> data;
  uint32_t nobitsSize = 0;
  uint32_t alignment = 1;
  uint32_t link = 0;
  uint32_t info = 0;
  uint32_t entsize = 0;
};

std::vector<uint8_t> makeMetadata(const char* id, const char* name, uint16_t version, uint32_t abi) {
  std::vector<uint8_t> meta(92, 0);
  put32(meta, 0, 0x50415043u);
  put16(meta, 4, 92);
  put16(meta, 6, version);
  put32(meta, 8, abi);
  std::memcpy(meta.data() + 12, id, std::strlen(id) + 1);
  std::memcpy(meta.data() + 44, name, std::strlen(name) + 1);
  return meta;
}

struct ElfFixture {
  std::vector<uint8_t> bytes;
  uint32_t hostLiteralOffset = 16;
  uint32_t nearLiteralOffset = 20;
  uint32_t rodataLiteralOffset = 24;
  uint32_t l32rOffset = 3;
  uint32_t call8Offset = 6;
  uint32_t entryOffset = 0;
};

ElfFixture makeFixture(bool withUnknownReloc = false, uint32_t requiredAbi = 1, bool withInitArray = false,
                       size_t extraSections = 0, bool withInPlaceAddend = false) {
  ElfFixture fixture;

  // .text: entry, l32r, call8, retw + literal pool at offsets 16/20/24.
  std::vector<uint8_t> text(36, 0);
  text[0] = 0x36;
  text[1] = 0x41;
  text[2] = 0x00;  // entry a1, 32
  // l32r a8, literal at offset 16 (already encoded by the assembler; the
  // loader preserves same-section relative relocations).
  text[3] = 0x81;
  text[4] = 0x03;
  text[5] = 0x00;
  // call8 host_near (patched by the loader).
  text[6] = 0x25;
  text[7] = 0x00;
  text[8] = 0x00;
  text[9] = 0x1d;
  text[10] = 0xf0;  // retw.n
  // Same-section LOOP instruction (op0=6, condition 7) must be preserved, not
  // rewritten with the compare-branch 12-bit offset encoding.
  text[12] = 0x76;
  text[13] = 0x8c;
  text[14] = 0x0f;
  if (withInPlaceAddend) {
    // Xtensa R_XTENSA_32 stores section-relative addends in the relocated word.
    text[24] = 1;
  }

  std::vector<uint8_t> rodata = {'h', 'i', 0};
  std::vector<uint8_t> data = {0x01, 0x00, 0x00, 0x00};

  std::vector<uint8_t> strtab(1, 0);
  auto addString = [&](const char* value) -> uint32_t {
    const uint32_t offset = static_cast<uint32_t>(strtab.size());
    strtab.insert(strtab.end(), value, value + std::strlen(value) + 1);
    return offset;
  };
  const uint32_t nameEntry = addString("cp_app_entry");
  const uint32_t nameHost = addString("host_fn");
  const uint32_t nameNear = addString("host_near");
  const uint32_t nameAbi = addString("cp_host_abi_version");
  const uint32_t nameInitFn = addString("init_fn");

  struct Sym {
    uint32_t name;
    uint32_t value;
    uint32_t size;
    uint8_t info;
    uint8_t other;
    uint16_t shndx;
  };
  std::vector<Sym> syms;
  syms.push_back({0, 0, 0, 0, 0, 0});              // 0 null
  syms.push_back({0, 0, 0, 3, 0, 1});              // 1 .text section
  syms.push_back({0, 0, 0, 3, 0, 5});              // 2 .rodata section
  syms.push_back({0, 0, 0, 3, 0, 6});              // 3 .crosspoint_app section
  syms.push_back({0, 0, 0, 3, 0, 7});              // 4 .data section
  syms.push_back({0, 0, 0, 3, 0, 8});              // 5 .bss section
  syms.push_back({nameEntry, 0, 10, 0x12, 0, 1});  // 6 cp_app_entry
  syms.push_back({nameHost, 0, 0, 0x10, 0, 0});    // 7 host_fn
  syms.push_back({nameNear, 0, 0, 0x10, 0, 0});    // 8 host_near
  syms.push_back({nameAbi, 0, 4, 0x11, 0, 0});     // 9 cp_host_abi_version
  syms.push_back({nameInitFn, 4, 0, 0x12, 0, 1});  // 10 init_fn in .text

  std::vector<uint8_t> symtab(syms.size() * 16, 0);
  for (size_t i = 0; i < syms.size(); ++i) {
    put32(symtab, i * 16 + 0, syms[i].name);
    put32(symtab, i * 16 + 4, syms[i].value);
    put32(symtab, i * 16 + 8, syms[i].size);
    symtab[i * 16 + 12] = syms[i].info;
    symtab[i * 16 + 13] = syms[i].other;
    put16(symtab, i * 16 + 14, syms[i].shndx);
  }

  struct Rela {
    uint32_t offset;
    uint32_t info;
    int32_t addend;
  };
  std::vector<Rela> relas = {
      {fixture.hostLiteralOffset, (7u << 8) | 1u, 0},
      {fixture.nearLiteralOffset, (8u << 8) | 1u, 0},
      {fixture.rodataLiteralOffset, (2u << 8) | 1u, 0},
      {fixture.l32rOffset, (1u << 8) | 20u, 16},
      {12, (1u << 8) | 20u, 0x24},
      {fixture.l32rOffset, (7u << 8) | 11u, 0},
      {fixture.call8Offset, (8u << 8) | 20u, 0},
      {28, (9u << 8) | 1u, 0},
      {32, (9u << 8) | 1u, 0},
  };
  if (withUnknownReloc) {
    relas.push_back({28, (9u << 8) | 99u, 0});
  }
  std::vector<uint8_t> relaBytes(relas.size() * 12, 0);
  for (size_t i = 0; i < relas.size(); ++i) {
    put32(relaBytes, i * 12 + 0, relas[i].offset);
    put32(relaBytes, i * 12 + 4, relas[i].info);
    put32(relaBytes, i * 12 + 8, static_cast<uint32_t>(relas[i].addend));
  }

  std::vector<SectionSpec> sections;
  sections.push_back(SectionSpec{});                                              // 0 null
  sections.push_back({".text", kShtProgbits, kShfAlloc | kShfExec, text, 0, 4});  // 1
  sections.push_back({".rela.text", kShtRela, 0, relaBytes, 0, 4, 3, 1, 12});     // 2
  sections.push_back({".symtab", kShtSymtab, 0, symtab, 0, 4, 4, 1, 16});         // 3
  sections.push_back({".strtab", kShtStrtab, 0, strtab, 0, 1});                   // 4
  sections.push_back({".rodata", kShtProgbits, kShfAlloc, rodata, 0, 1});         // 5
  sections.push_back(
      {".crosspoint_app", kShtProgbits, kShfAlloc, makeMetadata("test", "Test App", 3, requiredAbi), 0, 4});  // 6
  sections.push_back({".data", kShtProgbits, kShfAlloc | kShfWrite, data, 0, 4});                             // 7
  sections.push_back({".bss", kShtNobits, kShfAlloc | kShfWrite, {}, 16, 4});                                 // 8
  if (withInitArray) {
    std::vector<uint8_t> initData(8, 0);
    std::vector<Rela> initRelas = {
        {0, (10u << 8) | 1u, 0},
        {4, (6u << 8) | 1u, 0},
    };
    std::vector<uint8_t> initRelaBytes(initRelas.size() * 12, 0);
    for (size_t i = 0; i < initRelas.size(); ++i) {
      put32(initRelaBytes, i * 12 + 0, initRelas[i].offset);
      put32(initRelaBytes, i * 12 + 4, initRelas[i].info);
      put32(initRelaBytes, i * 12 + 8, static_cast<uint32_t>(initRelas[i].addend));
    }
    const uint32_t initArrayIndex = static_cast<uint32_t>(sections.size());
    sections.push_back({".init_array", kShtInitArray, kShfAlloc | kShfWrite, initData, 0, 4, 0, 0, 4});
    sections.push_back({".rela.init_array", kShtRela, 0, initRelaBytes, 0, 4, 3, initArrayIndex, 12});
  }
  // Real C++ SDK apps emit hundreds of per-function/COMDAT sections and
  // matching relocation sections; inflate the fixture to cover that shape.
  for (size_t i = 0; i < extraSections; ++i) {
    sections.push_back({".pad", kShtProgbits, 0, {}, 0, 1});
  }
  const uint16_t shstrIndex = static_cast<uint16_t>(sections.size());
  sections.push_back({".shstrtab", kShtStrtab, 0, {}, 0, 1});

  std::vector<uint8_t> shstrtab(1, 0);
  std::vector<uint32_t> nameOffsets;
  for (const auto& section : sections) {
    if (section.name.empty()) {
      nameOffsets.push_back(0);
      continue;
    }
    const uint32_t offset = static_cast<uint32_t>(shstrtab.size());
    shstrtab.insert(shstrtab.end(), section.name.begin(), section.name.end());
    shstrtab.push_back(0);
    nameOffsets.push_back(offset);
  }
  sections[shstrIndex].data = shstrtab;

  std::vector<uint8_t> out(52, 0);
  out[0] = 0x7f;
  out[1] = 'E';
  out[2] = 'L';
  out[3] = 'F';
  out[4] = 1;
  out[5] = 1;
  out[6] = 1;
  put16(out, 16, 1);   // ET_REL
  put16(out, 18, 94);  // EM_XTENSA
  put32(out, 20, 1);
  put16(out, 40, 52);
  put16(out, 46, 40);
  put16(out, 48, static_cast<uint16_t>(sections.size()));
  put16(out, 50, shstrIndex);

  std::vector<uint32_t> offsets(sections.size(), 0);
  for (size_t i = 1; i < sections.size(); ++i) {
    if (sections[i].type == kShtNobits) continue;
    while (out.size() % sections[i].alignment != 0) out.push_back(0);
    offsets[i] = static_cast<uint32_t>(out.size());
    out.insert(out.end(), sections[i].data.begin(), sections[i].data.end());
  }
  while (out.size() % 4 != 0) out.push_back(0);
  const uint32_t shoff = static_cast<uint32_t>(out.size());
  put32(out, 32, shoff);
  out.resize(out.size() + sections.size() * 40, 0);
  for (size_t i = 0; i < sections.size(); ++i) {
    const size_t off = shoff + i * 40;
    const auto& sh = sections[i];
    put32(out, off + 0, nameOffsets[i]);
    put32(out, off + 4, sh.type);
    put32(out, off + 8, sh.flags);
    put32(out, off + 12, 0);
    put32(out, off + 16, offsets[i]);
    put32(out, off + 20, sh.type == kShtNobits ? sh.nobitsSize : static_cast<uint32_t>(sh.data.size()));
    put32(out, off + 24, sh.link);
    put32(out, off + 28, sh.info);
    put32(out, off + 32, sh.alignment);
    put32(out, off + 36, sh.entsize);
  }
  fixture.bytes = std::move(out);
  return fixture;
}

struct AllocState {
  std::vector<std::unique_ptr<uint8_t[]>> execBlocks;
  std::vector<std::unique_ptr<uint8_t[]>> dataBlocks;
  uint32_t execBase = 0x40378000;
  uint32_t dataBase = 0x3c100000;
  bool commitCalled = false;
  uint8_t* commitWritePtr = nullptr;
  uint32_t commitExecAddr = 0;
  uint32_t commitSize = 0;
  bool commitResult = true;
};

AppMemory makeMemory(AllocState& state) {
  AppMemory memory{};
  memory.ctx = &state;
  memory.allocExec = [](void* ctx, uint32_t size, uint32_t alignment, uint8_t** writePtr, uint32_t* execAddr) {
    auto* s = static_cast<AllocState*>(ctx);
    (void)alignment;
    auto block = std::make_unique<uint8_t[]>(size);
    std::memset(block.get(), 0, size);
    *writePtr = block.get();
    *execAddr = s->execBase + static_cast<uint32_t>(s->execBlocks.size() * 0x1000);
    s->execBlocks.push_back(std::move(block));
    return true;
  };
  memory.allocData = [](void* ctx, uint32_t size, uint32_t alignment, uint8_t** addrPtr) {
    auto* s = static_cast<AllocState*>(ctx);
    (void)alignment;
    auto block = std::make_unique<uint8_t[]>(size);
    std::memset(block.get(), 0, size);
    *addrPtr = block.get();
    s->dataBlocks.push_back(std::move(block));
    return true;
  };
  memory.freeExec = [](void*, uint8_t*) {};
  memory.freeData = [](void*, uint8_t*) {};
  memory.commitExec = [](void* ctx, uint8_t* writePtr, uint32_t execAddr, uint32_t size) {
    auto* s = static_cast<AllocState*>(ctx);
    s->commitCalled = true;
    s->commitWritePtr = writePtr;
    s->commitExecAddr = execAddr;
    s->commitSize = size;
    return s->commitResult;
  };
  return memory;
}

struct HostSet {
  HostSymbol symbols[3]{};
  HostSymbolTable table{};
};

HostSet makeHosts(uint32_t hostAddr, uint32_t nearAddr, uint32_t abiAddr, uint32_t abi = 1) {
  HostSet set;
  set.symbols[0] = {"host_fn", hostAddr};
  set.symbols[1] = {"host_near", nearAddr};
  set.symbols[2] = {"cp_host_abi_version", abiAddr};
  set.table = {set.symbols, 3, abi};
  return set;
}

uint32_t decodeL32rTarget(const uint8_t* instruction, uint32_t pcAddress) {
  const uint32_t word = static_cast<uint32_t>(instruction[0]) | (static_cast<uint32_t>(instruction[1]) << 8) |
                        (static_cast<uint32_t>(instruction[2]) << 16);
  int32_t imm = static_cast<int32_t>((word >> 8) & 0xFFFF);
  if (imm >= 0x8000) imm -= 0x10000;
  return static_cast<uint32_t>(static_cast<int64_t>((pcAddress + 3u) & ~3u) + (static_cast<int64_t>(imm) << 2));
}

uint32_t decodeCall8Target(const uint8_t* instruction, uint32_t pcAddress) {
  const uint32_t word = static_cast<uint32_t>(instruction[0]) | (static_cast<uint32_t>(instruction[1]) << 8) |
                        (static_cast<uint32_t>(instruction[2]) << 16);
  int32_t imm = static_cast<int32_t>((word >> 6) & 0x3FFFF);
  if (imm >= 0x20000) imm -= 0x40000;
  return static_cast<uint32_t>(static_cast<int64_t>((pcAddress & ~3u) + 4u) + (static_cast<int64_t>(imm) << 2));
}

TEST(AppRuntime, ParsesMetadata) {
  const auto fixture = makeFixture();
  AppMetadata metadata{};
  AppErrorInfo error{};
  ASSERT_TRUE(appruntime::parseMetadata(fixture.bytes.data(), fixture.bytes.size(), metadata, error))
      << appruntime::errorName(error.error);
  EXPECT_EQ(std::string(metadata.id), "test");
  EXPECT_EQ(std::string(metadata.name), "Test App");
  EXPECT_EQ(metadata.appVersion, 3);
  EXPECT_EQ(metadata.requiredAbi, 1);
}

TEST(AppRuntime, AcceptsCxxAppsWithHundredsOfSections) {
  const auto fixture = makeFixture(false, 2, false, 800);
  AppMetadata metadata{};
  AppErrorInfo error{};
  ASSERT_TRUE(appruntime::parseMetadata(fixture.bytes.data(), fixture.bytes.size(), metadata, error))
      << appruntime::errorName(error.error) << ": " << error.detail;
  EXPECT_EQ(std::string(metadata.id), "test");

  AllocState state;
  const auto memory = makeMemory(state);
  const auto hosts = makeHosts(0x42001234, 0x40379000, 0x50000100, 2);
  LoadedApp app{};
  ASSERT_TRUE(appruntime::loadApp(fixture.bytes.data(), fixture.bytes.size(), hosts.table, memory, app, error))
      << appruntime::errorName(error.error) << ": " << error.detail;
  EXPECT_EQ(std::string(app.metadata.id), "test");
}

TEST(AppRuntime, RejectsCorruptElf) {
  auto fixture = makeFixture();
  AppMetadata metadata{};
  AppErrorInfo error{};
  EXPECT_FALSE(appruntime::parseMetadata(fixture.bytes.data(), 20, metadata, error));
  EXPECT_EQ(error.error, AppError::Truncated);

  fixture.bytes[0] = 'X';
  EXPECT_FALSE(appruntime::parseMetadata(fixture.bytes.data(), fixture.bytes.size(), metadata, error));
  EXPECT_EQ(error.error, AppError::InvalidElf);
}

TEST(AppRuntime, LoadsAndRelocates) {
  const auto fixture = makeFixture();
  AllocState state;
  const auto memory = makeMemory(state);
  const auto hosts = makeHosts(0x42001234, 0x40379000, 0x50000100);
  LoadedApp app{};
  AppErrorInfo error{};
  ASSERT_TRUE(appruntime::loadApp(fixture.bytes.data(), fixture.bytes.size(), hosts.table, memory, app, error))
      << appruntime::errorName(error.error) << ": " << error.detail;

  ASSERT_NE(app.execWritePtr, nullptr);
  ASSERT_NE(app.dataPtr, nullptr);
  EXPECT_EQ(app.metadata.appVersion, 3);
  EXPECT_EQ(app.entryAddress, app.execBase);

  const uint8_t* code = app.execWritePtr;
  EXPECT_EQ(get32(code + fixture.hostLiteralOffset), 0x42001234u);
  EXPECT_EQ(get32(code + fixture.nearLiteralOffset), 0x40379000u);
  const uint32_t rodataAddr = app.dataBase;
  EXPECT_EQ(get32(code + fixture.rodataLiteralOffset), rodataAddr);
  EXPECT_EQ(std::string(reinterpret_cast<const char*>(app.dataPtr)), "hi");

  const uint32_t l32rTarget = decodeL32rTarget(code + fixture.l32rOffset, app.execBase + fixture.l32rOffset);
  EXPECT_EQ(l32rTarget, app.execBase + fixture.hostLiteralOffset);
  const uint8_t expectedLoop[3] = {0x76, 0x8c, 0x0f};
  EXPECT_EQ(std::memcmp(code + 12, expectedLoop, 3), 0);
  const uint32_t callTarget = decodeCall8Target(code + fixture.call8Offset, app.execBase + fixture.call8Offset);
  EXPECT_EQ(callTarget, 0x40379000u);
}

TEST(AppRuntime, AppliesInPlaceXtensa32Addend) {
  const auto fixture = makeFixture(false, 1, false, 0, true);
  AllocState state;
  const auto memory = makeMemory(state);
  const auto hosts = makeHosts(0x42001234, 0x40379000, 0x50000100);
  LoadedApp app{};
  AppErrorInfo error{};
  ASSERT_TRUE(appruntime::loadApp(fixture.bytes.data(), fixture.bytes.size(), hosts.table, memory, app, error))
      << appruntime::errorName(error.error) << ": " << error.detail;
  EXPECT_EQ(get32(app.execWritePtr + fixture.rodataLiteralOffset), app.dataBase + 1u);
  EXPECT_EQ(std::string(reinterpret_cast<const char*>(app.dataPtr + 1)), "i");
}

TEST(AppRuntime, CommitsExecutableMemoryAfterRelocations) {
  const auto fixture = makeFixture();
  AllocState state;
  const auto memory = makeMemory(state);
  const auto hosts = makeHosts(0x42001234, 0x40379000, 0x50000100);
  LoadedApp app{};
  AppErrorInfo error{};
  ASSERT_TRUE(appruntime::loadApp(fixture.bytes.data(), fixture.bytes.size(), hosts.table, memory, app, error))
      << appruntime::errorName(error.error) << ": " << error.detail;
  EXPECT_TRUE(state.commitCalled);
  EXPECT_EQ(state.commitWritePtr, app.execWritePtr);
  EXPECT_EQ(state.commitExecAddr, app.execBase);
  EXPECT_EQ(state.commitSize, app.codeSize);
}

TEST(AppRuntime, FailsLoadWhenExecCommitFails) {
  const auto fixture = makeFixture();
  AllocState state;
  state.commitResult = false;
  const auto memory = makeMemory(state);
  const auto hosts = makeHosts(0x42001234, 0x40379000, 0x50000100);
  LoadedApp app{};
  AppErrorInfo error{};
  EXPECT_FALSE(appruntime::loadApp(fixture.bytes.data(), fixture.bytes.size(), hosts.table, memory, app, error));
  EXPECT_EQ(error.error, AppError::AllocationFailed);
  EXPECT_EQ(app.execWritePtr, nullptr);
  EXPECT_EQ(app.dataPtr, nullptr);
}

TEST(AppRuntime, SameAppRelocatesAgainstShiftedFirmwareSymbols) {
  const auto fixture = makeFixture();
  const auto bytesBefore = fixture.bytes;
  AllocState first;
  AllocState second;
  const auto memoryFirst = makeMemory(first);
  const auto memorySecond = makeMemory(second);
  const auto hostsFirst = makeHosts(0x42001234, 0x40379000, 0x50000100);
  const auto hostsSecond = makeHosts(0x4200BEEF, 0x4037A400, 0x50000F00);
  LoadedApp appFirst{};
  LoadedApp appSecond{};
  AppErrorInfo error{};
  ASSERT_TRUE(
      appruntime::loadApp(fixture.bytes.data(), fixture.bytes.size(), hostsFirst.table, memoryFirst, appFirst, error))
      << appruntime::errorName(error.error);
  ASSERT_TRUE(appruntime::loadApp(fixture.bytes.data(), fixture.bytes.size(), hostsSecond.table, memorySecond,
                                  appSecond, error))
      << appruntime::errorName(error.error);
  EXPECT_EQ(fixture.bytes, bytesBefore);
  EXPECT_EQ(get32(appFirst.execWritePtr + fixture.hostLiteralOffset), 0x42001234u);
  EXPECT_EQ(get32(appSecond.execWritePtr + fixture.hostLiteralOffset), 0x4200BEEFu);
  EXPECT_NE(decodeCall8Target(appFirst.execWritePtr + fixture.call8Offset, appFirst.execBase + fixture.call8Offset),
            decodeCall8Target(appSecond.execWritePtr + fixture.call8Offset, appSecond.execBase + fixture.call8Offset));
}

TEST(AppRuntime, RejectsMissingSymbolWithName) {
  const auto fixture = makeFixture();
  AllocState state;
  const auto memory = makeMemory(state);
  const HostSymbolTable hosts{nullptr, 0, 1};
  LoadedApp app{};
  AppErrorInfo error{};
  EXPECT_FALSE(appruntime::loadApp(fixture.bytes.data(), fixture.bytes.size(), hosts, memory, app, error));
  EXPECT_EQ(error.error, AppError::MissingSymbol);
  EXPECT_NE(std::string(error.detail).find("host_fn"), std::string::npos);
}

TEST(AppRuntime, RejectsNewerAbi) {
  const auto fixture = makeFixture(false, 2);
  AllocState state;
  const auto memory = makeMemory(state);
  const auto hosts = makeHosts(0x42001234, 0x40379000, 0x50000100, 1);
  LoadedApp app{};
  AppErrorInfo error{};
  EXPECT_FALSE(appruntime::loadApp(fixture.bytes.data(), fixture.bytes.size(), hosts.table, memory, app, error));
  EXPECT_EQ(error.error, AppError::UnsupportedAbi);
}

TEST(AppRuntime, RejectsUnknownRelocation) {
  const auto fixture = makeFixture(true);
  AllocState state;
  const auto memory = makeMemory(state);
  const auto hosts = makeHosts(0x42001234, 0x40379000, 0x50000100);
  LoadedApp app{};
  AppErrorInfo error{};
  EXPECT_FALSE(appruntime::loadApp(fixture.bytes.data(), fixture.bytes.size(), hosts.table, memory, app, error));
  EXPECT_EQ(error.error, AppError::UnsupportedRelocation);
}

TEST(AppRuntime, LoadsAbi1AppOnAbi2Host) {
  const auto fixture = makeFixture(false, 1);
  AllocState state;
  const auto memory = makeMemory(state);
  const auto hosts = makeHosts(0x42001234, 0x40379000, 0x50000100, 2);
  LoadedApp app{};
  AppErrorInfo error{};
  ASSERT_TRUE(appruntime::loadApp(fixture.bytes.data(), fixture.bytes.size(), hosts.table, memory, app, error))
      << appruntime::errorName(error.error) << ": " << error.detail;
  EXPECT_EQ(app.metadata.requiredAbi, 1u);
}

TEST(AppRuntime, ScansLargeFileMetadataWithBoundedReads) {
  auto fixture = makeFixture();
  std::vector<uint8_t> large = fixture.bytes;
  const size_t targetSize = 1024U * 1024U;
  ASSERT_LT(large.size(), targetSize);
  large.resize(targetSize, 0);

  struct MemoryReader {
    const std::vector<uint8_t>* bytes = nullptr;
    uint64_t totalRead = 0;
    uint32_t maxRead = 0;
    uint32_t readCount = 0;
  } state{&large};
  const appruntime::AppFileReader reader{
      &state,
      large.size(),
      [](void* ctx, uint32_t offset, void* buffer, uint32_t length) {
        auto* s = static_cast<MemoryReader*>(ctx);
        if (static_cast<uint64_t>(offset) + length > s->bytes->size()) return false;
        std::memcpy(buffer, s->bytes->data() + offset, length);
        s->totalRead += length;
        s->maxRead = length > s->maxRead ? length : s->maxRead;
        ++s->readCount;
        return true;
      },
  };
  AppMetadata metadata{};
  AppErrorInfo error{};
  ASSERT_TRUE(appruntime::parseMetadataFromReader(reader, metadata, error))
      << appruntime::errorName(error.error) << ": " << error.detail;
  EXPECT_EQ(std::string(metadata.id), "test");
  EXPECT_EQ(std::string(metadata.name), "Test App");
  EXPECT_GT(large.size(), 512U * 1024U);
  EXPECT_LT(static_cast<size_t>(state.totalRead), 4096u);
  EXPECT_LE(state.maxRead, 128u);

  appruntime::AppFileReader oversized = reader;
  oversized.size = static_cast<uint64_t>(appruntime::kMaxAppFileBytes) + 1;
  EXPECT_FALSE(appruntime::parseMetadataFromReader(oversized, metadata, error));
  EXPECT_EQ(error.error, AppError::TooLarge);
}

TEST(AppRuntime, RunsInitArrayEntriesInOrder) {
  const auto fixture = makeFixture(false, 2, true);
  AllocState state;
  const auto memory = makeMemory(state);
  const auto hosts = makeHosts(0x42001234, 0x40379000, 0x50000100, 2);
  LoadedApp app{};
  AppErrorInfo error{};
  ASSERT_TRUE(appruntime::loadApp(fixture.bytes.data(), fixture.bytes.size(), hosts.table, memory, app, error))
      << appruntime::errorName(error.error) << ": " << error.detail;
  ASSERT_EQ(app.initArrayRangeCount, 1u);
  ASSERT_EQ(app.initArrays[0].count, 2u);

  struct Records {
    std::vector<uint32_t> entries;
  } records;
  appruntime::runInitArray(
      app, [](void* ctx, uint32_t entryAddress) { static_cast<Records*>(ctx)->entries.push_back(entryAddress); },
      &records);
  ASSERT_EQ(records.entries.size(), 2u);
  EXPECT_EQ(records.entries[0], app.execBase + 4u);
  EXPECT_EQ(records.entries[1], app.execBase);
}

TEST(AppRuntime, TrackedAbi1TallyBinaryLoadsOnAbi2Host) {
  const std::string root = CROSSPOINT_REPO_ROOT;
  std::ifstream appFile(root + "/apps/tally/build/tally.bin", std::ios::binary);
  ASSERT_TRUE(appFile.good());
  std::vector<uint8_t> tallyBytes((std::istreambuf_iterator<char>(appFile)), {});
  ASSERT_GT(tallyBytes.size(), 64u);
  std::ifstream manifest(root + "/scripts/app_exports.txt");
  ASSERT_TRUE(manifest.good());
  std::vector<std::string> names;
  std::string line;
  while (std::getline(manifest, line)) {
    const size_t comment = line.find('#');
    if (comment != std::string::npos) line.resize(comment);
    while (!line.empty() && (line.back() == ' ' || line.back() == '\t' || line.back() == '\r')) line.pop_back();
    if (!line.empty()) names.push_back(line);
  }
  std::vector<HostSymbol> symbols;
  for (size_t i = 0; i < names.size(); ++i) {
    symbols.push_back({names[i].c_str(), static_cast<uint32_t>(0x42001000u + i * 0x40u)});
  }
  const HostSymbolTable hosts{symbols.data(), static_cast<uint32_t>(symbols.size()), appruntime::kHostAbiVersion};
  AllocState state;
  const auto memory = makeMemory(state);
  LoadedApp app{};
  AppErrorInfo error{};
  ASSERT_TRUE(appruntime::loadApp(tallyBytes.data(), tallyBytes.size(), hosts, memory, app, error))
      << appruntime::errorName(error.error) << ": " << error.detail;
  EXPECT_EQ(std::string(app.metadata.id), "tally");
  EXPECT_EQ(app.metadata.requiredAbi, 1u);
}

TEST(AppRuntime, TallyLoadsAfterFirmwareSymbolShift) {
  const std::string root = CROSSPOINT_REPO_ROOT;
  const std::string probe =
      "command -v xtensa-esp32s3-elf-gcc >/dev/null 2>&1 || "
      "test -x \"$HOME/.platformio/packages/toolchain-xtensa-esp-elf/bin/xtensa-esp32s3-elf-gcc\" || "
      "test -x /root/.platformio/packages/toolchain-xtensa-esp-elf/bin/xtensa-esp32s3-elf-gcc";
  if (std::system(probe.c_str()) != 0) {
    GTEST_SKIP() << "Xtensa toolchain not installed";
  }
  const std::string output = "/tmp/crosspoint_tally_test.bin";
  const std::string command =
      "cd \"" + root + "\" && python3 scripts/build_app.py apps/tally --output \"" + output + "\" >/dev/null";
  ASSERT_EQ(std::system(command.c_str()), 0);
  std::ifstream appFile(output, std::ios::binary);
  ASSERT_TRUE(appFile.good());
  std::vector<uint8_t> tallyBytes((std::istreambuf_iterator<char>(appFile)), {});
  ASSERT_GT(tallyBytes.size(), 64u);
  const auto hashBytes = [](const std::vector<uint8_t>& bytes) {
    uint64_t hash = 1469598103934665603ull;
    for (uint8_t byte : bytes) {
      hash ^= byte;
      hash *= 1099511628211ull;
    }
    return hash;
  };
  const uint64_t beforeHash = hashBytes(tallyBytes);

  std::ifstream manifest(root + "/scripts/app_exports.txt");
  ASSERT_TRUE(manifest.good());
  std::vector<std::string> names;
  std::string line;
  while (std::getline(manifest, line)) {
    const size_t comment = line.find('#');
    if (comment != std::string::npos) line.resize(comment);
    while (!line.empty() && (line.back() == ' ' || line.back() == '\t' || line.back() == '\r')) line.pop_back();
    if (!line.empty()) names.push_back(line);
  }
  ASSERT_FALSE(names.empty());
  std::vector<HostSymbol> firstSymbols;
  std::vector<HostSymbol> secondSymbols;
  for (size_t i = 0; i < names.size(); ++i) {
    firstSymbols.push_back({names[i].c_str(), static_cast<uint32_t>(0x42001000u + i * 0x40u)});
    secondSymbols.push_back({names[i].c_str(), static_cast<uint32_t>(0x42008000u + i * 0x40u)});
  }
  const HostSymbolTable firstHosts{firstSymbols.data(), static_cast<uint32_t>(firstSymbols.size()),
                                   appruntime::kHostAbiVersion};
  const HostSymbolTable secondHosts{secondSymbols.data(), static_cast<uint32_t>(secondSymbols.size()),
                                    appruntime::kHostAbiVersion};
  AllocState firstState;
  AllocState secondState;
  const auto firstMemory = makeMemory(firstState);
  const auto secondMemory = makeMemory(secondState);
  LoadedApp first{};
  LoadedApp second{};
  AppErrorInfo error{};
  ASSERT_TRUE(appruntime::loadApp(tallyBytes.data(), tallyBytes.size(), firstHosts, firstMemory, first, error))
      << appruntime::errorName(error.error) << ": " << error.detail;
  ASSERT_TRUE(appruntime::loadApp(tallyBytes.data(), tallyBytes.size(), secondHosts, secondMemory, second, error))
      << appruntime::errorName(error.error) << ": " << error.detail;
  EXPECT_EQ(hashBytes(tallyBytes), beforeHash);
  EXPECT_EQ(std::string(first.metadata.id), "tally");
  EXPECT_EQ(std::string(first.metadata.name), "Tally");
  EXPECT_EQ(first.metadata.requiredAbi, appruntime::kHostAbiVersion);
  ASSERT_EQ(first.codeSize, second.codeSize);
  ASSERT_EQ(first.dataSize, second.dataSize);
  bool differs = false;
  for (uint32_t i = 0; i < first.codeSize; ++i) {
    if (first.execWritePtr[i] != second.execWritePtr[i]) differs = true;
  }
  EXPECT_TRUE(differs) << "host symbol address shift did not affect relocated code";
  EXPECT_EQ(second.entryAddress - second.execBase, first.entryAddress - first.execBase);
}

}  // namespace
