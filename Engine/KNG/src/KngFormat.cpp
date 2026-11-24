#include <kimia/KngFormat.h>

#include <kimia/TextFormat.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>

namespace kimia::kng {
namespace {

// 'K','N','G','1' — written byte by byte, so a package built on a big-endian
// host still starts with the same four bytes.
constexpr char kMagic[4] = {'K', 'N', 'G', '1'};
constexpr u32 kFormatVersion = 1U;
constexpr u32 kHeaderBytes = 4U + 4U + 8U * 5U + 4U;  // magic, version, 5 sizes, entry count
constexpr u64 kMaxIndexBytes = 1024ULL * 1024ULL;
constexpr usize kMaxLineBytes = 4096U;
// A game asset is not a hard drive. 512 MiB per file is a loud refusal rather
// than a silent 4 GiB truncation of a u32 field somewhere else.
constexpr u64 kMaxEntryBytes = 512ULL * 1024ULL * 1024ULL;
constexpr char kSep = '\t';

void putU32(std::string& out, u32 value) {
  for (int shift = 0; shift < 4; ++shift) {
    out.push_back(static_cast<char>((value >> (8 * shift)) & 0xFFU));
  }
}

void putU64(std::string& out, u64 value) {
  for (int shift = 0; shift < 8; ++shift) {
    out.push_back(static_cast<char>((value >> (8 * shift)) & 0xFFULL));
  }
}

bool getU32(const std::string& data, usize& cursor, u32& out) {
  if (cursor + 4U > data.size()) return false;
  u32 value = 0U;
  for (int shift = 0; shift < 4; ++shift) {
    value |= static_cast<u32>(static_cast<u8>(data[cursor + static_cast<usize>(shift)])) << (8 * shift);
  }
  cursor += 4U;
  out = value;
  return true;
}

bool getU64(const std::string& data, usize& cursor, u64& out) {
  if (cursor + 8U > data.size()) return false;
  u64 value = 0U;
  for (int shift = 0; shift < 8; ++shift) {
    value |= static_cast<u64>(static_cast<u8>(data[cursor + static_cast<usize>(shift)])) << (8 * shift);
  }
  cursor += 8U;
  out = value;
  return true;
}

std::string toHex(u64 value) {
  char buffer[32];
  std::snprintf(buffer, sizeof(buffer), "0x%016llx", static_cast<unsigned long long>(value));
  return buffer;
}

bool fromHex(const std::string& text, u64& out) {
  if (text.size() < 3U || text[0] != '0' || (text[1] != 'x' && text[1] != 'X')) return false;
  u64 value = 0U;
  for (usize i = 2U; i < text.size(); ++i) {
    const char c = text[i];
    u32 digit = 0U;
    if (c >= '0' && c <= '9') {
      digit = static_cast<u32>(c - '0');
    } else if (c >= 'a' && c <= 'f') {
      digit = static_cast<u32>(static_cast<unsigned>(c) - static_cast<unsigned>('a') + 10U);
    } else if (c >= 'A' && c <= 'F') {
      digit = static_cast<u32>(static_cast<unsigned>(c) - static_cast<unsigned>('A') + 10U);
    } else {
      return false;
    }
    value = (value << 4U) | digit;
  }
  out = value;
  return true;
}

std::vector<std::string> splitTabs(const std::string& line) {
  std::vector<std::string> fields;
  usize start = 0U;
  while (true) {
    const usize at = line.find(kSep, start);
    if (at == std::string::npos) {
      fields.push_back(line.substr(start));
      break;
    }
    fields.push_back(line.substr(start, at - start));
    start = at + 1U;
  }
  return fields;
}


}  // namespace

const std::vector<TargetInfo>& targetTable() {
  // `crossViaZig` is a measured column, not an aspiration: every row marked
  // yes was built from this linux sandbox with `zig` alone (the windows-x64
  // row produced a PE with machine 0x8664, the arm64 rows an ELF with
  // e_machine 183). `android-arm64` says no because zig refuses to invent a
  // bionic: it wants the NDK's sysroot. That row is the reason the pipeline
  // can build *on* the phone instead of for it.
  static const std::vector<TargetInfo> table = {
      {Target::WindowsX64, "windows-x64", "x86_64-windows-gnu", "pe", 0U, 0x8664U, true},
      {Target::LinuxX64, "linux-x64", "x86_64-linux-gnu", "elf", 62U, 0U, true},
      {Target::LinuxArm64, "linux-arm64", "aarch64-linux-musl", "elf", 183U, 0U, true},
      {Target::AndroidArm64, "android-arm64", "aarch64-linux-android", "elf", 183U, 0U, false},
      {Target::MacOSArm64, "macos-arm64", "aarch64-macos", "macho", 0U, 0U, false},
      {Target::Unknown, "", "", "", 0U, 0U, false},
  };
  return table;
}

const char* targetName(Target target) {
  for (const TargetInfo& info : targetTable()) {
    if (info.target == target) return info.name;
  }
  return "";
}

const TargetInfo* targetInfo(Target target) {
  for (const TargetInfo& info : targetTable()) {
    if (info.target == target) return &info;
  }
  return nullptr;
}

bool targetFromName(const std::string& text, Target& out) {
  const std::string lowered = asciiLowered(trimmed(text));
  for (const TargetInfo& info : targetTable()) {
    if (info.target != Target::Unknown && lowered == info.name) {
      out = info.target;
      return true;
    }
  }
  return false;
}

Target hostTarget() {
#if defined(__APPLE__) && defined(__aarch64__)
  return Target::MacOSArm64;
#elif defined(__ANDROID__) && defined(__aarch64__)
  // Termux reports itself as Android; a package built here runs there, and
  // `linux-arm64` (static musl) is the one you can copy onto the same phone
  // from another machine.
  return Target::AndroidArm64;
#elif defined(__aarch64__)
  return Target::LinuxArm64;
#elif defined(_WIN32)
  return Target::WindowsX64;
#elif defined(__linux__)
  return Target::LinuxX64;
#else
  return Target::Unknown;
#endif
}

const char* fileKindName(FileKind kind) {
  switch (kind) {
    case FileKind::Payload: return "payload";
    case FileKind::Asset: return "asset";
    case FileKind::Shader: return "shader";
    case FileKind::Program: return "program";
    case FileKind::Debug: return "debug";
  }
  return "asset";
}

bool fileKindFromName(const std::string& text, FileKind& out) {
  static const std::pair<const char*, FileKind> names[] = {
      {"payload", FileKind::Payload}, {"asset", FileKind::Asset}, {"shader", FileKind::Shader},
      {"program", FileKind::Program}, {"debug", FileKind::Debug},
  };
  for (const auto& entry : names) {
    if (text == entry.first) {
      out = entry.second;
      return true;
    }
  }
  return false;
}

u64 checksum(const void* data, usize size) {
  // FNV-1a, 64-bit: offset basis and prime, no tables, no configuration.
  const u8* bytes = static_cast<const u8*>(data);
  u64 value = 14695981039346656037ULL;
  for (usize i = 0; i < size; ++i) {
    value ^= static_cast<u64>(bytes[i]);
    value *= 1099511628211ULL;
  }
  return value;
}

bool normalizePackagePath(const std::string& raw, std::string& out, std::string& reason) {
  if (raw.empty()) {
    reason = "empty path";
    return false;
  }
  for (const char c : raw) {
    const unsigned char byte = static_cast<unsigned char>(c);
    if (byte < 0x20U || byte == 0x7FU) {
      // A tab or a newline in a stored path would end the index field it
      // lives in, and a control byte has no business in a file name anyway.
      reason = "path contains a control character";
      return false;
    }
    if (c == '\\') {
      reason = "path must use '/' (a backslash is a separator on one platform only)";
      return false;
    }
  }
  if (raw[0] == '/' || raw.find(':') != std::string::npos) {
    reason = "path must be package-relative (no leading '/', no drive letter)";
    return false;
  }
  usize start = 0U;
  std::string cleaned;
  while (true) {
    usize end = raw.find('/', start);
    if (end == std::string::npos) end = raw.size();
    const std::string part = raw.substr(start, end - start);
    if (part.empty() || part == "." || part == "..") {
      reason = "path component '" + part + "' is empty, '.' or '..' — a package may not reach outside itself";
      return false;
    }
    if (!cleaned.empty()) cleaned += '/';
    cleaned += part;
    if (end == raw.size()) break;
    start = end + 1U;
  }
  if (cleaned.size() > 240U) {
    reason = "path longer than 240 characters";
    return false;
  }
  out = cleaned;
  return true;
}

std::string buildIndexText(const Package& package) {
  // Tab-separated `key` + values, one record per line. Tabs are chosen over
  // any quoting scheme because a stored path cannot contain one: paths with a
  // control byte are refused by `normalizePackagePath`, so "split on tab"
  // needs no tokenizer, no escape rules and no second copy of anyone's lexer.
  std::string out;
  out += "kng";
  out += kSep;
  out += std::to_string(package.formatVersion == 0U ? kFormatVersion : package.formatVersion);
  out += '\n';
  const auto field = [&](const char* key, const std::string& value) {
    out += key;
    out += kSep;
    out += escapeLineText(value);
    out += '\n';
  };
  field("target", targetName(package.target));
  field("game", package.gameId);
  field("title", package.title);
  field("toolchain", package.toolchain);
  for (const auto& note : package.notes) {
    field("note", note.first + "=" + note.second);
  }
  for (const PackageEntry& entry : package.entries) {
    out += "file";
    out += kSep;
    out += escapeLineText(entry.path);
    out += kSep;
    out += fileKindName(entry.kind);
    out += kSep;
    out += std::to_string(entry.size);
    out += kSep;
    out += toHex(entry.sum);
    out += kSep;
    out += std::to_string(entry.offset);
    out += '\n';
  }
  return out;
}

bool parseIndexText(const std::string& text, Package& out, std::string& error) {
  out = Package{};
  std::istringstream input{text};
  std::string line;
  usize lineNumber = 0U;
  bool sawHeader = false;
  while (std::getline(input, line)) {
    ++lineNumber;
    if (line.size() > kMaxLineBytes) {
      error = "index line " + std::to_string(lineNumber) + " exceeds the 4096 byte limit";
      return false;
    }
    if (trimmed(line).empty()) continue;
    const std::vector<std::string> fields = splitTabs(line);
    const std::string& key = fields[0];
    if (key == "kng") {
      if (fields.size() != 2U) {
        error = "line " + std::to_string(lineNumber) + ": the version line is 'kng<TAB>1'";
        return false;
      }
      u32 declared = 0U;
      bool numeric = !fields[1].empty();
      for (const char c : fields[1]) {
        if (c < '0' || c > '9') {
          numeric = false;
          break;
        }
        declared = declared * 10U + static_cast<u32>(c - '0');
      }
      if (!numeric) {
        error = "line " + std::to_string(lineNumber) + ": the version has to be a number, not '" + fields[1] + "'";
        return false;
      }
      if (declared != kFormatVersion) {
        // The two directions are different problems: an older package means the
        // format changed under a reader that was told to keep working, and a
        // newer one means someone handed a device a file it was never meant to
        // open. Only the second is a "build your runtime again" answer.
        error = "KNG format version is " + std::to_string(declared) + ", and this build reads only " +
                std::to_string(kFormatVersion) +
                (declared > kFormatVersion ? " — the package was written by a newer KNG than this runtime" : "");
        return false;
      }
      out.formatVersion = kFormatVersion;
      sawHeader = true;
      continue;
    }
    if (!sawHeader) {
      error = "the index must start with a 'kng' version line";
      return false;
    }
    const auto oneValue = [&](std::string& dest) -> bool {
      if (fields.size() != 2U) {
        error = "line " + std::to_string(lineNumber) + ": '" + key + "' takes exactly one value";
        return false;
      }
      dest = unescapeLineText(fields[1]);
      return true;
    };
    if (key == "target") {
      std::string name;
      if (!oneValue(name)) return false;
      if (!targetFromName(name, out.target)) {
        error = "unknown target '" + name + "' in the index";
        return false;
      }
      continue;
    }
    if (key == "game" || key == "title" || key == "toolchain") {
      std::string value;
      if (!oneValue(value)) return false;
      if (key == "game") out.gameId = value;
      if (key == "title") out.title = value;
      if (key == "toolchain") out.toolchain = value;
      continue;
    }
    if (key == "note") {
      std::string value;
      if (!oneValue(value)) return false;
      const usize equals = value.find('=');
      if (equals == std::string::npos) {
        error = "line " + std::to_string(lineNumber) + ": a note is 'key=value'";
        return false;
      }
      out.notes.emplace_back(value.substr(0, equals), value.substr(equals + 1U));
      continue;
    }
    if (key == "file") {
      if (fields.size() != 6U) {
        error = "line " + std::to_string(lineNumber) + ": a file line is path, kind, size, sum, offset";
        return false;
      }
      PackageEntry entry;
      std::string reason;
      if (!normalizePackagePath(unescapeLineText(fields[1]), entry.path, reason)) {
        error = "line " + std::to_string(lineNumber) + ": " + reason;
        return false;
      }
      if (!fileKindFromName(fields[2], entry.kind)) {
        error = "line " + std::to_string(lineNumber) + ": unknown kind '" + fields[2] + "'";
        return false;
      }
      try {
        entry.size = std::stoull(fields[3]);
      } catch (...) {
        error = "line " + std::to_string(lineNumber) + ": size is not a number";
        return false;
      }
      if (!fromHex(fields[4], entry.sum)) {
        error = "line " + std::to_string(lineNumber) + ": sum is not a 0x hex number";
        return false;
      }
      try {
        entry.offset = std::stoull(fields[5]);
      } catch (...) {
        error = "line " + std::to_string(lineNumber) + ": offset is not a number";
        return false;
      }
      const auto duplicate = std::find_if(out.entries.begin(), out.entries.end(),
                                          [&](const PackageEntry& other) { return other.path == entry.path; });
      if (duplicate != out.entries.end()) {
        error = "line " + std::to_string(lineNumber) + ": '" + entry.path + "' is listed twice";
        return false;
      }
      out.entries.push_back(entry);
      continue;
    }
    error = "line " + std::to_string(lineNumber) + ": unknown index field '" + key + "'";
    return false;
  }
  if (!sawHeader) {
    error = "empty index";
    return false;
  }
  return true;
}

namespace {

u32 u8At(const std::vector<u8>& bytes, usize index) {
  return index < bytes.size() ? static_cast<u32>(bytes[index]) : 0U;
}

u32 u16At(const std::vector<u8>& bytes, usize index) {
  if (index + 1U >= bytes.size() + 1U || index + 2U > bytes.size()) return 0U;
  return u8At(bytes, index) | (u8At(bytes, index + 1U) << 8U);
}

u64 u32At(const std::vector<u8>& bytes, usize index) {
  if (index + 4U > bytes.size()) return 0U;
  return static_cast<u64>(u16At(bytes, index)) | (static_cast<u64>(u16At(bytes, index + 2U)) << 16U);
}

std::string hexHead(const std::vector<u8>& bytes, usize count) {
  static const char* digits = "0123456789abcdef";
  std::string out;
  for (usize i = 0U; i < std::min(count, bytes.size()); ++i) {
    if (i != 0U) out += ' ';
    out += digits[(bytes[i] >> 4U) & 0xFU];
    out += digits[bytes[i] & 0xFU];
  }
  return out;
}

// The rule in one line: the bytes must *be* an image for this CPU and this
// container. A text file renamed to .exe, a linux ELF in a windows package and
// a 32-bit binary in a 64-bit package all fail here, with a message that names
// what was found instead.
bool imageForTarget(const std::vector<u8>& bytes, const TargetInfo& info, std::string& reason) {
  if (std::strcmp(info.container, "pe") == 0) {
    if (bytes.size() < 64U || u8At(bytes, 0U) != 'M' || u8At(bytes, 1U) != 'Z') {
      reason = std::string(info.name) + " needs a PE image, and these bytes start with " + hexHead(bytes, 4U) +
               " — a file is not an .exe because it is named like one";
      return false;
    }
    const u64 offset = u32At(bytes, 0x3CU);  // e_lfanew
    if (offset + 6U > bytes.size() || u8At(bytes, static_cast<usize>(offset)) != 'P' ||
        u8At(bytes, static_cast<usize>(offset) + 1U) != 'E') {
      reason = "there is an 'MZ' head but no PE header at e_lfanew — this is a stub or a truncated link";
      return false;
    }
    const u32 machine = u16At(bytes, static_cast<usize>(offset) + 4U);
    if (machine != info.peMachine) {
      char buffer[96];
      std::snprintf(buffer, sizeof(buffer), "PE machine is 0x%04x and %s needs 0x%04x", machine, info.name,
                    info.peMachine);
      reason = buffer;
      return false;
    }
    return true;
  }
  if (std::strcmp(info.container, "elf") == 0) {
    if (bytes.size() < 20U || u8At(bytes, 0U) != 0x7FU || u8At(bytes, 1U) != 'E' || u8At(bytes, 2U) != 'L' ||
        u8At(bytes, 3U) != 'F') {
      reason = std::string(info.name) + " needs an ELF image, and these bytes start with " + hexHead(bytes, 4U);
      return false;
    }
    if (u8At(bytes, 4U) != 2U) {
      reason = "ELF class is 32-bit; a KNG carries 64-bit code";
      return false;
    }
    if (u8At(bytes, 5U) != 1U) {
      reason = "ELF data order is big-endian; every target this repo ships is little-endian";
      return false;
    }
    const u32 machine = u16At(bytes, 18U);
    if (machine != info.elfMachine) {
      char buffer[128];
      std::snprintf(buffer, sizeof(buffer), "ELF e_machine is %u and %s needs %u — the bytes are for another CPU",
                    machine, info.name, info.elfMachine);
      reason = buffer;
      return false;
    }
    return true;
  }
  const u64 word = u32At(bytes, 0U);
  if (word != 0xFEEDFACFULL && word != 0xCAFEBABEULL && word != 0xBEBAFECAULL) {
    reason = std::string(info.name) + " needs a 64-bit Mach-O (0xfeedfacf) or a fat binary (0xcafebabe), and these "
                                       "bytes start with " +
             hexHead(bytes, 4U);
    return false;
  }
  return true;
}

}  // namespace

bool payloadMatchesTarget(const std::vector<u8>& bytes, Target target, std::string& reason) {
  const TargetInfo* info = targetInfo(target);
  if (info == nullptr || info->container[0] == '\0') {
    reason = "unknown target";
    return false;
  }
  return imageForTarget(bytes, *info, reason);
}

bool packFile(const std::filesystem::path& path, const Package& packageIn,
              const std::vector<std::vector<u8>>& uniqueBlobs, const std::vector<u32>& entryBlob,
              std::string& error) {
  if (packageIn.entries.size() != entryBlob.size()) {
    error = "the package lists " + std::to_string(packageIn.entries.size()) + " entries and got " +
            std::to_string(entryBlob.size()) + " blob references";
    return false;
  }
  for (const u32 index : entryBlob) {
    if (static_cast<usize>(index) >= uniqueBlobs.size()) {
      error = "an entry points at blob " + std::to_string(index) + ", and there are only " +
              std::to_string(uniqueBlobs.size());
      return false;
    }
  }
  const TargetInfo* info = targetInfo(packageIn.target);
  if (info == nullptr || info->container[0] == '\0') {
    error = "a package must name a real target, and '" + std::string(targetName(packageIn.target)) + "' is not one";
    return false;
  }

  Package package = packageIn;
  package.formatVersion = kFormatVersion;
  usize payloadCount = 0U;
  std::vector<u64> blobOffset(uniqueBlobs.size(), 0U);
  std::vector<u8> blobRegion;
  for (usize i = 0U; i < uniqueBlobs.size(); ++i) {
    blobOffset[i] = static_cast<u64>(blobRegion.size());
    blobRegion.insert(blobRegion.end(), uniqueBlobs[i].begin(), uniqueBlobs[i].end());
  }
  for (usize i = 0U; i < package.entries.size(); ++i) {
    PackageEntry entry = package.entries[i];
    const std::vector<u8>& bytes = uniqueBlobs[entryBlob[i]];
    if (entry.kind == FileKind::Payload) {
      ++payloadCount;
      std::string reason;
      if (!imageForTarget(bytes, *info, reason)) {
        error = entry.path + ": " + reason;
        return false;
      }
    }
    entry.size = static_cast<u64>(bytes.size());
    entry.sum = checksum(bytes.data(), bytes.size());
    entry.offset = blobOffset[entryBlob[i]];
    package.entries[i] = entry;
  }
  if (payloadCount != 1U) {
    error = "a package needs exactly one payload entry and has " + std::to_string(payloadCount) +
            " — the runtime would not know what to run";
    return false;
  }

  const std::string index = buildIndexText(package);
  if (index.size() > kMaxIndexBytes) {
    error = "the index is " + std::to_string(index.size()) + " bytes; the limit is " + std::to_string(kMaxIndexBytes);
    return false;
  }

  std::string header;
  header.append(kMagic, 4U);
  putU32(header, kFormatVersion);
  putU64(header, kHeaderBytes);
  putU64(header, static_cast<u64>(index.size()));
  putU64(header, static_cast<u64>(kHeaderBytes + index.size()));
  putU64(header, static_cast<u64>(blobRegion.size()));
  putU64(header, checksum(index.data(), index.size()));
  putU32(header, static_cast<u32>(package.entries.size()));
  if (header.size() != kHeaderBytes) {
    error = "internal: the header is not the size the format promises";
    return false;
  }

  std::ofstream output(path, std::ios::binary | std::ios::trunc);
  if (!output) {
    error = "cannot write " + path.string();
    return false;
  }
  output.write(header.data(), static_cast<std::streamsize>(header.size()));
  output.write(index.data(), static_cast<std::streamsize>(index.size()));
  if (!blobRegion.empty()) {
    output.write(reinterpret_cast<const char*>(blobRegion.data()), static_cast<std::streamsize>(blobRegion.size()));
  }
  output.flush();
  if (!output) {
    error = "the disk refused the write to " + path.string();
    return false;
  }
  return true;
}

bool readHeader(const std::filesystem::path& path, Package& out, Layout& layout, std::string& error) {
  layout = Layout{};
  std::ifstream input(path, std::ios::binary | std::ios::ate);
  if (!input || input.tellg() < 0) {
    error = "cannot open or size " + path.string();
    return false;
  }
  layout.fileSize = static_cast<u64>(input.tellg());
  if (layout.fileSize < kHeaderBytes) {
    error = "shorter than a KNG header";
    return false;
  }
  input.seekg(0, std::ios::beg);
  std::string raw(kHeaderBytes, '\0');
  if (!input.read(raw.data(), static_cast<std::streamsize>(raw.size()))) {
    error = "truncated header";
    return false;
  }
  if (std::memcmp(raw.data(), kMagic, 4U) != 0) {
    error = "not a KNG package: the first four bytes are not 'KNG1'";
    return false;
  }
  usize cursor = 4U;
  u32 version = 0U;
  u64 headerBytes = 0U, indexSize = 0U, blobOffset = 0U, blobSize = 0U, indexSum = 0U;
  u32 entryCount = 0U;
  if (!getU32(raw, cursor, version) || !getU64(raw, cursor, headerBytes) || !getU64(raw, cursor, indexSize) ||
      !getU64(raw, cursor, blobOffset) || !getU64(raw, cursor, blobSize) || !getU64(raw, cursor, indexSum) ||
      !getU32(raw, cursor, entryCount)) {
    error = "truncated header";
    return false;
  }
  if (version != kFormatVersion) {
    error = "KNG format version " + std::to_string(version) + " is newer than this build reads (" +
            std::to_string(kFormatVersion) + ")";
    return false;
  }
  if (headerBytes != kHeaderBytes || indexSize == 0U || indexSize > kMaxIndexBytes) {
    error = "the header's own geometry is wrong";
    return false;
  }
  layout.indexOffset = kHeaderBytes;
  layout.indexSize = indexSize;
  layout.blobOffset = blobOffset;
  layout.blobSize = blobSize;
  if (blobOffset != kHeaderBytes + indexSize || blobOffset > layout.fileSize || blobSize > layout.fileSize - blobOffset) {
    error = "the index or the blob region does not fit the file — a package that stopped halfway is not a package";
    return false;
  }
  std::string index(static_cast<usize>(indexSize), '\0');
  if (!input.read(index.data(), static_cast<std::streamsize>(index.size()))) {
    error = "truncated index";
    return false;
  }
  if (checksum(index.data(), index.size()) != indexSum) {
    error = "the index is corrupt: its checksum does not match (a truncated copy, or an edited file)";
    return false;
  }
  if (!parseIndexText(index, out, error)) return false;
  if (out.entries.size() != entryCount) {
    error = "the header counts " + std::to_string(entryCount) + " entries and the index lists " +
            std::to_string(out.entries.size());
    return false;
  }
  // Overlap is only allowed where two names mean the same bytes: that is what
  // a deduplicated asset looks like, and anything else is a corrupt index.
  u64 regionEnd = 0U;
  for (const PackageEntry& entry : out.entries) {
    if (entry.size > kMaxEntryBytes || entry.offset > blobSize || entry.size > blobSize - entry.offset) {
      error = "'" + entry.path + "' runs past the end of the blob region";
      return false;
    }
    regionEnd = std::max(regionEnd, entry.offset + entry.size);
    for (const PackageEntry& other : out.entries) {
      if (&other == &entry) continue;
      const bool sharesStart = other.offset == entry.offset;
      const bool overlaps = other.offset < entry.offset + entry.size && entry.offset < other.offset + other.size;
      if (overlaps && !(sharesStart && other.size == entry.size && other.sum == entry.sum)) {
        error = "'" + entry.path + "' overlaps '" + other.path + "' without being the same bytes";
        return false;
      }
    }
  }
  if (regionEnd != blobSize) {
    error = "the entries end at " + std::to_string(regionEnd) + " bytes and the header says the region is " +
            std::to_string(blobSize) + " — trailing bytes no entry claims";
    return false;
  }
  return true;
}

bool readEntry(const std::filesystem::path& path, const Layout& layout, const PackageEntry& entry,
               std::vector<u8>& out, std::string& error) {
  if (entry.size > kMaxEntryBytes || entry.offset > layout.blobSize ||
      entry.size > layout.blobSize - entry.offset) {
    error = "'" + entry.path + "' points outside the blob region";
    return false;
  }
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    error = "cannot open " + path.string();
    return false;
  }
  input.seekg(static_cast<std::streamoff>(layout.blobOffset + entry.offset), std::ios::beg);
  out.assign(static_cast<usize>(entry.size), 0U);
  if (!out.empty()) {
    input.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
    if (static_cast<u64>(input.gcount()) != entry.size) {
      error = "'" + entry.path + "': the file ends before the entry does";
      return false;
    }
  }
  if (checksum(out.data(), out.size()) != entry.sum) {
    error = "'" + entry.path + "': the bytes do not match the checksum in the index";
    return false;
  }
  return true;
}

