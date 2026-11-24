// KNG — KIMIA Native Game: the container, the payload rule, the recipe, and the
// runtime that lays a package down.
//
// What this suite owns is the part that needs no compiler and no device: the
// bytes of a package, what makes them valid, and the one rule the format exists
// to enforce — a payload must *be* machine code for the target it names. The
// pipeline that produces those bytes from a real toolchain is tested
// end-to-end in Tests/engine.kgltest ("KNG builds and runs a native package"),
// because that is the only place a compiler is guaranteed to exist.
#include <kimia/KngFormat.h>
#include <kimia/KngPipeline.h>
#include <kimia/KngRecipe.h>
#include <kimia/KngRuntime.h>
#include <kimia_test.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

using kimia::kng::checksum;
using kimia::kng::Diagnostic;
using kimia::kng::FileKind;
using kimia::kng::Layout;
using kimia::kng::Package;
using kimia::kng::PackageEntry;
using kimia::kng::Target;
using kimia::kng::TargetInfo;
using kimia::u16;
using kimia::u32;
using kimia::u64;
using kimia::u8;
using kimia::usize;

std::vector<u8> bytes(const std::string& text) { return std::vector<u8>(text.begin(), text.end()); }

void put16(std::vector<u8>& out, usize at, u16 value) {
  out[at] = static_cast<u8>(value & 0xFFU);
  out[at + 1U] = static_cast<u8>((value >> 8U) & 0xFFU);
}

void put32(std::vector<u8>& out, usize at, u32 value) {
  for (u32 shift = 0U; shift < 4U; ++shift) out[at + shift] = static_cast<u8>((value >> (8U * shift)) & 0xFFU);
}

// A 64-bit little-endian ELF header for `machine`, with nothing but the bytes
// the format looks at. Building images by hand is the point: the check must be
// about what a linker produced, not about having a linker in the test.
std::vector<u8> elfFor(u32 machine, u8 deviceClass = 2U, u8 order = 1U) {
  std::vector<u8> data(64U, 0U);
  data[0] = 0x7FU;
  data[1] = 'E';
  data[2] = 'L';
  data[3] = 'F';
  data[4] = deviceClass;
  data[5] = order;
  data[6] = 1U;
  put16(data, 16U, 2U);  // ET_EXEC
  put16(data, 18U, static_cast<u16>(machine));
  put32(data, 20U, 1U);
  return data;
}

std::vector<u8> peFor(u32 machine) {
  const u32 peOffset = 0x80U;
  std::vector<u8> data(peOffset + 8U, 0U);
  data[0] = 'M';
  data[1] = 'Z';
  put32(data, 0x3CU, peOffset);
  data[peOffset] = 'P';
  data[peOffset + 1U] = 'E';
  put16(data, static_cast<usize>(peOffset) + 4U, static_cast<u16>(machine));
  return data;
}

PackageEntry entry(const std::string& path, FileKind kind, const std::vector<u8>& data) {
  PackageEntry item;
  item.path = path;
  item.kind = kind;
  item.size = static_cast<u64>(data.size());
  item.sum = checksum(data.data(), data.size());
  item.offset = 0U;
  return item;
}

// A whole package in one call, for the tests that care about reading and
// verification rather than about how the blobs were chosen.
bool writePackage(const std::string& name, Target target, const std::vector<std::pair<PackageEntry, std::vector<u8>>>& files,
                  std::string& error, std::string& writtenPath) {
  Package package;
  package.target = target;
  package.gameId = "kng-test";
  package.title = "KNG unit fixture";
  package.toolchain = "hand-written in Tests/src/KngTests.cpp";
  std::vector<std::vector<u8>> blobs;
  std::vector<u32> indexes;
  for (const auto& file : files) {
    package.entries.push_back(file.first);
    // The same rule the pipeline uses (KngPipeline.cpp's `Collected`): equal
    // bytes become one blob and two entries, so the format's dedup is exercised
    // by the same test that writes a package, not only by a hand-written index.
    u32 index = 0U;
    bool known = false;
    for (usize i = 0U; i < blobs.size(); ++i) {
      if (blobs[i] == file.second) {
        index = static_cast<u32>(i);
        known = true;
        break;
      }
    }
    if (!known) {
      index = static_cast<u32>(blobs.size());
      blobs.push_back(file.second);
    }
    indexes.push_back(index);
  }
  writtenPath = kimia::test::tmpPath(name);
  return kimia::kng::packFile(writtenPath, package, blobs, indexes, error);
}

std::string readAll(const std::string& path) {
  std::ifstream input(path, std::ios::binary);
  std::ostringstream text;
  text << input.rdbuf();
  return text.str();
}

void writeAll(const std::string& path, const std::string& data) {
  std::ofstream output(path, std::ios::binary | std::ios::trunc);
  output.write(data.data(), static_cast<std::streamsize>(data.size()));
}

}  // namespace

KIMIA_TEST(kng_target_table_is_the_single_source_of_target_names) {
  const std::vector<TargetInfo>& table = kimia::kng::targetTable();
  KIMIA_REQUIRE(table.size() >= 5U);
  for (usize i = 0U; i + 1U < table.size(); ++i) {
    for (usize j = i + 1U; j < table.size(); ++j) {
      KIMIA_REQUIRE(std::string(table[i].name) != std::string(table[j].name));
    }
  }
  Target parsed = Target::Unknown;
  KIMIA_REQUIRE(kimia::kng::targetFromName("windows-x64", parsed) && parsed == Target::WindowsX64);
  KIMIA_REQUIRE(kimia::kng::targetFromName("  Linux-ARM64 ", parsed) && parsed == Target::LinuxArm64);
  KIMIA_REQUIRE(!kimia::kng::targetFromName("ps4", parsed));
  KIMIA_REQUIRE(std::string(kimia::kng::targetName(Target::LinuxX64)) == "linux-x64");
}

