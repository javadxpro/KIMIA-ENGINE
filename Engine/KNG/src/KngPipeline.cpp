#include <kimia/KngPipeline.h>

#include <kimia/KGL.h>  // the manifest reader KNG reuses instead of writing its own
#include <kimia/KngRuntime.h>
#include <kimia/TextFormat.h>
#include <kimia/Version.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <system_error>

#ifndef _WIN32
#include <sys/wait.h>
#else
#define popen _popen
#define pclose _pclose
#endif

namespace kimia::kng {
namespace {

void report(std::vector<Diagnostic>& diagnostics, const std::string& source, std::string message) {
  Diagnostic diagnostic;
  diagnostic.source = source;
  diagnostic.message = std::move(message);
  diagnostics.push_back(diagnostic);
}

double secondsSince(std::chrono::steady_clock::time_point start) {
  return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

u64 fileSizeOf(const std::filesystem::path& path) {
  std::error_code code;
  const auto size = std::filesystem::file_size(path, code);
  return code ? 0U : static_cast<u64>(size);
}

std::string quoteArg(const std::string& text) {
#ifndef _WIN32
  std::string out = "'";
  for (const char c : text) {
    if (c == '\'') {
      out += "'\\''";
    } else {
      out += c;
    }
  }
  return out + "'";
#else
  if (text.empty()) return "\"\"";
  std::string out = "\"";
  for (const char c : text) {
    if (c == '"') out += "\\\"";
    out += c;
  }
  return out + "\"";
#endif
}

std::string commandLine(const std::vector<std::string>& argv) {
  std::string line;
  for (usize i = 0U; i < argv.size(); ++i) {
    if (i != 0U) line += ' ';
    line += quoteArg(argv[i]);
  }
  return line;
}

// A shell, with every word quoted by hand, because the same build has to work
// in Termux, on a Linux box and in cmd.exe without adding a process library to
// a tree that vendors three third-party dependencies on purpose. Recipe text
// never reaches this as a fragment — only as one whole quoted word.
bool runCommand(const std::vector<std::string>& argv, std::string& output, int& code, std::string& error) {
  const std::string line = commandLine(argv) + " 2>&1";
  FILE* pipe = ::popen(line.c_str(), "r");
  if (pipe == nullptr) {
    error = "cannot run: " + line;
    code = -1;
    return false;
  }
  char buffer[4096];
  while (std::fgets(buffer, static_cast<int>(sizeof(buffer)), pipe) != nullptr) output += buffer;
  const int status = ::pclose(pipe);
#ifndef _WIN32
  code = WIFEXITED(status) ? WEXITSTATUS(status) : (128 + WTERMSIG(status));
#else
  code = status;
#endif
  return true;
}

std::string firstLine(std::string text) {
  text = trimmed(text);
  const usize end = text.find('\n');
  return end == std::string::npos ? text : text.substr(0, end);
}

std::string tailOf(const std::string& text, usize lines) {
  std::vector<std::string> parts;
  std::istringstream input{text};
  std::string line;
  while (std::getline(input, line)) {
    if (!trimmed(line).empty()) parts.push_back(trimmed(line));
  }
  std::string out;
  for (usize i = parts.size() > lines ? parts.size() - lines : 0U; i < parts.size(); ++i) {
    if (!out.empty()) out += "\n";
    out += "  " + parts[i];
  }
  return out.empty() ? "  (the toolchain printed nothing)" : out;
}

bool readFileBytes(const std::filesystem::path& path, std::vector<u8>& out, std::string& error) {
  std::ifstream input(path, std::ios::binary | std::ios::ate);
  if (!input) {
    error = "cannot open " + path.string();
    return false;
  }
  const std::streampos size = input.tellg();
  input.seekg(0, std::ios::beg);
  const auto length = size < 0 ? 0 : static_cast<usize>(size);
  out.assign(length, 0U);
  if (!out.empty()) {
    input.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
    if (static_cast<usize>(input.gcount()) != out.size()) {
      error = "short read on " + path.string();
      return false;
    }
  }
  return true;
}

struct Candidate {
  const char* name;
  std::vector<std::string> invoke;
  bool crossCapable;
  bool llvmIr;
  bool usesLld;
};

const std::vector<Candidate>& candidates() {
  // Best first, and the order is a fact about this repo's environments: zig
  // carries its own clang, its own musl and its own linker, which is the only
  // way one linux box produces a windows PE and an arm64 static ELF without
  // six sysroot packages. clang++ and g++ build what they are installed on.
  static const std::vector<Candidate> table = {
      {"zig", {"zig", "c++"}, true, true, true},
      {"clang++", {"clang++"}, false, true, true},
      {"g++", {"g++"}, false, false, false},
      // The host's default C++ compiler, and the one CMake uses when nothing
      // says otherwise. It is in the table because a recipe that links prebuilt
      // archives wants *that* compiler — the one whose standard library the
      // archives were built against — and on Termux `c++` is clang while on a
      // Debian box it is g++. `llvmIr` stays false: this name promises only
      // "the host compiler", so `emit_ir` refuses rather than guessing which
      // compiler answers to `c++` today.
      {"c++", {"c++"}, false, false, false},
  };
  return table;
}

bool toolchainPresent(const Candidate& candidate, Toolchain& out) {
  std::string output;
  int code = -1;
  std::string error;
  // `--version` and not a bare invocation: a compiler with no input files exits
  // nonzero all by itself, and that would read as "not installed" on a box that
  // has it. The probe has to fail only for the reason we are testing for.
  std::vector<std::string> probe = candidate.invoke;
  probe.emplace_back("--version");
  if (!runCommand(probe, output, code, error) || code != 0) return false;
  out.name = candidate.name;
  out.version = firstLine(output);
  out.invoke = candidate.invoke;
  out.crossCapable = candidate.crossCapable;
  out.llvmIr = candidate.llvmIr;
  out.usesLld = candidate.usesLld;
  return true;
}

constexpr u64 kMaxAssetBytes = 512ULL * 1024ULL * 1024ULL;
constexpr usize kMaxAssetFiles = 4096U;

// Everything that goes into the package, in one place, with dedup built in:
// two paths whose bytes are identical store one blob and list two entries.
// That is what makes a character pack sharing one texture cheap, and the
// format allows it (see `readHeader`'s overlap rule) rather than tolerating it.
struct Collected {
  std::vector<std::string> paths;
  std::vector<FileKind> kinds;
  std::vector<u32> blobIndex;
  std::vector<std::vector<u8>> blobs;
  std::map<u64, usize> seen;  // checksum -> blob index, so 4000 files stay linear
  u32 deduped = 0U;
  u64 uniqueBytes = 0U;
  u64 contentBytes = 0U;  // the same, minus the payload: what a player downloads

  void add(const std::string& path, FileKind kind, std::vector<u8>&& bytes) {
    const u64 sum = checksum(bytes.data(), bytes.size());
    usize index = blobs.size();
    const auto known = seen.find(sum);
    if (known != seen.end() && blobs[known->second].size() == bytes.size()) {
      index = known->second;
      deduped += 1U;
    }
    if (index == blobs.size()) {
      index = static_cast<usize>(blobs.size());
      seen[sum] = index;
      uniqueBytes += static_cast<u64>(bytes.size());
      if (kind != FileKind::Payload) contentBytes += static_cast<u64>(bytes.size());
      blobs.push_back(std::move(bytes));
    }
    paths.push_back(path);
    kinds.push_back(kind);
    blobIndex.push_back(static_cast<u32>(index));
  }
};

bool addFile(Collected& acc, const std::filesystem::path& file, const std::string& packagePath, FileKind kind,
              std::string& error) {
  std::vector<u8> bytes;
  if (!readFileBytes(file, bytes, error)) {
    error = file.string() + ": " + error;
    return false;
  }
  if (bytes.size() > kMaxAssetBytes) {
    error = file.string() + ": " + std::to_string(bytes.size()) + " bytes is over the " +
            std::to_string(kMaxAssetBytes) + " byte limit per file";
    return false;
  }
  std::string normalized;
  if (!normalizePackagePath(packagePath, normalized, error)) {
    error = file.string() + ": " + error;
    return false;
  }
  acc.add(normalized, kind, std::move(bytes));
  return true;
}

// `dir` or `dir=where/inside/the/package` — the same shape
// Tools/make_embedded_assets.py takes, so a build recipe and an APK asset pack
// say the same thing about the same tree.
bool parseMapping(const std::string& text, std::filesystem::path& src, std::string& dest, std::string& error) {
  const usize equals = text.rfind('=');
  const std::string srcText = equals == std::string::npos ? text : text.substr(0, equals);
  dest = equals == std::string::npos ? trimmed(srcText) : trimmed(text.substr(equals + 1U));
  while (!dest.empty() && dest.back() == '/') dest.pop_back();
  src = std::filesystem::path(trimmed(srcText));
  if (src.empty()) {
    error = "no source directory before '='";
    return false;
  }
  return true;
}

bool collectTree(Collected& acc, const std::filesystem::path& srcDir, const std::string& destPrefix, FileKind kind,
                 std::string& error) {
  if (!std::filesystem::exists(srcDir)) {
    error = "directory does not exist: " + srcDir.string();
    return false;
  }
  if (!std::filesystem::is_directory(srcDir)) {
    error = "not a directory: " + srcDir.string();
    return false;
  }
  std::vector<std::filesystem::path> files;
  for (const auto& item : std::filesystem::recursive_directory_iterator(srcDir)) {
    if (item.is_symlink()) {
      error = "refusing to follow the symlink " + item.path().string() + " — a package cannot point outside itself";
      return false;
    }
    if (item.is_regular_file()) files.push_back(item.path());
  }
  std::sort(files.begin(), files.end());
  if (files.size() > kMaxAssetFiles) {
    error = srcDir.string() + ": " + std::to_string(files.size()) + " files, over the limit of " +
            std::to_string(kMaxAssetFiles) + " per tree";
    return false;
  }
  for (const std::filesystem::path& file : files) {
    const std::string relative = std::filesystem::relative(file, srcDir).generic_string();
    const std::string packagePath = destPrefix.empty() ? relative : destPrefix + "/" + relative;
    if (!addFile(acc, file, packagePath, kind, error)) return false;
  }
  return true;
}

std::filesystem::path findRepoRoot(const std::filesystem::path& start) {
  std::filesystem::path dir = std::filesystem::absolute(start);
  for (usize hop = 0U; hop < 12U && !dir.empty(); ++hop) {
    if (std::filesystem::exists(dir / "Engine") && std::filesystem::exists(dir / "CMakeLists.txt")) return dir;
    if (!dir.has_parent_path() || dir.parent_path() == dir) break;
    dir = dir.parent_path();
  }
  return {};
}

}  // namespace

const std::vector<FrontendInfo>& frontendTable() {
  // The honest answer to "which languages work", in data the CLI prints and
  // the tests walk, so a row cannot claim more than the code does.
  static const std::vector<FrontendInfo> table = {
      {"cxx", FrontendState::Implemented,
       "every `source =` is compiled and linked by the detected toolchain, and the payload's first bytes must be a "
       "real PE/ELF/Mach-O image for the declared target or the build stops",
       "nothing — this is the pipeline that runs today"},
      {"kgl", FrontendState::Partial,
       "the KGL manifest is read by Engine/KGL's own parser (no second reader here); its world and every model, "
       "texture and clip it references are validated before anything is written, and all of it is packaged under its "
       "repo-relative path; the native half is the `source =` host that boots the engine",
       "an ahead-of-time path for KGL programs. Today a KGL program runs on LogicRuntime, so a KNG built this way "
       "carries native engine code and interpreted game logic — which is exactly what the runtime records in its "
       "notes, because 'KGL compiled to machine code' would be the rename-the-extension trick this format exists to "
       "refuse"},
      {"csharp", FrontendState::Refused,
       "nothing: `kimia build` stops with this row's `needs` text rather than emit a package",
       "a real NativeAOT toolchain (`dotnet publish /p:PublishAot`) plus a bridge from KIMIA's engine calls to the "
       "AOT runtime. There is no dotnet on this box, so a frontend here would be a wrapper with a new name — the one "
       "thing the brief rules out"},
  };
  return table;
}

const char* frontendStateName(FrontendState state) {
  switch (state) {
    case FrontendState::Implemented: return "implemented";
    case FrontendState::Partial: return "partial";
    case FrontendState::Refused: return "not implemented";
  }
  return "?";
}

const FrontendInfo* frontendFor(const std::string& language) {
  for (const FrontendInfo& info : frontendTable()) {
    if (language == info.language) return &info;
  }
  return nullptr;
}

bool findToolchain(const std::string& prefer, Target target, bool needCross, bool preferHostAbi, Toolchain& out,
                   std::string& reason) {
  std::string last;
  // Two passes only when a recipe links prebuilt archives: the host compilers
  // first (their standard library is the one those archives were built with),
  // zig afterwards (still reachable, and the only choice when the target is not
  // this machine). Mixing zig's libc++ with libstdc++ archives is a link error
  // about `std::__1` versus `std::__cxx11`, and a recipe cannot do anything
  // about that — so the probe orders itself instead of hoping.
  for (int pass = 0; pass < 2; ++pass) {
    if (pass == 1 && (!preferHostAbi || !prefer.empty())) break;
    for (const Candidate& candidate : candidates()) {
      if (!prefer.empty() && prefer != candidate.name) continue;
      const bool hostSide = std::string(candidate.name) != "zig";
      if (preferHostAbi && pass == 0 && !hostSide) continue;
      if (preferHostAbi && pass == 1 && hostSide) continue;
      Toolchain found;
      if (!toolchainPresent(candidate, found)) {
        last = std::string(candidate.name) + " is not on PATH";
        continue;
      }
      if (needCross && !found.crossCapable) {
        last = found.name + " cannot build " + std::string(targetName(target)) +
               " from this host (it has no sysroot "
               "for it); zig carries one";
        continue;
      }
      out = found;
      return true;
    }
  }
  reason = last.empty() ? "no C++ toolchain found — looked for zig, clang++, g++ and c++" : last;
  return false;
}

bool build(const BuildOptions& options, BuildReport& out, std::vector<Diagnostic>& diagnostics) {
  diagnostics.clear();
  out = BuildReport{};
  const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
  std::string runError;

  Recipe recipe;
  if (!loadRecipe(options.recipePath, recipe, diagnostics)) return false;

  const FrontendInfo* frontend = frontendFor(recipe.language);
  if (frontend == nullptr) {
    report(diagnostics, recipe.name, "language '" + recipe.language + "' has no frontend in this build");
    return false;
  }
  if (frontend->state == FrontendState::Refused) {
    report(diagnostics, recipe.name,
           std::string(frontend->language) + " frontend is not implemented: " + frontend->needs);
    return false;
  }

  // A typo in the recipe is cheaper to report than a toolchain probe, and on a
  // phone the probe is a second of waiting for nothing.
  for (const std::string& source : recipe.sources) {
    const std::filesystem::path resolved = (recipe.root / source).lexically_normal();
    if (!std::filesystem::exists(resolved)) {
      report(diagnostics, resolved.string(), "listed in the recipe, and it does not exist");
      return false;
    }
  }

  for (const std::string& archive : recipe.links) {
    const std::filesystem::path resolved = (recipe.root / archive).lexically_normal();
    if (!std::filesystem::exists(resolved)) {
      report(diagnostics, resolved.string(),
             "named by `link =`, and it does not exist — a prebuilt archive has to be built first (cmake --build)");
      return false;
    }
  }

  const std::string wanted = options.targetOverride.empty() ? recipe.target : options.targetOverride;
  Target target = hostTarget();
  if (!wanted.empty() && wanted != "auto" && !targetFromName(wanted, target)) {
    report(diagnostics, recipe.name, "unknown target '" + wanted + "' (kimia build --help lists them)");
    return false;
  }
  const TargetInfo* info = targetInfo(target);
  if (info == nullptr || info->container[0] == '\0') {
    report(diagnostics, recipe.name, "no buildable target was named, and this host is not a target KNG knows");
    return false;
  }
  out.target = target;
  out.targetNameText = info->name;

  const bool needCross = target != hostTarget();
  if (needCross && !info->crossViaZig) {
    std::ostringstream text;
    text << "the " << info->name << " target cannot be cross-built from here: " << info->triple
         << " needs a platform SDK or NDK sysroot this box does not have. Two real options: build on the device with "
            "the same recipe (`target = auto`), or ship linux-arm64 — a static musl ELF that runs on the same phone "
            "with nothing installed.";
    report(diagnostics, recipe.name, text.str());
    return false;
  }
  Toolchain toolchain;
  std::string reason;
  if (!findToolchain(options.toolchainOverride, target, needCross, !recipe.links.empty(), toolchain, reason)) {
    report(diagnostics, recipe.name, reason);
    return false;
  }
  out.toolchainName = toolchain.name;
  out.toolchainVersion = toolchain.version;

  const std::filesystem::path outPath = options.outPath.empty()
                                            ? recipe.root / (recipe.name + "-" + std::string(info->name) + ".kng")
                                            : std::filesystem::absolute(options.outPath);
  const std::filesystem::path workDir = options.workDir.empty()
                                            ? std::filesystem::path(outPath.string() + ".build")
                                            : std::filesystem::absolute(options.workDir);
  std::filesystem::create_directories(workDir);
  out.objectDir = workDir;
  out.packagePath = outPath.string();

  std::vector<std::string> common;
  common.push_back("-std=c++17");
  common.push_back("-O" + recipe.opt);
  common.push_back("-ffunction-sections");
  common.push_back("-fdata-sections");
  for (const std::string& flag : recipe.flags) common.push_back(flag);
  for (const std::string& include : recipe.includes) {
    common.push_back("-I");
    common.push_back((recipe.root / include).lexically_normal().string());
  }
  for (const std::string& define : recipe.defines) common.push_back("-D" + define);
  if (needCross) {
    // A gnu triple links glibc dynamically, which is the opposite of "install
    // nothing on the target", so a `static = yes` linux build asks zig for musl.
    std::string triple = info->triple;
    const std::string name = info->name;
    if (recipe.linkStatic && name.rfind("linux", 0) == 0 && triple.find("-gnu") != std::string::npos) {
      triple.replace(triple.find("-gnu"), 4U, "-musl");
    }
    common.push_back("-target");
    common.push_back(triple);
    if (recipe.linkStatic) common.push_back("-static");
  } else if (recipe.linkStatic) {
    common.push_back("-static");
  }
  if (recipe.lto) {
    if (!toolchain.llvmIr) {
      report(diagnostics, recipe.name, "lto = yes needs a clang-family toolchain, and this one is " + toolchain.name);
      return false;
    }
    common.push_back("-flto");
  }

  std::vector<std::string> objects;
  const std::chrono::steady_clock::time_point compileStart = std::chrono::steady_clock::now();
  for (usize i = 0U; i < recipe.sources.size(); ++i) {
    const std::filesystem::path source = (recipe.root / recipe.sources[i]).lexically_normal();
    const std::string stem = std::filesystem::path(recipe.sources[i]).stem().string();
    std::filesystem::path objectPath = workDir / ((stem.empty() ? "tu" + std::to_string(i) : stem) + ".o");
    while (std::find(objects.begin(), objects.end(), objectPath.string()) != objects.end()) {
      objectPath = workDir / (stem + "-" + std::to_string(i) + ".o");
    }
    std::vector<std::string> argv = toolchain.invoke;
    argv.insert(argv.end(), common.begin(), common.end());
    argv.push_back("-c");
    argv.push_back(source.string());
    argv.push_back("-o");
    argv.push_back(objectPath.string());
    out.steps.push_back(commandLine(argv));
    std::string output;
    int code = -1;
    if (!runCommand(argv, output, code, runError) || code != 0) {
      report(diagnostics, source.string(), "compile failed (exit " + std::to_string(code) + "):\n" + tailOf(output, 24U));
      return false;
    }
    objects.push_back(objectPath.string());
    out.translationUnits += 1U;

    if (recipe.emitIr) {
      if (!toolchain.llvmIr) {
        report(diagnostics, source.string(), "emit_ir = yes and " + toolchain.name + " cannot emit LLVM IR");
        return false;
      }
      std::vector<std::string> irArgv = toolchain.invoke;
      irArgv.insert(irArgv.end(), common.begin(), common.end());
      // `-S -emit-llvm` and no `-c`: the driver lets the last action flag win,
      // so passing both writes a bitcode *object* into a file named `.ll` — a
      // container of lies, which is the one thing this format exists to refuse.
      irArgv.push_back("-S");
      irArgv.push_back("-emit-llvm");
      irArgv.push_back(source.string());
      const std::filesystem::path irPath = workDir / (objectPath.stem().string() + ".ll");
      irArgv.push_back("-o");
      irArgv.push_back(irPath.string());
      out.steps.push_back(commandLine(irArgv));
      std::string irOutput;
      int irCode = -1;
      if (!runCommand(irArgv, irOutput, irCode, runError) || irCode != 0) {
        report(diagnostics, source.string(), "IR emission failed:\n" + tailOf(irOutput, 12U));
        return false;
      }
      // And the file has to be the thing its name promises. `-S -emit-llvm`
      // asks clang for textual IR; a driver that answers with bitcode anyway
      // would leave a `.ll` nobody can read, so the build says so and stops.
      std::ifstream irFile(irPath, std::ios::binary);
      char head[4] = {'0', '0', '0', '0'};
      if (irFile) irFile.read(head, 4);
      if (head[0] == 'B' && head[1] == 'C') {
        report(diagnostics, irPath.string(),
               "the toolchain answered with LLVM bitcode, not textual IR — refusing to call it a .ll file");
        return false;
      }
      if (std::filesystem::exists(irPath)) out.irFiles += 1U;
    }
  }
  out.compileSeconds = secondsSince(compileStart);

  const std::filesystem::path payloadPath = workDir / (recipe.name + (target == Target::WindowsX64 ? ".exe" : ""));
  std::vector<std::string> link = toolchain.invoke;
  link.insert(link.end(), common.begin(), common.end());
  for (const std::string& object : objects) link.push_back(object);
  if (!recipe.links.empty()) {
    // Static archives are order-sensitive on a single pass; a group makes the
    // order the linker's problem instead of the recipe's, which matters most on
    // a phone where a failed link is a minute of waiting for nothing.
    link.push_back("-Wl,--start-group");
    for (const std::string& archive : recipe.links) {
      link.push_back((recipe.root / archive).lexically_normal().string());
    }
    link.push_back("-Wl,--end-group");
  }
  link.push_back("-o");
  link.push_back(payloadPath.string());
  link.push_back("-Wl,--gc-sections");  // dead code first: the payload is what ships
  if (recipe.strip) link.push_back(toolchain.usesLld ? "-Wl,--strip-all" : "-Wl,-s");
  out.steps.push_back(commandLine(link));
  const std::chrono::steady_clock::time_point linkStart = std::chrono::steady_clock::now();
  std::string linkOutput;
  int linkCode = -1;
  if (!runCommand(link, linkOutput, linkCode, runError) || linkCode != 0) {
    std::string hint;
    if (!recipe.links.empty()) {
      // The single most likely cause, stated once, because the linker's own
      // message is a mangled symbol and nobody reads `__1` as "wrong standard
      // library" at midnight on a phone.
      hint = "\n   this recipe links prebuilt archives: they were built by the host compiler, so build with"
             " `--toolchain c++` (or whichever of g++/clang++ produced them) — a payload built by a different"
             " standard library cannot link them";
    }
    report(diagnostics, recipe.name,
           "link failed (exit " + std::to_string(linkCode) + "):\n" + tailOf(linkOutput, 24U) + hint);
    return false;
  }
  out.linkSeconds = secondsSince(linkStart);

  std::vector<u8> payload;
  if (!readFileBytes(payloadPath, payload, runError)) {
    report(diagnostics, recipe.name, runError);
    return false;
  }
  std::string magicReason;
  if (!payloadMatchesTarget(payload, target, magicReason)) {
    report(diagnostics, payloadPath.string(), magicReason);
    return false;
  }
  out.payloadBytes = static_cast<u64>(payload.size());

  Package package;
  package.target = target;
  package.gameId = recipe.name;
  package.title = recipe.title;
  package.toolchain = toolchain.name + " — " + toolchain.version;

  Collected acc;
  acc.add(std::filesystem::path(payloadPath).filename().string(), FileKind::Payload, std::vector<u8>(payload));
  for (const std::string& mapping : recipe.assets) {
    std::filesystem::path src;
    std::string dest;
    if (!parseMapping(mapping, src, dest, runError)) {
      report(diagnostics, recipe.name, "asset '" + mapping + "': " + runError);
      return false;
    }
    if (!collectTree(acc, (recipe.root / src).lexically_normal(), dest, FileKind::Asset, runError)) {
      report(diagnostics, recipe.name, "asset '" + mapping + "': " + runError);
      return false;
    }
  }
  for (const std::string& mapping : recipe.shaders) {
    std::filesystem::path src;
    std::string dest;
    if (!parseMapping(mapping, src, dest, runError)) {
      report(diagnostics, recipe.name, "shader '" + mapping + "': " + runError);
      return false;
    }
    if (!collectTree(acc, (recipe.root / src).lexically_normal(), dest, FileKind::Shader, runError)) {
      report(diagnostics, recipe.name, "shader '" + mapping + "': " + runError);
      return false;
    }
  }

  // The KGL manifest is not reparsed here — Engine/KGL's reader is called, and
  // a project that does not validate does not get packaged at all.
  if (!recipe.project.empty()) {
    const std::filesystem::path manifest = (recipe.root / recipe.project).lexically_normal();
    const std::filesystem::path repoRoot = findRepoRoot(manifest.parent_path());
    if (repoRoot.empty()) {
      report(diagnostics, manifest.string(), "cannot find the repo root to validate this manifest against");
      return false;
    }
    kimia::kgl::GameProject project;
    std::vector<Diagnostic> kglDiagnostics;
    usize checked = 0U;
    if (!kimia::kgl::loadProject(manifest, repoRoot, project, kglDiagnostics, &checked)) {
      diagnostics.insert(diagnostics.end(), kglDiagnostics.begin(), kglDiagnostics.end());
      report(diagnostics, manifest.string(), "the KGL project did not validate, so nothing was packaged");
      return false;
    }
    package.gameId = project.id;
    if (!project.title.empty()) package.title = project.title;
    package.notes.emplace_back("kgl_manifest", recipe.project);
    package.notes.emplace_back("kgl_world", project.world);
    package.notes.emplace_back("kgl_assets_checked", std::to_string(checked));
    package.notes.emplace_back("kgl_execution", "LogicRuntime (interpreted) — no AOT path for KGL exists yet");
    for (const std::string& file : {recipe.project, project.world}) {
      if (!addFile(acc, (repoRoot / file).lexically_normal(), file, FileKind::Program, runError)) {
        report(diagnostics, recipe.name, runError);
        return false;
      }

    }
  }

  package.notes.emplace_back("engine_version", KIMIA_ENGINE_VERSION);
  package.notes.emplace_back("opt", "O" + recipe.opt);
  package.notes.emplace_back("lto", recipe.lto ? "yes" : "no");
  package.notes.emplace_back("static_link", recipe.linkStatic ? "yes" : "no");
  package.notes.emplace_back("stripped", recipe.strip ? "yes" : "no");
  package.notes.emplace_back("cross", needCross ? "yes" : "no");
  if (!recipe.flags.empty()) {
    std::string joined;
    for (const std::string& flag : recipe.flags) {
      if (!joined.empty()) joined += " ";
      joined += flag;
    }
    package.notes.emplace_back("flags", joined);
  }
  if (out.irFiles > 0U) {
    package.notes.emplace_back("ir_files", std::to_string(out.irFiles));
    package.notes.emplace_back("ir_dir", workDir.string());
  }
  for (usize i = 0U; i < acc.paths.size(); ++i) {
    PackageEntry entry;
    entry.path = acc.paths[i];
    entry.kind = acc.kinds[i];
    package.entries.push_back(entry);
  }
  out.assetCount = 0U;
  out.shaderCount = 0U;
  for (const FileKind kind : acc.kinds) {
    if (kind == FileKind::Asset) out.assetCount += 1U;
    if (kind == FileKind::Shader) out.shaderCount += 1U;
  }
  out.dedupedFiles = acc.deduped;
  out.assetBytes = acc.contentBytes;

  std::string packError;
  if (!packFile(outPath, package, acc.blobs, acc.blobIndex, packError)) {
    report(diagnostics, outPath.string(), packError);
    return false;
  }
  std::vector<std::string> problems;
  if (!verifyPackage(outPath, payload, problems)) {
    for (const std::string& problem : problems) report(diagnostics, outPath.string(), "verification: " + problem);
    return false;
  }
  out.packageBytes = fileSizeOf(outPath);
  out.totalSeconds = secondsSince(started);
  if (!options.keepGoing) {
    for (const std::string& object : objects) std::filesystem::remove(object);
  }

  if (options.runAfter) {
    runtime::RunOptions runOptions;
    runOptions.package = outPath;
    runOptions.workDir = std::filesystem::path(outPath.string() + ".run");
    runOptions.args = options.runArgs;
    runtime::RunResult result;
    std::string runFailure;
    if (!runtime::run(runOptions, result, runFailure)) {
      report(diagnostics, outPath.string(), runFailure);
      return false;
    }
    out.runExitCode = result.exitCode;
    if (result.exitCode != 0) {
      report(diagnostics, outPath.string(), "the game exited with " + std::to_string(result.exitCode) +
                                                " — the package verified, so that answer is the game's, not a build failure");
      return false;
    }
  }
  return true;
}

}  // namespace kimia::kng
