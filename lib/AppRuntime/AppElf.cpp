#include "AppElf.h"

#include <cstdio>
#include <cstring>
#include <limits>

namespace appruntime {
namespace {

constexpr uint8_t kElfClass32 = 1;
constexpr uint8_t kElfDataLsb = 1;
constexpr uint16_t kEtRel = 1;
constexpr uint16_t kEmXtensa = 94;
constexpr uint32_t kEhdrSize = 52;
constexpr uint32_t kShdrSize = 40;
constexpr uint32_t kSymSize = 16;
constexpr uint32_t kRelaSize = 12;

constexpr uint32_t kShtNull = 0;
constexpr uint32_t kShtProgbits = 1;
constexpr uint32_t kShtSymtab = 2;
constexpr uint32_t kShtStrtab = 3;
constexpr uint32_t kShtRela = 4;
constexpr uint32_t kShtNobits = 8;
constexpr uint32_t kShtRel = 9;
constexpr uint32_t kShtInitArray = 14;

constexpr uint32_t kShfWrite = 0x1;
constexpr uint32_t kShfAlloc = 0x2;
constexpr uint32_t kShfExecInstr = 0x4;

constexpr uint16_t kShnUndef = 0;
constexpr uint16_t kShnAbs = 0xfff1;
constexpr uint16_t kShnCommon = 0xfff2;

constexpr uint32_t kRxXtensaNone = 0;
constexpr uint32_t kRxXtensa32 = 1;
constexpr uint32_t kRxXtensaAsmExpand = 11;
constexpr uint32_t kRxXtensaSlot0Op = 20;

constexpr uint32_t kMetaMagic = 0x50415043u;  // "CPAP" in little-endian bytes.
constexpr uint32_t kMetaWireSize = 92;

struct ElfHeader {
  uint16_t type;
  uint16_t machine;
  uint32_t shoff;
  uint16_t ehsize;
  uint16_t shentsize;
  uint16_t shnum;
  uint16_t shstrndx;
};

struct SectionHeader {
  uint32_t name;
  uint32_t type;
  uint32_t flags;
  uint32_t addr;
  uint32_t offset;
  uint32_t size;
  uint32_t link;
  uint32_t info;
  uint32_t addralign;
  uint32_t entsize;
};

struct Symbol {
  uint32_t name;
  uint32_t value;
  uint32_t size;
  uint8_t info;
  uint8_t other;
  uint16_t shndx;
};

uint16_t rd16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8)); }

uint32_t rd32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}

void wr24(uint8_t* p, uint32_t value) {
  p[0] = static_cast<uint8_t>(value);
  p[1] = static_cast<uint8_t>(value >> 8);
  p[2] = static_cast<uint8_t>(value >> 16);
}

void wr32(uint8_t* p, uint32_t value) {
  p[0] = static_cast<uint8_t>(value);
  p[1] = static_cast<uint8_t>(value >> 8);
  p[2] = static_cast<uint8_t>(value >> 16);
  p[3] = static_cast<uint8_t>(value >> 24);
}

bool addOverflow(uint32_t a, uint32_t b, uint32_t& out) {
  if (b > std::numeric_limits<uint32_t>::max() - a) return true;
  out = a + b;
  return false;
}

bool inRange(uint32_t offset, uint32_t length, size_t size) {
  const uint64_t end = static_cast<uint64_t>(offset) + length;
  return end <= size;
}

void setError(AppErrorInfo& error, AppError kind, const char* detail = nullptr) {
  error.error = kind;
  error.detail[0] = '\0';
  if (detail != nullptr) {
    std::snprintf(error.detail, sizeof(error.detail), "%s", detail);
  }
}

void setErrorSymbol(AppErrorInfo& error, AppError kind, const char* prefix, const char* symbol) {
  error.error = kind;
  std::snprintf(error.detail, sizeof(error.detail), "%s%s", prefix, symbol != nullptr ? symbol : "?");
}

void setErrorNumber(AppErrorInfo& error, AppError kind, const char* prefix, uint32_t value) {
  error.error = kind;
  std::snprintf(error.detail, sizeof(error.detail), "%s%u", prefix, static_cast<unsigned>(value));
}

bool parseHeaderBytes(const uint8_t* data, const uint64_t size, ElfHeader& out, AppErrorInfo& error) {
  if (size > kMaxAppFileBytes) {
    setError(error, AppError::TooLarge);
    return false;
  }
  if (data == nullptr || size < kEhdrSize) {
    setError(error, AppError::Truncated);
    return false;
  }
  if (data[0] != 0x7f || data[1] != 'E' || data[2] != 'L' || data[3] != 'F') {
    setError(error, AppError::InvalidElf, "bad magic");
    return false;
  }
  if (data[4] != kElfClass32 || data[5] != kElfDataLsb) {
    setError(error, AppError::UnsupportedElf, "not ELF32 little-endian");
    return false;
  }
  out.type = rd16(data + 16);
  out.machine = rd16(data + 18);
  out.shoff = rd32(data + 32);
  out.ehsize = rd16(data + 40);
  out.shentsize = rd16(data + 46);
  out.shnum = rd16(data + 48);
  out.shstrndx = rd16(data + 50);
  if (out.machine != kEmXtensa) {
    setError(error, AppError::UnsupportedElf, "not Xtensa");
    return false;
  }
  if (out.type != kEtRel) {
    setError(error, AppError::UnsupportedElf, "not a relocatable ELF");
    return false;
  }
  if (out.ehsize != kEhdrSize || out.shentsize != kShdrSize || out.shnum == 0 || out.shnum > kMaxElfSections) {
    setError(error, AppError::InvalidSectionTable);
    return false;
  }
  const uint32_t tableSize = static_cast<uint32_t>(out.shnum) * kShdrSize;
  if (out.shoff == 0 || !inRange(out.shoff, tableSize, static_cast<size_t>(size))) {
    setError(error, AppError::InvalidSectionTable);
    return false;
  }
  if (out.shstrndx == 0 || out.shstrndx >= out.shnum) {
    setError(error, AppError::InvalidSectionTable, "bad string table index");
    return false;
  }
  return true;
}