bool verifyPackage(const std::filesystem::path& path, const std::vector<u8>& payloadBytes,
                   std::vector<std::string>& problems) {
  problems.clear();
  Package package;
  Layout layout;
  std::string error;
  if (!readHeader(path, package, layout, error)) {
    problems.push_back(error);
    return false;
  }
  const TargetInfo* info = targetInfo(package.target);
  usize payloadCount = 0U;
  std::vector<u8> bytes;
  for (const PackageEntry& entry : package.entries) {
    if (entry.size > kMaxEntryBytes) {
      problems.push_back(entry.path + ": " + std::to_string(entry.size) + " bytes is over the per-file limit of " +
                         std::to_string(kMaxEntryBytes));
      continue;
    }
    if (!readEntry(path, layout, entry, bytes, error)) {
      problems.push_back(error);
      continue;
    }
    if (entry.kind == FileKind::Payload) {
      ++payloadCount;
      std::string reason;
      if (info != nullptr && !imageForTarget(bytes, *info, reason)) {
        problems.push_back(entry.path + ": " + reason);
      }
      if (!payloadBytes.empty() && bytes != payloadBytes) {
        problems.push_back("the payload stored in the package is not the payload that was compiled");
      }
    }
  }
  if (payloadCount != 1U) {
    problems.push_back("the index holds " + std::to_string(payloadCount) + " payloads; a package runs exactly one");
  }
  return problems.empty();
}

}  // namespace kimia::kng