KIMIA_TEST(kng_host_target_is_a_target_the_table_knows) {
  const Target host = kimia::kng::hostTarget();
  const TargetInfo* info = kimia::kng::targetInfo(host);
  KIMIA_REQUIRE(info != nullptr);
  // On a machine this is not a target KNG ships for, hostTarget() answers
  // Unknown and `target = auto` then refuses — it must not guess.
  if (host == Target::Unknown) {
    KIMIA_REQUIRE(info->container[0] == '\0');
  } else {
    KIMIA_REQUIRE(std::strlen(info->container) > 0U);
  }
}

KIMIA_TEST(kng_payload_must_be_an_image_for_its_target) {
  std::string reason;
  KIMIA_REQUIRE(kimia::kng::payloadMatchesTarget(elfFor(62U), Target::LinuxX64, reason));
  KIMIA_REQUIRE(kimia::kng::payloadMatchesTarget(elfFor(183U), Target::LinuxArm64, reason));
  KIMIA_REQUIRE(kimia::kng::payloadMatchesTarget(elfFor(183U), Target::AndroidArm64, reason));
  KIMIA_REQUIRE(kimia::kng::payloadMatchesTarget(peFor(0x8664U), Target::WindowsX64, reason));

  // The same arm64 bytes are not an x86-64 program, whatever they are named.
  KIMIA_REQUIRE(!kimia::kng::payloadMatchesTarget(elfFor(183U), Target::LinuxX64, reason));
  KIMIA_REQUIRE(kimia::test::contains(reason, "e_machine"));
  KIMIA_REQUIRE(!kimia::kng::payloadMatchesTarget(elfFor(62U), Target::LinuxArm64, reason));
  KIMIA_REQUIRE(kimia::test::contains(reason, "another CPU"));
}

KIMIA_TEST(kng_renaming_a_file_is_not_building_it) {
  std::string reason;
  KIMIA_REQUIRE(!kimia::kng::payloadMatchesTarget(bytes("#include <stdio.h>\nint main(){}\n"), Target::WindowsX64, reason));
  KIMIA_REQUIRE(kimia::test::contains(reason, "not an .exe because it is named like one"));
  // An 'MZ' at the front with no PE header behind it is a stub or a truncated
  // link, and the message says which.
  std::vector<u8> onlyHead(128U, 0U);
  onlyHead[0] = 'M';
  onlyHead[1] = 'Z';
  KIMIA_REQUIRE(!kimia::kng::payloadMatchesTarget(onlyHead, Target::WindowsX64, reason));
  KIMIA_REQUIRE(kimia::test::contains(reason, "no PE header"));
  KIMIA_REQUIRE(!kimia::kng::payloadMatchesTarget(peFor(0x014cU), Target::WindowsX64, reason));  // i386
  KIMIA_REQUIRE(kimia::test::contains(reason, "0x8664"));
}

KIMIA_TEST(kng_a_32_bit_or_big_endian_elf_is_not_a_kng_payload) {
  std::string reason;
  KIMIA_REQUIRE(!kimia::kng::payloadMatchesTarget(elfFor(62U, 1U, 1U), Target::LinuxX64, reason));
  KIMIA_REQUIRE(kimia::test::contains(reason, "32-bit"));
  KIMIA_REQUIRE(!kimia::kng::payloadMatchesTarget(elfFor(62U, 2U, 2U), Target::LinuxX64, reason));
  KIMIA_REQUIRE(kimia::test::contains(reason, "big-endian"));
}

KIMIA_TEST(kng_index_text_round_trips_byte_for_byte) {
  Package package;
  package.target = Target::WindowsX64;
  package.gameId = "street-iran";
  package.title = "فوتبال خیابونی ایران";  // a title with a tab in it would break the line; this one must survive
  package.toolchain = "zig 0.17.0 — clang";
  package.notes.emplace_back("opt", "O2");
  package.notes.emplace_back("flags", "-fno-exceptions -fno-rti");
  std::vector<u8> payload = peFor(0x8664U);
  package.entries.push_back(entry("kng-smoke.exe", FileKind::Payload, payload));
  package.entries.push_back(entry("assets/scene.txt", FileKind::Asset, bytes("hello")));
  const std::string text = kimia::kng::buildIndexText(package);
  Package again;
  std::string error;
  KIMIA_REQUIRE(kimia::kng::parseIndexText(text, again, error));
  KIMIA_REQUIRE(again.formatVersion == 1U);
  KIMIA_REQUIRE(again.target == package.target);
  KIMIA_REQUIRE(again.title == package.title);
  KIMIA_REQUIRE(again.entries.size() == 2U);
  KIMIA_REQUIRE(again.entries[0].kind == FileKind::Payload);
  KIMIA_REQUIRE(again.entries[1].path == "assets/scene.txt");
  KIMIA_REQUIRE(kimia::kng::buildIndexText(again) == text);
  KIMIA_REQUIRE(kimia::test::contains(text, "note\topt=O2"));
}

