#pragma once

#include <kimia/KngRecipe.h>

#include <filesystem>
#include <string>
#include <vector>

namespace kimia::kng {

// The pipeline: recipe → (frontend → compile → link) → payload + assets →
// verified `.kng`, and optionally run it.
//
// This file is the only place in KNG that knows a compiler exists. It shells
// out; it does not embed a toolchain, and it does not pretend a language is
// supported because a row in a table says so — every frontend below either
// produces machine code that passes `payloadMatchesTarget` or returns a
// diagnostic that says what is missing.

enum class FrontendState {
  Implemented,  // produces a payload today
  Partial,       // some of the job is real, the rest is named in `needs`
  Refused,       // the pipeline stops with a reason; nothing is faked
};

struct FrontendInfo {
  const char* language;
  FrontendState state;
  const char* how;    // what actually happens on a build
  const char* needs;  // what must exist before the state above can change
};

// The table the CLI prints and the tests walk. It is documentation only in the
// sense that a human reads it: `build` consults it before touching a compiler,
// so a row cannot claim more than the code does without a test noticing.
const std::vector<FrontendInfo>& frontendTable();
const FrontendInfo* frontendFor(const std::string& language);
const char* frontendStateName(FrontendState state);

struct Toolchain {
  std::string name;                 // "zig", "clang++", "g++"
  std::string version;              // first line of `--version`, trimmed
  std::vector<std::string> invoke;  // command prefix, e.g. {"zig","c++"}
  bool crossCapable = false;        // can emit for a target that is not this host
  bool llvmIr = false;              // -emit-llvm works
  bool usesLld = false;             // -Wl,--gc-sections / --strip-all are understood
};

// What is on this machine. `prefer` may name "zig", "clang++", "g++" or "c++";
// empty means "whatever can do the job, best first". `needCross` is set from the
// requested target, and a toolchain that cannot cross is refused with the exact
// reason (that is the message that tells a linux-only box to build on the phone).
// `preferHostAbi` puts the host's own compilers ahead of zig: a recipe that
// links prebuilt archives needs the compiler whose standard library those
// archives carry, and that is `c++`/`g++`/`clang++`, not zig's bundled libc++.
bool findToolchain(const std::string& prefer, Target target, bool needCross, bool preferHostAbi, Toolchain& out,
                   std::string& reason);

struct BuildOptions {
  std::filesystem::path recipePath;
  std::filesystem::path outPath;      // empty → <recipeDir>/<name>-<target>.kng
  std::string targetOverride;         // --target wins over the recipe
  std::string toolchainOverride;      // --toolchain
  std::filesystem::path workDir;      // objects and IR land here
  bool runAfter = false;              // --run
  std::vector<std::string> runArgs;   // passed to the game by --run
  bool verbose = false;
  bool keepGoing = false;             // --keep-going: leave objects for a second look
};

struct BuildReport {
  Target target = Target::Unknown;
  std::string targetNameText;
  std::string toolchainName;
  std::string toolchainVersion;
  std::string packagePath;
  std::filesystem::path objectDir;
  u64 payloadBytes = 0U;
  u64 packageBytes = 0U;
  u64 assetBytes = 0U;
  u32 assetCount = 0U;
  u32 shaderCount = 0U;
  u32 irFiles = 0U;
  u32 dedupedFiles = 0U;
  u32 translationUnits = 0U;
  f64 compileSeconds = 0.0;
  f64 linkSeconds = 0.0;
  f64 totalSeconds = 0.0;
  int runExitCode = -1;
  std::vector<std::string> steps;  // the commands, verbatim — a phone run must be reproducible
};

// Runs the whole thing. `diagnostics` carries every reason for a refusal, in
// the same shape KGL uses, so the CLI and the tests read one format.
bool build(const BuildOptions& options, BuildReport& report, std::vector<Diagnostic>& diagnostics);

}  // namespace kimia::kng