bool readHeader(const uint8_t* data, size_t size, ElfHeader& out, AppErrorInfo& error) {
  return parseHeaderBytes(data, size, out, error);
}

SectionHeader parseSectionBytes(const uint8_t* p) {
  SectionHeader sh{};
  sh.name = rd32(p);
  sh.type = rd32(p + 4);
  sh.flags = rd32(p + 8);
  sh.addr = rd32(p + 12);
  sh.offset = rd32(p + 16);
  sh.size = rd32(p + 20);
  sh.link = rd32(p + 24);
  sh.info = rd32(p + 28);
  sh.addralign = rd32(p + 32);
  sh.entsize = rd32(p + 36);
  return sh;
}

SectionHeader readSection(const uint8_t* data, const ElfHeader& header, uint16_t index) {
  const uint8_t* p = data + header.shoff + static_cast<uint32_t>(index) * kShdrSize;
  return parseSectionBytes(p);
}

bool readerInRange(const AppFileReader& reader, const uint32_t offset, const uint32_t length) {
  return static_cast<uint64_t>(offset) + length <= reader.size;
}

bool readerRead(const AppFileReader& reader, const uint32_t offset, void* dst, const uint32_t length) {
  if (reader.readAt == nullptr || !readerInRange(reader, offset, length)) return false;
  if (length == 0) return true;
  return reader.readAt(reader.ctx, offset, dst, length);
}

bool readSectionReader(const AppFileReader& reader, const ElfHeader& header, const uint16_t index, SectionHeader& out,
                       AppErrorInfo& error) {
  if (index >= header.shnum) {
    setError(error, AppError::InvalidSectionTable, "section index out of range");
    return false;
  }
  uint8_t bytes[kShdrSize];
  const uint32_t offset = header.shoff + static_cast<uint32_t>(index) * kShdrSize;
  if (!readerRead(reader, offset, bytes, sizeof(bytes))) {
    setError(error, AppError::Truncated, "cannot read section header");
    return false;
  }
  out = parseSectionBytes(bytes);
  return true;
}

bool readSectionNameReader(const AppFileReader& reader, const SectionHeader& shstr, const SectionHeader& section,
                           char* out, const size_t outSize, AppErrorInfo& error) {
  if (shstr.type != kShtStrtab || !readerInRange(reader, shstr.offset, shstr.size)) {
    setError(error, AppError::InvalidSectionTable, "bad section name table");
    return false;
  }
  if (section.name >= shstr.size) {
    setError(error, AppError::InvalidSectionTable, "section name out of range");
    return false;
  }
  const uint32_t remaining = shstr.size - section.name;
  const uint32_t toRead = remaining < outSize - 1 ? remaining : static_cast<uint32_t>(outSize - 1);
  if (!readerRead(reader, shstr.offset + section.name, out, toRead)) {
    setError(error, AppError::Truncated, "cannot read section name");
    return false;
  }
  if (std::memchr(out, '\0', toRead) == nullptr) {
    if (remaining > toRead) {
      // Long section names cannot be .crosspoint_app; mark as non-matching.
      out[0] = '\1';
      out[1] = '\0';
      return true;
    }
    setError(error, AppError::InvalidSectionTable, "unterminated section name");
    return false;
  }
  return true;
}

Symbol readSymbol(const uint8_t* p) {
  Symbol sym{};
  sym.name = rd32(p);
  sym.value = rd32(p + 4);
  sym.size = rd32(p + 8);
  sym.info = p[12];
  sym.other = p[13];
  sym.shndx = rd16(p + 14);
  return sym;
}

bool sectionName(const uint8_t* data, size_t size, const SectionHeader& shstr, const SectionHeader& section,
                 const char*& nameOut, AppErrorInfo& error) {
  if (!inRange(shstr.offset, shstr.size, size) || shstr.type != kShtStrtab) {
    setError(error, AppError::InvalidSectionTable, "bad section name table");
    return false;
  }
  if (section.name >= shstr.size) {
    setError(error, AppError::InvalidSectionTable, "section name out of range");
    return false;
  }
  const uint8_t* start = data + shstr.offset + section.name;
  const uint32_t remaining = shstr.size - section.name;
  const void* nul = std::memchr(start, '\0', remaining);
  if (nul == nullptr) {
    setError(error, AppError::InvalidSectionTable, "unterminated section name");
    return false;
  }
  nameOut = reinterpret_cast<const char*>(start);
  return true;
}