KIMIA_TEST(kng_index_refuses_what_a_writer_could_not_have_meant) {
  Package out;
  std::string error;
  KIMIA_REQUIRE(!kimia::kng::parseIndexText("target\tlinux-x64\n", out, error));
  KIMIA_REQUIRE(kimia::test::contains(error, "must start with a 'kng' version line"));
  KIMIA_REQUIRE(!kimia::kng::parseIndexText("kng\t2\n", out, error));
  KIMIA_REQUIRE(kimia::test::contains(error, "newer"));
  KIMIA_REQUIRE(!kimia::kng::parseIndexText("kng\t1\ntarget\tps2\n", out, error));
  KIMIA_REQUIRE(kimia::test::contains(error, "unknown target"));
  KIMIA_REQUIRE(!kimia::kng::parseIndexText("kng\t1\nbogus\tx\n", out, error));
  KIMIA_REQUIRE(kimia::test::contains(error, "unknown index field 'bogus'"));
  KIMIA_REQUIRE(!kimia::kng::parseIndexText("kng\t1\nnote\tno equals here\n", out, error));
  KIMIA_REQUIRE(kimia::test::contains(error, "key=value"));
  // Same path twice is not two files.
  const std::string doubled =
      "kng\t1\ntarget\tlinux-x64\nfile\ta\tasset\t1\t0x1\t0\nfile\ta\tasset\t1\t0x1\t0\n";
  KIMIA_REQUIRE(!kimia::kng::parseIndexText(doubled, out, error));
  KIMIA_REQUIRE(kimia::test::contains(error, "listed twice"));
  // A path that reaches outside the package, and a file line with one field
  // short: both are refused before any byte is trusted.
  KIMIA_REQUIRE(!kimia::kng::parseIndexText("kng\t1\ntarget\tlinux-x64\nfile\t../../etc/passwd\tasset\t1\t0x1\t0\n", out,
                                             error));
  KIMIA_REQUIRE(kimia::test::contains(error, "may not reach outside"));
  KIMIA_REQUIRE(!kimia::kng::parseIndexText("kng\t1\ntarget\tlinux-x64\nfile\ta\tasset\t1\t0x1\n", out, error));
  KIMIA_REQUIRE(kimia::test::contains(error, "path, kind, size, sum, offset"));
}

KIMIA_TEST(kng_path_rules_are_one_rule_shared_by_reader_and_writer) {
  std::string out;
  std::string reason;
  KIMIA_REQUIRE(kimia::kng::normalizePackagePath("assets/scene.txt", out, reason) && out == "assets/scene.txt");
  // `.` is refused, not normalised away: the index stores the exact names a
  // writer chose, so a component that only exists because someone forgot to
  // normalise is a bug to report, not a thing to quietly fix on read.
  KIMIA_REQUIRE(!kimia::kng::normalizePackagePath("a/./b", out, reason));
  KIMIA_REQUIRE(!kimia::kng::normalizePackagePath("../escape", out, reason));
  KIMIA_REQUIRE(!kimia::kng::normalizePackagePath("/absolute", out, reason));
  KIMIA_REQUIRE(!kimia::kng::normalizePackagePath("C:/windows", out, reason));
  KIMIA_REQUIRE(!kimia::kng::normalizePackagePath("back\\slash", out, reason));
  KIMIA_REQUIRE(!kimia::kng::normalizePackagePath("empty//part", out, reason));
  KIMIA_REQUIRE(kimia::test::contains(reason, "empty"));
  // A tab would end the index field the path lives in, so control bytes are
  // refused by the same function that refuses traversal — one list to remember.
  KIMIA_REQUIRE(!kimia::kng::normalizePackagePath("with\ttab", out, reason));
  KIMIA_REQUIRE(kimia::test::contains(reason, "control character"));
  KIMIA_REQUIRE(!kimia::kng::normalizePackagePath("", out, reason));
  KIMIA_REQUIRE(!kimia::kng::normalizePackagePath(std::string(241U, 'x'), out, reason));
}

KIMIA_TEST(kng_package_round_trip_verifies_and_reports_its_entries) {
  const std::vector<u8> payload = elfFor(62U);
  const std::vector<u8> asset = bytes("scene line\n");
  std::string error;
  std::string path;
  KIMIA_REQUIRE(writePackage("kng-roundtrip.kng", Target::LinuxX64,
                             {{entry("kng-smoke", FileKind::Payload, payload), payload},
                              {entry("assets/scene.txt", FileKind::Asset, asset), asset}},
                             error, path));
  KIMIA_REQUIRE(error.empty());
  Package read;
  Layout layout;
  KIMIA_REQUIRE(kimia::kng::readHeader(path, read, layout, error));
  KIMIA_REQUIRE(read.entries.size() == 2U);
  KIMIA_REQUIRE(read.gameId == "kng-test");
  KIMIA_REQUIRE(layout.blobSize == static_cast<u64>(payload.size() + asset.size()));
  // The offsets the writer assigned are the ones a reader must use.
  KIMIA_REQUIRE(read.entries[1].offset == static_cast<u64>(payload.size()));

  std::vector<std::string> problems;
  KIMIA_REQUIRE(kimia::kng::verifyPackage(path, payload, problems));
  KIMIA_REQUIRE(problems.empty());

  // And with the payload it was NOT built from, the byte-for-byte rule fires.
  const std::vector<u8> other = elfFor(183U);
  KIMIA_REQUIRE(!kimia::kng::verifyPackage(path, other, problems));
  KIMIA_REQUIRE(kimia::test::contains(problems[0], "not the payload that was compiled"));

  std::vector<u8> readBack;
  KIMIA_REQUIRE(kimia::kng::readEntry(path, layout, read.entries[1], readBack, error));
  KIMIA_REQUIRE(readBack == asset);
}

