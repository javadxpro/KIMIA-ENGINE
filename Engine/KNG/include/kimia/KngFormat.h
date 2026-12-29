#pragma once

#include <kimia/Types.h>

#include <filesystem>
#include <string>
#include <vector>

namespace kimia::kng {

// KNG — KIMIA Native Game.
//
// A KNG package is one file that carries a *compiled, target-specific native
// executable* plus every asset and shader that game opens at runtime, so the
// device needs no compiler, no project and no loose files next to the binary.
//
// KNG is a container and a pipeline contract. It is not a language (that is
// KGL: Documentation/Rendering.md) and it is not the engine core (Engine/
// stays the only place game logic lives). Nothing here parses game code: the
// language frontends in KngPipeline.h hand work to real compilers and this
// layer only checks, records and packages what came out.
//
// The rule this file exists to enforce: **a KNG whose payload is not native
// machine code for its declared target is a broken package, not a package**.
// `payloadMatchesTarget` is why a renamed text file cannot become a "build".

enum class Target : u32 {
  Unknown = 0,
  WindowsX64 = 1,
  LinuxX64 = 2,
  LinuxArm64 = 3,
  AndroidArm64 = 4,
  MacOSArm64 = 5,
};

enum class FileKind : u32 {
  Payload = 0,  // the native executable
  Asset = 1,    // textures, meshes, audio, worlds
  Shader = 2,   // GLSL/HLSL sources, kept as files (compiling them is the backend's job)
  Program = 3,  // a KGL program, interpreted by the runtime — NOT native code
  Debug = 4,    // symbols, IR, build reports
};

struct TargetInfo {
  Target target = Target::Unknown;
  const char* name = "";      // what the user types: "windows-x64"
  const char* triple = "";    // what the compiler is asked for
  const char* container = ""; // what the payload's bytes must be: "pe", "elf", "macho"
  u32 elfMachine = 0;         // 0 when the container is not ELF
  u16 peMachine = 0;          // 0 when the container is not PE
  bool crossViaZig = false;   // reachable from a linux box with `zig` alone
};

// The whole table, one entry per row. Kept as data so the tests can walk it
// and a new target cannot be added without a magic check.
const std::vector<TargetInfo>& targetTable();

const char* targetName(Target target);
const TargetInfo* targetInfo(Target target);
bool targetFromName(const std::string& text, Target& out);

// What this machine is, in the same names the user types. Used by
// `--target auto`, and the only target a build can *run* on afterwards.
Target hostTarget();

const char* fileKindName(FileKind kind);
bool fileKindFromName(const std::string& text, FileKind& out);

struct PackageEntry {
  std::string path;    // package-relative, '/' separated, never absolute
  FileKind kind = FileKind::Asset;
  u64 size = 0U;
  u64 sum = 0U;        // checksum() of the bytes at that offset
  u64 offset = 0U;     // into the blob region
};

struct Package {
  u32 formatVersion = 0U;
  Target target = Target::Unknown;
  std::string gameId;
  std::string title;
  std::string toolchain;
  std::vector<PackageEntry> entries;
  std::vector<std::pair<std::string, std::string>> notes;  // build record, verbatim
};

// FNV-1a 64-bit. An integrity check for a package you built and shipped
// yourself — it detects truncation, a stale copy and a swapped payload. It is
// not a security hash: anyone who can write the file can recompute it. The
// threat that matters here (a build that silently carries the wrong binary)
// does not need a cryptographic digest, and pretending otherwise would make
// `verify` depend on a system crypto library on all five targets.
u64 checksum(const void* data, usize size);

// The anti-rename rule. `bytes` is the payload as it will be stored: the first
// bytes must actually be a PE image (Windows), an ELF of the right machine
// (Linux, Android) or a 64-bit Mach-O (macOS). `reason` explains a refusal in
// terms a build log can be read with.
bool payloadMatchesTarget(const std::vector<u8>& bytes, Target target, std::string& reason);

// Package-relative path rules, shared by the writer and the reader: no
// absolute path, no drive letter, no `..`, no empty component, no backslash,
// and no control byte — a tab would end the index field it lives in.
bool normalizePackagePath(const std::string& raw, std::string& out, std::string& reason);

// Where the parts of a package sit. Returned by `readHeader` so a caller that
// streams entries one at a time does not have to re-parse the header.
struct Layout {
  u64 indexOffset = 0U;
  u64 indexSize = 0U;
  u64 blobOffset = 0U;   // header + index; entry offsets are relative to this
  u64 blobSize = 0U;
  u64 fileSize = 0U;
};

// Writes header + index + blobs. `uniqueBlobs` is the blob region, in order,
// and `entryBlob[i]` is which blob entry `i` points at — so two paths with the
// same bytes are stored once and listed twice (asset dedup, which matters for
// a game whose characters share a texture). Sizes, offsets and checksums are
// filled in by this function; the caller only says which bytes go where.
bool packFile(const std::filesystem::path& path, const Package& package,
              const std::vector<std::vector<u8>>& uniqueBlobs, const std::vector<u32>& entryBlob,
              std::string& error);

// Reads only the header and index. Cheap enough to run on every build.
bool readHeader(const std::filesystem::path& path, Package& out, Layout& layout, std::string& error);

// One entry's bytes, seeked and read — extraction and verification stream
// through here, so a 200 MB asset is never held twice.
bool readEntry(const std::filesystem::path& path, const Layout& layout, const PackageEntry& entry,
               std::vector<u8>& out, std::string& error);

// Re-reads and re-checksums every blob, then checks the sizes, the offsets and
// the payload's magic. Entries that share an offset must agree on size and
// checksum — that is what makes deduplication checkable instead of hopeful. This is `kimia_kng verify` and the last step of a build.
bool verifyPackage(const std::filesystem::path& path, const std::vector<u8>& payloadBytes,
                   std::vector<std::string>& problems);

// The index as text, exactly as it is stored. Exposed for tests and for
// `kimia inspect`, which prints the parsed form next to it.
std::string buildIndexText(const Package& package);
bool parseIndexText(const std::string& text, Package& out, std::string& error);

}  // namespace kimia::kng