bool validateSections(const uint8_t* data, size_t size, const ElfHeader& header, AppErrorInfo& error) {
  const SectionHeader shstr = readSection(data, header, header.shstrndx);
  if (shstr.type != kShtStrtab || !inRange(shstr.offset, shstr.size, size)) {
    setError(error, AppError::InvalidSectionTable, "bad section name table");
    return false;
  }
  for (uint16_t i = 0; i < header.shnum; ++i) {
    const SectionHeader sh = readSection(data, header, i);
    if (sh.type == kShtNull) continue;
    if (sh.type != kShtNobits && !inRange(sh.offset, sh.size, size)) {
      setError(error, AppError::InvalidSectionTable, "section out of file bounds");
      return false;
    }
    if (sh.size > kMaxAppFileBytes) {
      setError(error, AppError::TooLarge);
      return false;
    }
    if ((sh.flags & kShfAlloc) != 0) {
      if (sh.type != kShtProgbits && sh.type != kShtNobits && sh.type != kShtInitArray) {
        setError(error, AppError::UnsupportedElf, "unsupported allocated section type");
        return false;
      }
      if (sh.addralign != 0 && (sh.addralign & (sh.addralign - 1)) != 0) {
        setError(error, AppError::InvalidSectionTable, "non-power-of-two section alignment");
        return false;
      }
      if (sh.addralign > 4096) {
        setError(error, AppError::InvalidSectionTable, "excessive section alignment");
        return false;
      }
    }
  }
  return true;
}