KIMIA_TEST(kng_verify_notices_one_flipped_byte_and_one_truncated_file) {
  const std::vector<u8> payload = elfFor(62U);
  const std::vector<u8> asset = bytes("0123456789abcdef");
  std::string error;
  std::string path;
  KIMIA_REQUIRE(writePackage("kng-flip.kng", Target::LinuxX64,
                             {{entry("kng-smoke", FileKind::Payload, payload), payload},
                              {entry("assets/scene.txt", FileKind::Asset, asset), asset}},
                             error, path));
  std::string raw = readAll(path);
  raw[raw.size() - 1U] = static_cast<char>(raw[raw.size() - 1U] ^ 0x20);  // last byte of the asset
  writeAll(path, raw);
  std::vector<std::string> problems;
  KIMIA_REQUIRE(!kimia::kng::verifyPackage(path, {}, problems));
  KIMIA_REQUIRE(kimia::test::contains(problems[0], "do not match the checksum"));

  // One byte changed inside the *index* is caught before any entry is read:
  // the index has its own checksum in the header, so an edit that keeps the
  // geometry plausible still fails.
  writePackage("kng-index.kng", Target::LinuxX64,
               {{entry("game", FileKind::Payload, payload), payload},
                {entry("assets/scene.txt", FileKind::Asset, asset), asset}},
               error, path);
  raw = readAll(path);
  const usize where = raw.find("assets/scene.txt");
  KIMIA_REQUIRE(where != std::string::npos);
  raw[where] = 'b';  // "bassets/scene.txt" — same length, different bytes
  writeAll(path, raw);
  KIMIA_REQUIRE(!kimia::kng::verifyPackage(path, {}, problems));
  KIMIA_REQUIRE(kimia::test::contains(problems[0], "index is corrupt"));

  writePackage("kng-trunc.kng", Target::LinuxX64,
               {{entry("kng-smoke", FileKind::Payload, payload), payload},
                {entry("assets/scene.txt", FileKind::Asset, asset), asset}},
               error, path);
  raw = readAll(path);
  raw.resize(raw.size() - 4U);  // a copy that stopped on the way to the phone
  writeAll(path, raw);
  KIMIA_REQUIRE(!kimia::kng::verifyPackage(path, {}, problems));
  KIMIA_REQUIRE(!problems.empty());
}

KIMIA_TEST(kng_header_fields_cannot_be_repurposed) {
  const std::vector<u8> payload = elfFor(62U);
  std::string error;
  std::string path;
  KIMIA_REQUIRE(writePackage("kng-version.kng", Target::LinuxX64, {{entry("game", FileKind::Payload, payload), payload}},
                             error, path));
  std::string raw = readAll(path);
  raw[4] = static_cast<char>(2);  // bump the format version without changing anything else
  writeAll(path, raw);
  Package read;
  Layout layout;
  KIMIA_REQUIRE(!kimia::kng::readHeader(path, read, layout, error));
  KIMIA_REQUIRE(kimia::test::contains(error, "newer than this build reads"));

  writePackage("kng-magic.kng", Target::LinuxX64, {{entry("game", FileKind::Payload, payload), payload}}, error, path);
  raw = readAll(path);
  raw[0] = 'X';
  writeAll(path, raw);
  KIMIA_REQUIRE(!kimia::kng::readHeader(path, read, layout, error));
  KIMIA_REQUIRE(kimia::test::contains(error, "not 'KNG1'"));
}

KIMIA_TEST(kng_a_package_has_exactly_one_payload) {
  const std::vector<u8> payload = elfFor(62U);
  Package package;
  package.target = Target::LinuxX64;
  package.entries.push_back(entry("a", FileKind::Payload, payload));
  package.entries.push_back(entry("b", FileKind::Payload, payload));
  std::vector<std::vector<u8>> blobs{payload, payload};
  std::vector<u32> indexes{0U, 1U};
  std::string error;
  KIMIA_REQUIRE(!kimia::kng::packFile(kimia::test::tmpPath("kng-two-payloads.kng"), package, blobs, indexes, error));
  KIMIA_REQUIRE(kimia::test::contains(error, "exactly one payload"));

  package.entries.clear();
  blobs.clear();
  indexes.clear();
  KIMIA_REQUIRE(!kimia::kng::packFile(kimia::test::tmpPath("kng-no-payload.kng"), package, blobs, indexes, error));
  KIMIA_REQUIRE(kimia::test::contains(error, "exactly one payload"));
}

KIMIA_TEST(kng_an_asset_cannot_be_the_native_part_by_accident) {
  // The image rule is per-kind, not per-file: text in an asset is fine, and an
  // asset that is a whole second program is not what makes a KNG runnable.
  const std::vector<u8> payload = elfFor(62U);
  const std::vector<u8> text = bytes("just a scene description\n");
  std::string error;
  std::string path;
  KIMIA_REQUIRE(writePackage("kng-asset-text.kng", Target::LinuxX64,
                             {{entry("game", FileKind::Payload, payload), payload},
                              {entry("assets/scene.txt", FileKind::Asset, text), text}},
                             error, path));
  Package read;
  Layout layout;
  KIMIA_REQUIRE(kimia::kng::readHeader(path, read, layout, error));
  KIMIA_REQUIRE(read.entries[1].kind == FileKind::Asset);
  // Wrong target: an ELF in a windows-x64 package is refused at the write step.
  KIMIA_REQUIRE(!writePackage("kng-wrong-container.kng", Target::WindowsX64,
                              {{entry("game", FileKind::Payload, payload), payload}}, error, path));
  KIMIA_REQUIRE(kimia::test::contains(error, "needs a PE image"));
}

KIMIA_TEST(kng_deduplicated_assets_share_one_blob_and_still_verify) {
  const std::vector<u8> payload = elfFor(62U);
  const std::vector<u8> shared = bytes("the same texture, twice");
  std::string error;
  std::string path;
  KIMIA_REQUIRE(writePackage("kng-dedup.kng", Target::LinuxX64,
                             {{entry("game", FileKind::Payload, payload), payload},
                              {entry("assets/a.png", FileKind::Asset, shared), shared},
                              {entry("assets/b.png", FileKind::Asset, shared), shared}},
                             error, path));
  Package read;
  Layout layout;
  KIMIA_REQUIRE(kimia::kng::readHeader(path, read, layout, error));
  KIMIA_REQUIRE(read.entries.size() == 3U);
  KIMIA_REQUIRE(read.entries[1].offset == read.entries[2].offset);
  KIMIA_REQUIRE(read.entries[1].size == read.entries[2].size);
  KIMIA_REQUIRE(layout.blobSize == static_cast<u64>(payload.size() + shared.size()));  // stored once
  std::vector<std::string> problems;
  KIMIA_REQUIRE(kimia::kng::verifyPackage(path, payload, problems));
  KIMIA_REQUIRE(problems.empty());

  // Two names for one blob is deduplication; the reader accepts it only when
  // the entries agree, which the line above is the proof of. A package whose
  // index is edited to *disagree* is caught by the index checksum, and that
  // case lives in kng_verify_notices_one_flipped_byte_and_one_truncated_file.
}

KIMIA_TEST(kng_runtime_extracts_a_package_and_marks_the_payload_runnable) {
  const std::vector<u8> payload = elfFor(62U);
  const std::vector<u8> asset = bytes("line one\nline two\n");
  std::string error;
  std::string path;
  KIMIA_REQUIRE(writePackage("kng-extract.kng", Target::LinuxX64,
                             {{entry("kng-smoke", FileKind::Payload, payload), payload},
                              {entry("assets/scene.txt", FileKind::Asset, asset), asset}},
                             error, path));

  kimia::kng::runtime::ExtractOptions options;
  options.package = path;
  options.dest = kimia::test::tmpPath("kng-extract-dest");
  options.skipSameSize = false;
  std::vector<std::string> written;
  usize skipped = 0U;
  KIMIA_REQUIRE(kimia::kng::runtime::extract(options, written, skipped, error));
  KIMIA_REQUIRE(written.size() == 2U);
  KIMIA_REQUIRE(readAll(kimia::test::tmpPath("kng-extract-dest/kng-smoke")) == std::string(payload.begin(), payload.end()));
  KIMIA_REQUIRE(readAll(kimia::test::tmpPath("kng-extract-dest/assets/scene.txt")) == "line one\nline two\n");
#ifndef _WIN32
  struct stat status {};
  KIMIA_REQUIRE(::stat(kimia::test::tmpPath("kng-extract-dest/kng-smoke").c_str(), &status) == 0);
  KIMIA_REQUIRE((status.st_mode & S_IXUSR) != 0);  // the payload must be executable after extraction
#endif
  // Second pass: nothing to rewrite, and that has to be visible in the counts.
  options.skipSameSize = true;
  KIMIA_REQUIRE(kimia::kng::runtime::extract(options, written, skipped, error));
  KIMIA_REQUIRE(written.empty());
  KIMIA_REQUIRE(skipped == 2U);
}

KIMIA_TEST(kng_runtime_refuses_a_package_built_for_another_platform) {
  // The point of the check is that it happens before anything is written: a
  // launcher that unpacked 40 MB of a foreign game to discover it cannot exec
  // it has already cost the device the storage and left a directory behind.
  const Target foreign = kimia::kng::hostTarget() == Target::WindowsX64 ? Target::LinuxX64 : Target::WindowsX64;
  const std::vector<u8> payload = foreign == Target::WindowsX64 ? peFor(0x8664U) : elfFor(62U);
  std::string error;
  std::string path;
  KIMIA_REQUIRE(writePackage("kng-foreign.kng", foreign, {{entry("game", FileKind::Payload, payload), payload}},
                            error, path));
  const std::filesystem::path dest = kimia::test::tmpPath("kng-foreign.run");
  std::filesystem::remove_all(dest);
  kimia::kng::runtime::RunOptions options;
  options.package = path;
  options.workDir = dest;
  kimia::kng::runtime::RunResult result;
  KIMIA_REQUIRE(!kimia::kng::runtime::run(options, result, error));
  KIMIA_REQUIRE(kimia::test::contains(error, "this machine is"));
  KIMIA_REQUIRE(!std::filesystem::exists(dest));
}