bool parseMetadataBytes(const uint8_t* meta, AppMetadata& out, AppErrorInfo& error) {
  if (meta == nullptr) {
    setError(error, AppError::InvalidMetadata, "missing metadata");
    return false;
  }
  if (rd32(meta) != kMetaMagic) {
    setError(error, AppError::InvalidMetadata, "bad metadata magic");
    return false;
  }
  const uint16_t structSize = rd16(meta + 4);
  if (structSize != kMetaWireSize) {
    setError(error, AppError::InvalidMetadata, "unsupported metadata size");
    return false;
  }
  AppMetadata parsed{};
  parsed.appVersion = rd16(meta + 6);
  parsed.requiredAbi = rd32(meta + 8);
  std::memcpy(parsed.id, meta + 12, sizeof(parsed.id));
  std::memcpy(parsed.name, meta + 44, sizeof(parsed.name));
  if (parsed.id[sizeof(parsed.id) - 1] != '\0' || parsed.name[sizeof(parsed.name) - 1] != '\0') {
    setError(error, AppError::InvalidMetadata, "unterminated metadata string");
    return false;
  }
  if (parsed.id[0] == '\0' || parsed.name[0] == '\0') {
    setError(error, AppError::InvalidMetadata, "empty metadata id or name");
    return false;
  }
  if (std::strcmp(parsed.id, ".") == 0 || std::strcmp(parsed.id, "..") == 0) {
    setError(error, AppError::InvalidMetadata, "invalid app id");
    return false;
  }
  for (const char* p = parsed.id; *p != '\0'; ++p) {
    const char c = *p;
    const bool ok =
        (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
    if (!ok) {
      setError(error, AppError::InvalidMetadata, "invalid app id");
      return false;
    }
  }
  out = parsed;
  return true;
}

bool parseMetadataInternal(const uint8_t* data, size_t size, const ElfHeader& header, AppMetadata& out,
                           AppErrorInfo& error) {
  const SectionHeader shstr = readSection(data, header, header.shstrndx);
  bool found = false;
  SectionHeader metaSection{};
  for (uint16_t i = 0; i < header.shnum; ++i) {
    const SectionHeader sh = readSection(data, header, i);
    if (sh.type == kShtNull) continue;
    const char* name = nullptr;
    if (!sectionName(data, size, shstr, sh, name, error)) return false;
    if (std::strcmp(name, ".crosspoint_app") == 0) {
      metaSection = sh;
      found = true;
      break;
    }
  }
  if (!found) {
    setError(error, AppError::MissingMetadata, "missing .crosspoint_app");
    return false;
  }
  if (metaSection.type != kShtProgbits || (metaSection.flags & kShfAlloc) == 0 || metaSection.size < kMetaWireSize ||
      !inRange(metaSection.offset, metaSection.size, size)) {
    setError(error, AppError::InvalidMetadata, "invalid .crosspoint_app section");
    return false;
  }
  const uint8_t* meta = data + metaSection.offset;
  return parseMetadataBytes(meta, out, error);
}

bool lookupHost(const HostSymbolTable& hosts, const char* name, uint32_t& address, AppErrorInfo& error) {
  if (name == nullptr) {
    setError(error, AppError::InvalidRelocation, "symbol without name");
    return false;
  }
  for (uint32_t i = 0; i < hosts.count; ++i) {
    if (hosts.symbols[i].name != nullptr && std::strcmp(hosts.symbols[i].name, name) == 0) {
      address = hosts.symbols[i].address;
      return true;
    }
  }
  setErrorSymbol(error, AppError::MissingSymbol, "missing symbol: ", name);
  return false;
}

uint32_t alignUp(uint32_t value, uint32_t alignment) {
  if (alignment <= 1) return value;
  const uint32_t mask = alignment - 1;
  return (value + mask) & ~mask;
}

struct Placement {
  bool valid = false;
  bool exec = false;
  uint32_t offset = 0;
  uint32_t address = 0;
  uint8_t* writePtr = nullptr;
  SectionHeader sh{};
};

bool sectionPlacement(const uint8_t* data, const ElfHeader& header, uint16_t targetIndex, const LoadedApp& app,
                      Placement& out, AppErrorInfo& error) {
  uint32_t codeOffset = 0;
  uint32_t dataOffset = 0;
  for (uint16_t i = 0; i < header.shnum; ++i) {
    const SectionHeader sh = readSection(data, header, i);
    if ((sh.flags & kShfAlloc) == 0 || sh.type == kShtNull) continue;
    const bool exec = (sh.flags & kShfExecInstr) != 0;
    uint32_t& offset = exec ? codeOffset : dataOffset;
    const uint32_t alignment = sh.addralign == 0 ? 1 : sh.addralign;
    offset = alignUp(offset, alignment);
    if (addOverflow(offset, sh.size, offset)) {
      setError(error, AppError::InvalidSectionTable, "section size overflow");
      return false;
    }
    if (i == targetIndex) {
      out.valid = true;
      out.exec = exec;
      out.sh = sh;
      // Recover this section's start from the cursor before its size was added.
      const uint32_t start = offset - sh.size;
      out.offset = start;
      out.address = (exec ? app.execBase : app.dataBase) + start;
      out.writePtr = (exec ? app.execWritePtr : app.dataPtr) + start;
      return true;
    }
  }
  setError(error, AppError::InvalidRelocation, "relocation target section not allocated");
  return false;
}

bool resolveSymbolAddress(const uint8_t* data, const ElfHeader& header, const Symbol& sym, const HostSymbolTable& hosts,
                          const LoadedApp& app, uint32_t& address, AppErrorInfo& error) {
  if (sym.shndx == kShnUndef) {
    const SectionHeader* symtab = nullptr;
    // The caller only resolves undefined symbols through a symtab-backed relocation path,
    // which passes the symbol name separately; this fallback is not used.
    (void)symtab;
    setError(error, AppError::MissingSymbol, "undefined symbol");
    return false;
  }
  if (sym.shndx == kShnAbs) {
    address = sym.value;
    return true;
  }
  if (sym.shndx == kShnCommon) {
    setError(error, AppError::InvalidRelocation, "unsupported COMMON symbol");
    return false;
  }
  if (sym.shndx >= header.shnum) {
    setError(error, AppError::InvalidRelocation, "symbol section out of range");
    return false;
  }
  Placement placement{};
  if (!sectionPlacement(data, header, sym.shndx, app, placement, error)) {
    setError(error, AppError::InvalidRelocation, "symbol references non-allocated section");
    return false;
  }
  if (sym.value > placement.sh.size) {
    setError(error, AppError::InvalidRelocation, "symbol value out of section");
    return false;
  }
  address = placement.address + sym.value;
  (void)hosts;
  return true;
}

bool patchWord32(uint8_t* p, uint32_t target, AppErrorInfo& error) {
  (void)error;
  wr32(p, target);
  return true;
}

bool patchSlot0(uint8_t* instruction, uint32_t pcAddress, uint32_t target, bool sameSection, AppErrorInfo& error) {
  // Relocations against symbols in the same section are already encoded by the
  // assembler relative to section offsets. The loader preserves section layout,
  // so recomputing them is unnecessary (and branch/LOOP encodings vary widely).
  if (sameSection) return true;
  const uint32_t word = static_cast<uint32_t>(instruction[0]) | (static_cast<uint32_t>(instruction[1]) << 8) |
                        (static_cast<uint32_t>(instruction[2]) << 16);
  const uint32_t lowNibble = word & 0xF;
  if (lowNibble == 0x1) {
    // L32R: target = ((PC + 3) & ~3) + sign_extend(imm16 << 2)
    const int64_t base = static_cast<int64_t>((pcAddress + 3u) & ~3u);
    const int64_t delta = static_cast<int64_t>(target) - base;
    if ((delta & 3) != 0) {
      setError(error, AppError::InvalidRelocation, "unaligned l32r target");
      return false;
    }
    const int64_t scaled = delta >> 2;
    if (scaled < -32768 || scaled > 32767) {
      setError(error, AppError::InvalidRelocation, "l32r target out of range");
      return false;
    }
    const uint32_t updated = (word & 0x0000FFu) | ((static_cast<uint32_t>(scaled) & 0xFFFFu) << 8);
    wr24(instruction, updated);
    return true;
  }
  if (lowNibble == 0x5) {
    // CALL0/4/8/12: target = ((PC & ~3) + 4) + sign_extend(imm18 << 2)
    const int64_t base = static_cast<int64_t>((pcAddress & ~3u) + 4u);
    const int64_t delta = static_cast<int64_t>(target) - base;
    if ((delta & 3) != 0) {
      setError(error, AppError::InvalidRelocation, "unaligned call target");
      return false;
    }
    const int64_t scaled = delta >> 2;
    if (scaled < -131072 || scaled > 131071) {
      setError(error, AppError::InvalidRelocation, "call target out of range");
      return false;
    }
    const uint32_t updated = (word & 0x3Fu) | ((static_cast<uint32_t>(scaled) & 0x3FFFFu) << 6);
    wr24(instruction, updated);
    return true;
  }
  if (lowNibble == 0x6 && (word & 0x30u) == 0) {
    // J: target = PC + 4 + sign_extend(imm18) (byte offset in bits 6..23).
    const int64_t delta = static_cast<int64_t>(target) - (static_cast<int64_t>(pcAddress) + 4);
    if (delta < -131072 || delta > 131071) {
      setError(error, AppError::InvalidRelocation, "jump target out of range");
      return false;
    }
    const uint32_t updated = (word & 0x3Fu) | ((static_cast<uint32_t>(delta) & 0x3FFFFu) << 6);
    wr24(instruction, updated);
    return true;
  }
  if (lowNibble == 0x6) {
    // Compare-branch format: condition in bits 4..7. Only the compare forms
    // verified against the pinned toolchain are patched for cross-section
    // targets; LOOP and other op0=6 forms must stay same-section.
    const uint32_t condition = (word >> 4) & 0xFu;
    const int64_t delta = static_cast<int64_t>(target) - (static_cast<int64_t>(pcAddress) + 4);
    if (condition == 0x1 || condition == 0x5 || condition == 0x9 || condition == 0xD) {
      if (delta < -2048 || delta > 2047) {
        setError(error, AppError::InvalidRelocation, "branch target out of range");
        return false;
      }
      const uint32_t updated = (word & 0x00000FFFu) | ((static_cast<uint32_t>(delta) & 0xFFFu) << 12);
      wr24(instruction, updated);
      return true;
    }
    if (condition == 0x2 || condition == 0x6 || condition == 0xA || condition == 0xE) {
      if (delta < -128 || delta > 127) {
        setError(error, AppError::InvalidRelocation, "branch target out of range");
        return false;
      }
      const uint32_t updated = (word & 0x0000FFFFu) | ((static_cast<uint32_t>(delta) & 0xFFu) << 16);
      wr24(instruction, updated);
      return true;
    }
    setErrorNumber(error, AppError::UnsupportedRelocation, "unsupported branch condition: ", condition);
    return false;
  }
  if (lowNibble == 0x7) {
    // Register/bit branch: signed 8-bit byte offset in bits 16..23 from PC + 4.
    const int64_t delta = static_cast<int64_t>(target) - (static_cast<int64_t>(pcAddress) + 4);
    if (delta < -128 || delta > 127) {
      setError(error, AppError::InvalidRelocation, "branch target out of range");
      return false;
    }
    const uint32_t updated = (word & 0x0000FFFFu) | ((static_cast<uint32_t>(delta) & 0xFFu) << 16);
    wr24(instruction, updated);
    return true;
  }
  setErrorNumber(error, AppError::UnsupportedRelocation, "unsupported slot0 opcode: ", lowNibble);
  return false;
}

bool applyRelocations(const uint8_t* data, size_t size, const ElfHeader& header, const HostSymbolTable& hosts,
                      const LoadedApp& app, AppErrorInfo& error) {
  for (uint16_t sectionIndex = 0; sectionIndex < header.shnum; ++sectionIndex) {
    const SectionHeader rela = readSection(data, header, sectionIndex);
    if (rela.type == kShtRel) {
      const SectionHeader target = readSection(data, header, static_cast<uint16_t>(rela.info));
      if (rela.info < header.shnum && (target.flags & kShfAlloc) != 0) {
        setError(error, AppError::UnsupportedRelocation, "SHT_REL relocations are not supported");
        return false;
      }
      continue;
    }
    if (rela.type != kShtRela) continue;
    if (rela.info == 0 || rela.info >= header.shnum) {
      setError(error, AppError::InvalidRelocation, "relocation section target out of range");
      return false;
    }
    const SectionHeader targetSection = readSection(data, header, static_cast<uint16_t>(rela.info));
    if ((targetSection.flags & kShfAlloc) == 0) continue;
    if (rela.entsize != kRelaSize || (rela.size % kRelaSize) != 0 || !inRange(rela.offset, rela.size, size)) {
      setError(error, AppError::InvalidRelocation, "invalid relocation table");
      return false;
    }
    if (rela.link == 0 || rela.link >= header.shnum) {
      setError(error, AppError::InvalidRelocation, "invalid symbol table link");
      return false;
    }
    const SectionHeader symtab = readSection(data, header, static_cast<uint16_t>(rela.link));
    if (symtab.type != kShtSymtab || symtab.entsize != kSymSize || (symtab.size % kSymSize) != 0 ||
        !inRange(symtab.offset, symtab.size, size)) {
      setError(error, AppError::InvalidRelocation, "invalid symbol table");
      return false;
    }
    if (symtab.link == 0 || symtab.link >= header.shnum) {
      setError(error, AppError::InvalidRelocation, "invalid string table link");
      return false;
    }
    const SectionHeader strtab = readSection(data, header, static_cast<uint16_t>(symtab.link));
    if (strtab.type != kShtStrtab || !inRange(strtab.offset, strtab.size, size)) {
      setError(error, AppError::InvalidRelocation, "invalid string table");
      return false;
    }

    Placement targetPlacement{};
    if (!sectionPlacement(data, header, static_cast<uint16_t>(rela.info), app, targetPlacement, error)) {
      return false;
    }

    const uint32_t count = rela.size / kRelaSize;
    for (uint32_t i = 0; i < count; ++i) {
      const uint8_t* entry = data + rela.offset + i * kRelaSize;
      const uint32_t rOffset = rd32(entry);
      const uint32_t rInfo = rd32(entry + 4);
      const int32_t rAddend = static_cast<int32_t>(rd32(entry + 8));
      const uint32_t type = rInfo & 0xFFu;
      const uint32_t symIndex = rInfo >> 8;
      if (symIndex >= symtab.size / kSymSize) {
        setError(error, AppError::InvalidRelocation, "symbol index out of range");
        return false;
      }
      const Symbol sym = readSymbol(data + symtab.offset + symIndex * kSymSize);
      uint32_t symbolAddress = 0;
      if (sym.shndx == kShnUndef) {
        if (sym.name >= strtab.size) {
          setError(error, AppError::InvalidRelocation, "symbol name out of range");
          return false;
        }
        const uint8_t* nameBytes = data + strtab.offset + sym.name;
        const uint32_t remaining = strtab.size - sym.name;
        const void* nul = std::memchr(nameBytes, '\0', remaining);
        if (nul == nullptr) {
          setError(error, AppError::InvalidRelocation, "unterminated symbol name");
          return false;
        }
        const char* name = reinterpret_cast<const char*>(nameBytes);
        if (!lookupHost(hosts, name, symbolAddress, error)) return false;
      } else {
        if (!resolveSymbolAddress(data, header, sym, hosts, app, symbolAddress, error)) return false;
      }

      if (type == kRxXtensaNone || type == kRxXtensaAsmExpand) continue;
      if (type == kRxXtensa32) {
        if (rOffset > targetPlacement.sh.size || targetPlacement.sh.size - rOffset < 4) {
          setError(error, AppError::InvalidRelocation, "R_XTENSA_32 out of section bounds");
          return false;
        }
        // Xtensa's ld -r keeps the addend for R_XTENSA_32 in the relocated
        // word itself (r_addend stays zero), including section-relative string
        // pool entries. Add the existing word so those offsets survive.
        const uint32_t inPlaceAddend = rd32(targetPlacement.writePtr + rOffset);
        const uint32_t value = symbolAddress + static_cast<uint32_t>(rAddend) + inPlaceAddend;
        patchWord32(targetPlacement.writePtr + rOffset, value, error);
        continue;
      }
      const uint32_t value = symbolAddress + static_cast<uint32_t>(rAddend);
      if (type == kRxXtensaSlot0Op) {
        if (rOffset > targetPlacement.sh.size || targetPlacement.sh.size - rOffset < 3) {
          setError(error, AppError::InvalidRelocation, "slot0 relocation out of section bounds");
          return false;
        }
        const uint32_t pcAddress = targetPlacement.address + rOffset;
        const bool sameSection = sym.shndx == rela.info;
        if (!patchSlot0(targetPlacement.writePtr + rOffset, pcAddress, value, sameSection, error)) return false;
        continue;
      }
      setErrorNumber(error, AppError::UnsupportedRelocation, "unsupported relocation type: ", type);
      return false;
    }
  }
  return true;
}

bool findInitArrays(const uint8_t* data, size_t size, const ElfHeader& header, LoadedApp& app, AppErrorInfo& error) {
  const SectionHeader shstr = readSection(data, header, header.shstrndx);
  for (uint16_t i = 0; i < header.shnum; ++i) {
    const SectionHeader sh = readSection(data, header, i);
    if (sh.type == kShtNull || (sh.flags & kShfAlloc) == 0) continue;
    const char* name = nullptr;
    if (!sectionName(data, size, shstr, sh, name, error)) return false;
    const bool isInitArray = std::strcmp(name, ".init_array") == 0 || std::strncmp(name, ".init_array.", 12) == 0;
    if (!isInitArray) continue;
    if (sh.type != kShtProgbits && sh.type != kShtInitArray) {
      setError(error, AppError::InvalidSectionTable, "invalid .init_array section type");
      return false;
    }
    if ((sh.size % 4) != 0 || (sh.entsize != 0 && sh.entsize != 4)) {
      setError(error, AppError::InvalidSectionTable, "invalid .init_array section size");
      return false;
    }
    if (sh.size == 0) continue;
    if (app.initArrayRangeCount >= kMaxInitArrayRanges) {
      setError(error, AppError::InvalidSectionTable, "too many .init_array sections");
      return false;
    }
    Placement placement{};
    if (!sectionPlacement(data, header, i, app, placement, error)) return false;
    InitArrayRange& range = app.initArrays[app.initArrayRangeCount++];
    range.entries = placement.writePtr;
    range.count = sh.size / 4;
  }
  return true;
}

bool findEntry(const uint8_t* data, size_t size, const ElfHeader& header, const LoadedApp& app, uint32_t& entry,
               AppErrorInfo& error) {
  for (uint16_t sectionIndex = 0; sectionIndex < header.shnum; ++sectionIndex) {
    const SectionHeader symtab = readSection(data, header, sectionIndex);
    if (symtab.type != kShtSymtab || symtab.entsize != kSymSize || (symtab.size % kSymSize) != 0 ||
        !inRange(symtab.offset, symtab.size, size)) {
      continue;
    }
    if (symtab.link == 0 || symtab.link >= header.shnum) continue;
    const SectionHeader strtab = readSection(data, header, static_cast<uint16_t>(symtab.link));
    if (strtab.type != kShtStrtab || !inRange(strtab.offset, strtab.size, size)) continue;
    const uint32_t count = symtab.size / kSymSize;
    for (uint32_t i = 0; i < count; ++i) {
      const Symbol sym = readSymbol(data + symtab.offset + i * kSymSize);
      if (sym.name >= strtab.size) continue;
      const uint8_t* nameBytes = data + strtab.offset + sym.name;
      const uint32_t remaining = strtab.size - sym.name;
      if (std::memchr(nameBytes, '\0', remaining) == nullptr) continue;
      if (std::strcmp(reinterpret_cast<const char*>(nameBytes), "cp_app_entry") != 0) continue;
      if (sym.shndx == kShnUndef) continue;
      if (sym.shndx == kShnAbs) {
        entry = sym.value;
        return true;
      }
      if (sym.shndx >= header.shnum) continue;
      const SectionHeader target = readSection(data, header, sym.shndx);
      if ((target.flags & kShfExecInstr) == 0 || sym.value > target.size) {
        setError(error, AppError::MissingEntry, "entry is not executable");
        return false;
      }
      Placement placement{};
      if (!sectionPlacement(data, header, sym.shndx, app, placement, error)) return false;
      entry = placement.address + sym.value;
      return true;
    }
  }
  setError(error, AppError::MissingEntry, "missing cp_app_entry");
  return false;
}

bool computeSizes(const uint8_t* data, const ElfHeader& header, uint32_t& codeSize, uint32_t& dataSize,
                  uint32_t& maxCodeAlign, uint32_t& maxDataAlign, AppErrorInfo& error) {
  codeSize = 0;
  dataSize = 0;
  maxCodeAlign = 1;
  maxDataAlign = 1;
  for (uint16_t i = 0; i < header.shnum; ++i) {
    const SectionHeader sh = readSection(data, header, i);
    if ((sh.flags & kShfAlloc) == 0 || sh.type == kShtNull) continue;
    const bool exec = (sh.flags & kShfExecInstr) != 0;
    const uint32_t alignment = sh.addralign == 0 ? 1 : sh.addralign;
    uint32_t& size = exec ? codeSize : dataSize;
    if (exec && alignment > maxCodeAlign) maxCodeAlign = alignment;
    if (!exec && alignment > maxDataAlign) maxDataAlign = alignment;
    size = alignUp(size, alignment);
    if (addOverflow(size, sh.size, size)) {
      setError(error, AppError::InvalidSectionTable, "section size overflow");
      return false;
    }
  }
  return true;
}

}  // namespace