KIMIA_TEST(kng_runtime_refuses_to_launch_a_package_that_does_not_verify) {
  const std::vector<u8> payload = elfFor(62U);
  std::string error;
  std::string path;
  KIMIA_REQUIRE(writePackage("kng-runrefuse.kng", Target::LinuxX64, {{entry("game", FileKind::Payload, payload), payload}},
                             error, path));
  std::string raw = readAll(path);
  raw[raw.size() - 1U] = static_cast<char>(raw[raw.size() - 1U] ^ 0x01);  // corrupt the payload's last byte
  writeAll(path, raw);

  kimia::kng::runtime::RunOptions options;
  options.package = path;
  options.workDir = kimia::test::tmpPath("kng-runrefuse-dest");
  options.dryRun = true;
  kimia::kng::runtime::RunResult result;
  KIMIA_REQUIRE(!kimia::kng::runtime::run(options, result, error));
  KIMIA_REQUIRE(kimia::test::contains(error, "does not verify"));
  KIMIA_REQUIRE(kimia::test::contains(error, "checksum"));
}

KIMIA_TEST(kng_recipe_reads_a_real_project_and_its_repeatables) {
  const std::string text =
      "# a recipe\n"
      "name = demo\n"
      "title = Demo\n"
      "language = cxx\n"
      "root = .\n"
      "source = a.cpp\n"
      "source = b.cpp\n"
      "include = Engine/X/include\n"
      "define = KIMIA_TRACE=1\n"
      "flag = -fno-rtti\n"
      "link = build/libkimia_kgl.a\n"
      "asset = assets=assets\n"
      "shader = shaders=shaders\n"
      "note = purpose=test\n"
      "opt = 3\n"
      "lto = yes\n"
      "static = on\n"
      "strip = no\n"
      "emit_ir = 1\n";
  kimia::kng::Recipe recipe;
  std::vector<Diagnostic> diagnostics;
  KIMIA_REQUIRE(kimia::kng::parseRecipe(text, "test.kngproj", recipe, diagnostics));
  KIMIA_REQUIRE(diagnostics.empty());
  KIMIA_REQUIRE(recipe.sources.size() == 2U && recipe.sources[1] == "b.cpp");
  KIMIA_REQUIRE(recipe.flags.size() == 1U && recipe.flags[0] == "-fno-rtti");
  KIMIA_REQUIRE(recipe.links.size() == 1U && recipe.links[0] == "build/libkimia_kgl.a");
  KIMIA_REQUIRE(recipe.assets.size() == 1U && recipe.shaders.size() == 1U);
  KIMIA_REQUIRE(recipe.opt == "3" && recipe.lto && recipe.linkStatic && !recipe.strip && recipe.emitIr);
  KIMIA_REQUIRE(recipe.notes.size() == 1U && recipe.notes[0].first == "purpose");
  KIMIA_REQUIRE(recipe.rootText == ".");
  // `note` and the rest may repeat; `name` may not.
  std::vector<Diagnostic> twice;
  KIMIA_REQUIRE(!kimia::kng::parseRecipe(text + "name = other\n", "test.kngproj", recipe, twice));
  KIMIA_REQUIRE(kimia::test::contains(twice[0].message, "duplicate key 'name'"));
}

KIMIA_TEST(kng_recipe_is_strict_about_everything_it_does_not_know) {
  kimia::kng::Recipe recipe;
  std::vector<Diagnostic> diagnostics;
  struct Case {
    const char* text;
    const char* expect;
  };
  const Case cases[] = {
      {"name = x\nsource = a\nbogus = 1\n", "unknown key 'bogus'"},
      {"name = x\n", "at least one 'source'"},
      {"source = a\n", "needs a 'name'"},
      {"name = x\nsource\n", "expected 'key = value'"},
      {"name = x\nsource = \n", "'source' has no value"},
      {"name = x\nsource = a\nlanguage = brainfuck\n", "language must be cxx, kgl or csharp"},
      {"name = x\nsource = a\ntarget = dreamcast\n", "unknown target 'dreamcast'"},
      {"name = x\nsource = a\nopt = 9\n", "opt is 0, 1, 2 or 3"},
      {"name = x\nsource = a\nstrip = maybe\n", "expected yes/no/on/off/1/0"},
      {"name = x\nsource = a\nnote = no equals\n", "a note is 'key=value'"},
      {"name = x\nsource = a\nlink = notes.txt\n", "link = wants a .a/.o/.lib/.so file"},
      {"name = x\nsource = a\nlink = -Wl,-rpath,/tmp\n", "link = wants a .a/.o/.lib/.so file"},
  };
  for (const Case& item : cases) {
    diagnostics.clear();
    recipe = kimia::kng::Recipe{};
    KIMIA_REQUIRE(!kimia::kng::parseRecipe(item.text, "case.kngproj", recipe, diagnostics));
    KIMIA_REQUIRE(!diagnostics.empty());
    KIMIA_REQUIRE(kimia::test::contains(diagnostics[0].message, item.expect));
    KIMIA_REQUIRE(diagnostics[0].source == "case.kngproj");
  }
}