const char* errorName(const AppError error) {
  switch (error) {
    case AppError::Ok:
      return "ok";
    case AppError::InvalidElf:
      return "invalid ELF";
    case AppError::Truncated:
      return "truncated file";
    case AppError::TooLarge:
      return "file too large";
    case AppError::UnsupportedElf:
      return "unsupported ELF";
    case AppError::InvalidSectionTable:
      return "invalid section table";
    case AppError::MissingMetadata:
      return "missing app metadata";
    case AppError::InvalidMetadata:
      return "invalid app metadata";
    case AppError::UnsupportedAbi:
      return "unsupported host ABI";
    case AppError::MissingEntry:
      return "missing entry point";
    case AppError::MissingSymbol:
      return "missing host symbol";
    case AppError::UnsupportedRelocation:
      return "unsupported relocation";
    case AppError::InvalidRelocation:
      return "invalid relocation";
    case AppError::AllocationFailed:
      return "out of memory";
    case AppError::UnsupportedPlatform:
      return "unsupported platform";
  }
  return "unknown error";
}

bool parseMetadata(const uint8_t* data, size_t size, AppMetadata& out, AppErrorInfo& error) {
  error = {};
  ElfHeader header{};
  if (!readHeader(data, size, header, error)) return false;
  if (!validateSections(data, size, header, error)) return false;
  return parseMetadataInternal(data, size, header, out, error);
}

bool validateSectionsFromReader(const AppFileReader& reader, const ElfHeader& header, AppErrorInfo& error) {
  SectionHeader shstr{};
  if (!readSectionReader(reader, header, header.shstrndx, shstr, error)) return false;
  if (shstr.type != kShtStrtab || !readerInRange(reader, shstr.offset, shstr.size)) {
    setError(error, AppError::InvalidSectionTable, "bad section name table");
    return false;
  }
  for (uint16_t i = 0; i < header.shnum; ++i) {
    SectionHeader sh{};
    if (!readSectionReader(reader, header, i, sh, error)) return false;
    if (sh.type == kShtNull) continue;
    if (sh.type != kShtNobits && !readerInRange(reader, sh.offset, sh.size)) {
      setError(error, AppError::InvalidSectionTable, "section out of file bounds");
      return false;
    }
    if (sh.size > kMaxAppFileBytes) {
      setError(error, AppError::TooLarge);
      return false;
    }
    if ((sh.flags & kShfAlloc) != 0) {
      if (sh.type != kShtProgbits && sh.type != kShtNobits && sh.type != kShtInitArray) {
        setError(error, AppError::UnsupportedElf, "unsupported allocated section type");
        return false;
      }
      if (sh.addralign != 0 && (sh.addralign & (sh.addralign - 1)) != 0) {
        setError(error, AppError::InvalidSectionTable, "non-power-of-two section alignment");
        return false;
      }
      if (sh.addralign > 4096) {
        setError(error, AppError::InvalidSectionTable, "excessive section alignment");
        return false;
      }
    }
  }
  return true;
}