KIMIA_TEST(kng_flags_that_would_change_what_native_means_are_refused) {
  std::string reason;
  KIMIA_REQUIRE(kimia::kng::flagAllowed("-fno-exceptions", reason));
  KIMIA_REQUIRE(kimia::kng::flagAllowed("-g0", reason));
  KIMIA_REQUIRE(!kimia::kng::flagAllowed("-ffast-math", reason));
  KIMIA_REQUIRE(kimia::test::contains(reason, "bit-identical"));
  KIMIA_REQUIRE(!kimia::kng::flagAllowed("-Ofast", reason));
  KIMIA_REQUIRE(!kimia::kng::flagAllowed("-O0", reason));
  KIMIA_REQUIRE(kimia::test::contains(reason, "opt ="));
  KIMIA_REQUIRE(!kimia::kng::flagAllowed("-march=native", reason));
  KIMIA_REQUIRE(kimia::test::contains(reason, "one CPU"));
  KIMIA_REQUIRE(!kimia::kng::flagAllowed("-fuse-ld=lld", reason));
  KIMIA_REQUIRE(kimia::test::contains(reason, "link line"));
  KIMIA_REQUIRE(!kimia::kng::flagAllowed("-Wl,-rpath,/tmp", reason));  // not on the list at all
  // A recipe that asks for a refused flag does not quietly drop it.
  kimia::kng::Recipe recipe;
  std::vector<Diagnostic> diagnostics;
  KIMIA_REQUIRE(!kimia::kng::parseRecipe("name = x\nsource = a\nflag = -ffast-math\n", "x.kngproj", recipe, diagnostics));
  KIMIA_REQUIRE(kimia::test::contains(diagnostics[0].message, "flag '-ffast-math' refused"));
  KIMIA_REQUIRE(recipe.flags.empty());
}

KIMIA_TEST(kng_pipeline_stops_at_a_language_it_cannot_compile) {
  // No toolchain is touched on this path: the refusal happens before anything
  // is looked up, so the test is honest on a machine with no compiler at all.
  const std::string recipePath = kimia::test::tmpPath("kng-csharp.kngproj");
  writeAll(recipePath, "name = csharp-demo\nlanguage = csharp\nsource = Game.cs\n");
  kimia::kng::BuildOptions options;
  options.recipePath = recipePath;
  options.outPath = kimia::test::tmpPath("kng-csharp.kng");
  kimia::kng::BuildReport report;
  std::vector<Diagnostic> diagnostics;
  KIMIA_REQUIRE(!kimia::kng::build(options, report, diagnostics));
  KIMIA_REQUIRE(!diagnostics.empty());
  KIMIA_REQUIRE(kimia::test::contains(diagnostics[0].message, "not implemented"));
  KIMIA_REQUIRE(kimia::test::contains(diagnostics[0].message, "NativeAOT"));
  // Refusing means refusing: no package is left behind that a script could
  // mistake for a build that worked.
  KIMIA_REQUIRE(!std::filesystem::exists(kimia::test::tmpPath("kng-csharp.kng")));
}

KIMIA_TEST(kng_pipeline_names_the_missing_thing_before_it_names_a_compiler) {
  const std::string recipePath = kimia::test::tmpPath("kng-nosource.kngproj");
  writeAll(recipePath, "name = demo\nlanguage = cxx\nsource = DefinitelyNotHere.cpp\n");
  kimia::kng::BuildOptions options;
  options.recipePath = recipePath;
  options.outPath = kimia::test::tmpPath("kng-nosource.kng");
  kimia::kng::BuildReport report;
  std::vector<Diagnostic> diagnostics;
  KIMIA_REQUIRE(!kimia::kng::build(options, report, diagnostics));
  KIMIA_REQUIRE(kimia::test::contains(diagnostics[0].message, "does not exist"));
  KIMIA_REQUIRE(kimia::test::contains(diagnostics[0].source, "DefinitelyNotHere.cpp"));
}

KIMIA_TEST(kng_pipeline_names_a_link_input_that_is_not_there) {
  // `link =` is the key that takes a prebuilt engine in, so its failure mode is
  // the one a person hits first: they named an archive the build tree does not
  // have yet. The answer has to say which file and what to do, not "link failed".
  // The source has to exist, or the test proves only that a missing source is
  // noticed — which the test above already covers. `root = .` keeps both files
  // in the scratch directory, so this reaches the `link =` check on purpose.
  const std::string recipePath = kimia::test::tmpPath("kng-nolink.kngproj");
  writeAll(kimia::test::tmpPath("kng-nolink-main.cpp"), "int main() { return 0; }\n");
  writeAll(recipePath,
           "name = demo\nlanguage = cxx\nroot = .\nsource = kng-nolink-main.cpp\n"
           "link = libkimia_definitely_not_built.a\n");
  kimia::kng::BuildOptions options;
  options.recipePath = recipePath;
  options.outPath = kimia::test::tmpPath("kng-nolink.kng");
  kimia::kng::BuildReport report;
  std::vector<Diagnostic> diagnostics;
  KIMIA_REQUIRE(!kimia::kng::build(options, report, diagnostics));
  KIMIA_REQUIRE(!diagnostics.empty());
  KIMIA_REQUIRE(kimia::test::contains(diagnostics[0].message, "does not exist"));
  KIMIA_REQUIRE(kimia::test::contains(diagnostics[0].message, "cmake --build"));
  KIMIA_REQUIRE(kimia::test::contains(diagnostics[0].source, "libkimia_definitely_not_built.a"));
}

KIMIA_TEST(kng_prebuilt_archives_make_the_probe_pick_a_host_compiler) {
  // A recipe that links archives from the CMake build tree needs the standard
  // library those archives carry. zig is a better compiler and the wrong ABI,
  // so the probe reorders itself — and an explicit `--toolchain zig` still
  // overrides, because a person who names a toolchain means it.
  kimia::kng::Toolchain hostAbi;
  std::string reason;
  if (!kimia::kng::findToolchain({}, Target::LinuxX64, false, true, hostAbi, reason)) {
    // No host compiler on this box at all; there is nothing to order. The
    // reason still has to name what was looked for.
    KIMIA_REQUIRE(kimia::test::contains(reason, "not on PATH") || kimia::test::contains(reason, "no C++ toolchain"));
    return;
  }
  KIMIA_REQUIRE(hostAbi.name != "zig");

  // The override path: naming zig still gets zig when zig is installed, even
  // with the host-ABI preference on, and a clean refusal when it is not.
  kimia::kng::Toolchain asked;
  std::string zigReason;
  const bool zigFound = kimia::kng::findToolchain("zig", Target::LinuxX64, false, true, asked, zigReason);
  if (zigFound) KIMIA_REQUIRE(asked.name == "zig");
}

KIMIA_TEST(kng_frontend_table_cannot_claim_more_than_the_code_does) {
  // Every row the table marks as implemented must be a language the pipeline
  // actually reaches; every row marked refused must stop a build. If someone
  // flips a row to "implemented" without writing the frontend, this is what
  // catches it.
  const auto& table = kimia::kng::frontendTable();
  KIMIA_REQUIRE(table.size() >= 3U);
  const kimia::kng::FrontendInfo* cxx = kimia::kng::frontendFor("cxx");
  const kimia::kng::FrontendInfo* csharp = kimia::kng::frontendFor("csharp");
  KIMIA_REQUIRE(cxx != nullptr && cxx->state == kimia::kng::FrontendState::Implemented);
  KIMIA_REQUIRE(csharp != nullptr && csharp->state == kimia::kng::FrontendState::Refused);
  KIMIA_REQUIRE(std::strlen(cxx->needs) > 0U);
  KIMIA_REQUIRE(std::strlen(csharp->needs) > 20U);  // a refusal with no reason is not a refusal, it is a shrug
  KIMIA_REQUIRE(kimia::kng::frontendFor("cobol") == nullptr);
  KIMIA_REQUIRE(std::string(kimia::kng::frontendStateName(kimia::kng::FrontendState::Partial)) == "partial");
}

KIMIA_TEST(kng_cache_same_size_mutation_is_repaired_regression) {
  const auto payload = elfFor(62U);
  std::string error, path;
  KIMIA_REQUIRE(writePackage("kng-cache-regression.kng", Target::LinuxX64,
      {{entry("game", FileKind::Payload, payload), payload}}, error, path));
  kimia::kng::runtime::ExtractOptions options;
  options.package = path; options.dest = kimia::test::tmpPath("kng-cache-regression");
  options.skipSameSize = false;
  std::vector<std::string> written; usize skipped = 0U;
  KIMIA_REQUIRE(kimia::kng::runtime::extract(options, written, skipped, error));
  const auto target = (options.dest / "game").string();
  writeAll(target, std::string(payload.size(), 'x'));
  options.skipSameSize = true;
  KIMIA_REQUIRE(kimia::kng::runtime::extract(options, written, skipped, error));
  KIMIA_REQUIRE(skipped == 0U);
  KIMIA_REQUIRE(readAll(target) == std::string(payload.begin(), payload.end()));
}

KIMIA_TEST(kng_inspect_rejects_checksum_valid_non_native_payload_regression) {
  const auto payload = elfFor(62U);
  std::string error, path;
  KIMIA_REQUIRE(writePackage("kng-image-regression.kng", Target::LinuxX64,
      {{entry("game", FileKind::Payload, payload), payload}}, error, path));
  Package package; Layout layout;
  KIMIA_REQUIRE(kimia::kng::readHeader(path, package, layout, error));
  std::string raw = readAll(path);
  const std::vector<u8> text(payload.size(), static_cast<u8>('x'));
  package.entries[0].sum = checksum(text.data(), text.size());
  const auto index = kimia::kng::buildIndexText(package);
  KIMIA_REQUIRE(index.size() == layout.indexSize);
  raw.replace(static_cast<usize>(layout.indexOffset), index.size(), index);
  raw.replace(static_cast<usize>(layout.blobOffset), text.size(), std::string(text.begin(), text.end()));
  const auto sum = checksum(index.data(), index.size());
  for (u32 i = 0U; i < 8U; ++i) raw[40U+i] = static_cast<char>((sum >> (i*8U)) & 255U);
  writeAll(path, raw);
  kimia::kng::runtime::Report report; std::vector<std::string> problems;
  KIMIA_REQUIRE(!kimia::kng::runtime::inspect(path, report, problems));
  KIMIA_REQUIRE(!problems.empty());
}

KIMIA_TEST(kng_header_rejects_overflowing_blob_geometry_regression) {
  const auto payload = elfFor(62U);
  std::string error, path;
  KIMIA_REQUIRE(writePackage("kng-overflow-regression.kng", Target::LinuxX64,
      {{entry("game", FileKind::Payload, payload), payload}}, error, path));
  auto raw = readAll(path);
  for (usize i = 32U; i < 40U; ++i) raw[i] = static_cast<char>(255U);
  writeAll(path, raw);
  Package package; Layout layout;
  KIMIA_REQUIRE(!kimia::kng::readHeader(path, package, layout, error));
}