bool parseMetadataFromReaderInternal(const AppFileReader& reader, const ElfHeader& header, AppMetadata& out,
                                     AppErrorInfo& error) {
  SectionHeader shstr{};
  if (!readSectionReader(reader, header, header.shstrndx, shstr, error)) return false;
  bool found = false;
  SectionHeader metaSection{};
  for (uint16_t i = 0; i < header.shnum; ++i) {
    SectionHeader sh{};
    if (!readSectionReader(reader, header, i, sh, error)) return false;
    if (sh.type == kShtNull) continue;
    char name[64];
    if (!readSectionNameReader(reader, shstr, sh, name, sizeof(name), error)) return false;
    if (std::strcmp(name, ".crosspoint_app") == 0) {
      metaSection = sh;
      found = true;
      break;
    }
  }
  if (!found) {
    setError(error, AppError::MissingMetadata, "missing .crosspoint_app");
    return false;
  }
  if (metaSection.type != kShtProgbits || (metaSection.flags & kShfAlloc) == 0 || metaSection.size < kMetaWireSize ||
      !readerInRange(reader, metaSection.offset, metaSection.size)) {
    setError(error, AppError::InvalidMetadata, "invalid .crosspoint_app section");
    return false;
  }
  uint8_t metaBytes[kMetaWireSize];
  if (!readerRead(reader, metaSection.offset, metaBytes, sizeof(metaBytes))) {
    setError(error, AppError::Truncated, "cannot read .crosspoint_app section");
    return false;
  }
  return parseMetadataBytes(metaBytes, out, error);
}

bool parseMetadataFromReader(const AppFileReader& reader, AppMetadata& out, AppErrorInfo& error) {
  error = {};
  if (reader.readAt == nullptr) {
    setError(error, AppError::InvalidElf, "missing file reader");
    return false;
  }
  if (reader.size > kMaxAppFileBytes) {
    setError(error, AppError::TooLarge);
    return false;
  }
  if (reader.size < kEhdrSize) {
    setError(error, AppError::Truncated);
    return false;
  }
  uint8_t headerBytes[kEhdrSize];
  if (!readerRead(reader, 0, headerBytes, sizeof(headerBytes))) {
    setError(error, AppError::Truncated, "cannot read ELF header");
    return false;
  }
  ElfHeader header{};
  if (!parseHeaderBytes(headerBytes, reader.size, header, error)) return false;
  if (!validateSectionsFromReader(reader, header, error)) return false;
  return parseMetadataFromReaderInternal(reader, header, out, error);
}

bool loadApp(const uint8_t* data, size_t size, const HostSymbolTable& hosts, const AppMemory& memory, LoadedApp& out,
             AppErrorInfo& error) {
  error = {};
  out = {};
  ElfHeader header{};
  if (!readHeader(data, size, header, error)) return false;
  if (!validateSections(data, size, header, error)) return false;
  AppMetadata metadata{};
  if (!parseMetadataInternal(data, size, header, metadata, error)) return false;
  if (metadata.requiredAbi == 0 || hosts.abiVersion == 0 || metadata.requiredAbi > hosts.abiVersion) {
    setErrorNumber(error, AppError::UnsupportedAbi, "requires host ABI ", metadata.requiredAbi);
    return false;
  }
  if (memory.allocExec == nullptr || memory.allocData == nullptr || memory.freeExec == nullptr ||
      memory.freeData == nullptr) {
    setError(error, AppError::AllocationFailed, "missing allocator callbacks");
    return false;
  }

  uint32_t codeSize = 0;
  uint32_t dataSize = 0;
  uint32_t codeAlign = 1;
  uint32_t dataAlign = 1;
  if (!computeSizes(data, header, codeSize, dataSize, codeAlign, dataAlign, error)) return false;

  if (codeSize == 0) {
    setError(error, AppError::MissingEntry, "no executable sections");
    return false;
  }
  if (memory.allocExec(memory.ctx, codeSize, codeAlign, &out.execWritePtr, &out.execBase)) {
    out.codeSize = codeSize;
  } else {
    setError(error, AppError::AllocationFailed, "code allocation failed");
    return false;
  }
  if (dataSize > 0) {
    if (memory.allocData(memory.ctx, dataSize, dataAlign, &out.dataPtr)) {
      out.dataSize = dataSize;
      out.dataBase = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(out.dataPtr));
    } else {
      memory.freeExec(memory.ctx, out.execWritePtr);
      out.execWritePtr = nullptr;
      out.execBase = 0;
      out.codeSize = 0;
      setError(error, AppError::AllocationFailed, "data allocation failed");
      return false;
    }
  }

  // Copy/zero sections.
  for (uint16_t i = 0; i < header.shnum; ++i) {
    const SectionHeader sh = readSection(data, header, i);
    if ((sh.flags & kShfAlloc) == 0 || sh.type == kShtNull) continue;
    Placement placement{};
    if (!sectionPlacement(data, header, i, out, placement, error)) {
      unloadApp(out, memory);
      return false;
    }
    if (placement.sh.size == 0) continue;
    if (placement.sh.type == kShtNobits) {
      std::memset(placement.writePtr, 0, placement.sh.size);
    } else if (placement.sh.type == kShtProgbits || placement.sh.type == kShtInitArray) {
      std::memcpy(placement.writePtr, data + placement.sh.offset, placement.sh.size);
    } else {
      setError(error, AppError::UnsupportedElf, "unsupported allocated section type");
      unloadApp(out, memory);
      return false;
    }
  }

  if (!applyRelocations(data, size, header, hosts, out, error)) {
    unloadApp(out, memory);
    return false;
  }
  if (!findInitArrays(data, size, header, out, error)) {
    unloadApp(out, memory);
    return false;
  }
  if (!findEntry(data, size, header, out, out.entryAddress, error)) {
    unloadApp(out, memory);
    return false;
  }
  if (memory.commitExec != nullptr && !memory.commitExec(memory.ctx, out.execWritePtr, out.execBase, out.codeSize)) {
    setError(error, AppError::AllocationFailed, "code commit failed");
    unloadApp(out, memory);
    return false;
  }
  out.metadata = metadata;
  return true;
}

void runInitArray(const LoadedApp& app, InitArrayInvoke invoke, void* ctx) {
  if (invoke == nullptr) return;
  for (uint32_t rangeIndex = 0; rangeIndex < app.initArrayRangeCount; ++rangeIndex) {
    const InitArrayRange& range = app.initArrays[rangeIndex];
    if (range.entries == nullptr) continue;
    for (uint32_t i = 0; i < range.count; ++i) {
      const uint32_t entry = rd32(range.entries + i * 4);
      if (entry != 0) invoke(ctx, entry);
    }
  }
}

void unloadApp(LoadedApp& app, const AppMemory& memory) {
  if (app.dataPtr != nullptr && memory.freeData != nullptr) memory.freeData(memory.ctx, app.dataPtr);
  if (app.execWritePtr != nullptr && memory.freeExec != nullptr) memory.freeExec(memory.ctx, app.execWritePtr);
  app = {};
}

}  // namespace appruntime
