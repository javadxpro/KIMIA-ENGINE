// Tools/src/kimia.cpp — the umbrella command: `kimia build --format kng`.
//
// Until now every tool in this repo was its own binary (kimia_kgl, kimia_kwg,
// KTests, kimia_world…). The brief asks for `kimia build --format kng
// --target windows-x64`, so this is the front door: it dispatches, and the
// work itself lives in Engine/KNG so the tests and `kimia_kng` reach the same
// code. No logic lives here.
#include <kimia/KngFormat.h>
#include <kimia/KngPipeline.h>
#include <kimia/KngRecipe.h>
#include <kimia/KngRuntime.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace {

using kimia::kng::BuildOptions;
using kimia::kng::BuildReport;
using kimia::kng::Diagnostic;
using kimia::kng::frontendTable;
using kimia::usize;

void usage() {
  std::cout
      << "kimia — the KIMIA build front door\n"
      << "\n"
      << "  kimia build --format kng [--target T] [--project R.kngproj] [--out F] [--run]\n"
      << "                    [--toolchain zig|clang++|g++|c++] [--keep-going] [--verbose]\n"
      << "  kimia inspect <package.kng>\n"
      << "  kimia verify  <package.kng>\n"
      << "  kimia run     <package.kng> [--dir WORK] [-- args to the game]\n"
      << "  kimia targets\n"
      << "  kimia frontends\n"
      << "\n"
      << "Targets: ";
  for (const kimia::kng::TargetInfo& info : kimia::kng::targetTable()) {
    if (info.target == kimia::kng::Target::Unknown) continue;
    std::cout << info.name << (info.crossViaZig ? " (cross from linux)" : " (on-device)") << "  ";
  }
  std::cout << "\n\nA KNG package is a native executable plus the assets it opens, in one file.\n"
            << "It is not a language: KGL is Documentation/KGL/Spec.md, and the web profile\n"
            << "is Documentation/KWG.md. Documentation/KNG.md is this format's own spec.\n";
}

int fail(const std::vector<Diagnostic>& diagnostics, const std::string& fallback) {
  if (diagnostics.empty()) {
    std::cerr << "XX " << fallback << "\n";
    return 1;
  }
  for (const Diagnostic& diagnostic : diagnostics) {
    std::cerr << "XX ";
    if (!diagnostic.source.empty()) {
      std::cerr << diagnostic.source;
      if (diagnostic.line != 0U) std::cerr << ':' << diagnostic.line << ':' << diagnostic.column;
      std::cerr << ": ";
    }
    std::cerr << diagnostic.message << "\n";
  }
  return 1;
}

// `kimia build --format kng` with no --project: if this directory holds
// exactly one recipe, that is obviously the one meant, and asking for a flag
// the answer to which is already on disk is how a tool trains a user to type
// noise on a phone keyboard.
std::string findRecipeHere(std::string& error) {
  std::vector<std::string> found;
  for (const auto& item : std::filesystem::directory_iterator(std::filesystem::current_path())) {
    if (item.is_regular_file() && item.path().extension() == ".kngproj") found.push_back(item.path().filename().string());
  }
  std::sort(found.begin(), found.end());
  if (found.size() == 1U) return found[0];
  if (found.empty()) {
    error = "no .kngproj here — pass --project PATH";
    return {};
  }
  error = "this directory holds " + std::to_string(found.size()) + " recipes (";
  for (usize i = 0U; i < found.size(); ++i) {
    if (i != 0U) error += ", ";
    error += found[i];
  }
  error += ") — pass --project one of them";
  return {};
}

std::string humanBytes(kimia::u64 bytes) {
  char buffer[48];
  if (bytes >= 1024ULL * 1024ULL) {
    std::snprintf(buffer, sizeof(buffer), "%.2f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
  } else if (bytes >= 1024ULL) {
    std::snprintf(buffer, sizeof(buffer), "%.1f KiB", static_cast<double>(bytes) / 1024.0);
  } else {
    std::snprintf(buffer, sizeof(buffer), "%llu B", static_cast<unsigned long long>(bytes));
  }
  return buffer;
}

int commandBuild(int argc, char** argv) {
  BuildOptions options;
  std::string format = "kng";
  std::string project;
  // main() hands us the arguments after `build`: argv[0] is already the first
  // flag, and argc counts only what follows the command word. Getting either of
  // those off by one reads past the terminating null of argv.
  for (int i = 0; i < argc; ++i) {
    const std::string arg = argv[i];
    const auto take = [&](std::string& dest) -> bool {
      if (i + 1 >= argc) return false;
      dest = argv[++i];
      return true;
    };
    if (arg == "--format") {
      if (!take(format)) return fail({}, "--format needs a value");
    } else if (arg == "--target") {
      if (!take(options.targetOverride)) return fail({}, "--target needs a value");
    } else if (arg == "--project") {
      if (!take(project)) return fail({}, "--project needs a value");
    } else if (arg == "--out") {
      std::string outText;
      if (!take(outText)) return fail({}, "--out needs a value");
      options.outPath = outText;
    } else if (arg == "--toolchain") {
      if (!take(options.toolchainOverride)) return fail({}, "--toolchain needs a value");
    } else if (arg == "--run") {
      options.runAfter = true;
    } else if (arg == "--keep-going") {
      options.keepGoing = true;
    } else if (arg == "--verbose") {
      options.verbose = true;
    } else if (arg == "--" ) {
      for (++i; i < argc; ++i) options.runArgs.push_back(argv[i]);
      break;
    } else {
      std::cerr << "XX unknown argument: " << arg << "\n";
      usage();
      return 2;
    }
  }
  if (format != "kng") {
    std::cerr << "XX --format " << format
              << " does not exist. KNG is the only package format; a second one would need its own magic, its own\n"
                 "   runtime and its own tests, which is a decision (Documentation/KNG.md), not a flag.\n";
    return 2;
  }
  if (project.empty()) {
    std::string error;
    project = findRecipeHere(error);
    if (project.empty()) return fail({}, error);
  }
  options.recipePath = std::filesystem::path(project);

  std::cout << "==> building " << project << " for "
            << (options.targetOverride.empty() ? "auto" : options.targetOverride) << " as KNG\n";
  BuildReport report;
  std::vector<Diagnostic> diagnostics;
  if (!kimia::kng::build(options, report, diagnostics)) return fail(diagnostics, "the build stopped");

  std::cout << " ok  " << report.packagePath << "\n";
  std::cout << "      target     " << report.targetNameText << "\n";
  std::cout << "      toolchain  " << report.toolchainName;
  if (!report.toolchainVersion.empty()) std::cout << " (" << report.toolchainVersion << ")";
  std::cout << "\n";
  std::cout << "      payload    " << humanBytes(report.payloadBytes) << "  (" << report.translationUnits
            << " translation units)\n";
  std::cout << "      assets     " << report.assetCount << " file(s), " << report.shaderCount << " shader(s), "
            << humanBytes(report.assetBytes) << " stored";
  if (report.dedupedFiles != 0U) std::cout << ", " << report.dedupedFiles << " deduplicated";
  std::cout << "\n";
  std::cout << "      package    " << humanBytes(report.packageBytes) << "\n";
  char timing[96];
  std::snprintf(timing, sizeof(timing), "compile %.2fs, link %.2fs, total %.2fs", report.compileSeconds,
                report.linkSeconds, report.totalSeconds);
  std::cout << "      time       " << timing << "\n";
  if (report.irFiles != 0U) std::cout << "      IR         " << report.irFiles << " .ll file(s) in " << report.objectDir.string() << "\n";
  if (options.runAfter) {
    std::cout << " ok  ran the payload: exit " << report.runExitCode << " (the game printed above)\n";
  }
  if (options.verbose) {
    std::cout << "      commands\n";
    for (const std::string& step : report.steps) std::cout << "        " << step << "\n";
  }
  return 0;
}

int commandInspectLike(int argc, char** argv, bool runIt) {
  if (argc < 1) {
    std::cerr << "XX " << (runIt ? "kimia run <package.kng>" : "kimia inspect <package.kng>") << "\n";
    return 2;
  }
  const std::filesystem::path path = argv[0];
  if (!runIt) {
    kimia::kng::runtime::Report report;
    std::vector<std::string> problems;
    if (!kimia::kng::runtime::inspect(path, report, problems)) {
      for (const std::string& problem : problems) std::cerr << "XX " << problem << "\n";
      return 1;
    }
    std::cout << "KNG package " << path.string() << "  (" << humanBytes(report.layout.fileSize) << ")\n";
    for (const std::string& line : report.lines) std::cout << line << "\n";
    std::cout << " ok  every checksum matches and the payload is a native image for its target\n";
    return 0;
  }
  kimia::kng::runtime::RunOptions options;
  options.package = path;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--dir" && i + 1 < argc) {
      options.workDir = argv[++i];
    } else if (arg == "--fresh") {
      options.fresh = true;
    } else if (arg == "--dry-run") {
      options.dryRun = true;
    } else if (arg == "--") {
      for (++i; i < argc; ++i) options.args.push_back(argv[i]);
      break;
    } else {
      options.args.push_back(arg);
    }
  }
  kimia::kng::runtime::RunResult result;
  std::string error;
  if (!kimia::kng::runtime::run(options, result, error)) {
    std::cerr << "XX " << error << "\n";
    return 1;
  }
  if (options.dryRun) {
    std::cout << "would run: " << result.launchLine << "\n";
    std::cout << "  in " << result.root.string() << "  (" << result.extracted << " file(s) already extracted)\n";
    return 0;
  }
  std::cout << "  [" << result.extracted << " file(s) extracted to " << result.root.string() << ", payload exit "
            << result.exitCode << "]\n";
  return result.exitCode == 0 ? 0 : 1;
}

void printFrontends() {
  std::cout << "KNG language frontends — what a build actually does today:\n\n";
  for (const kimia::kng::FrontendInfo& info : frontendTable()) {
    std::cout << "  " << info.language << "\n";
    std::cout << "    state  " << kimia::kng::frontendStateName(info.state) << "\n";
    std::cout << "    how    " << info.how << "\n";
    std::cout << "    needs  " << info.needs << "\n\n";
  }
  std::cout << "A frontend that is not implemented stops the build with this text. KNG does not\n"
               "emit a package whose payload is not native machine code for the target it names.\n";
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    usage();
    return 2;
  }
  const std::string command = argv[1];
  if (command == "--help" || command == "-h" || command == "help") {
    usage();
    return 0;
  }
  if (command == "build") return commandBuild(argc - 2, argv + 2);
  if (command == "inspect") return commandInspectLike(argc - 2, argv + 2, false);
  if (command == "verify") return commandInspectLike(argc - 2, argv + 2, false);
  if (command == "run") return commandInspectLike(argc - 2, argv + 2, true);
  if (command == "frontends") {
    printFrontends();
    return 0;
  }
  if (command == "targets") {
    for (const kimia::kng::TargetInfo& info : kimia::kng::targetTable()) {
      if (info.target == kimia::kng::Target::Unknown) continue;
      std::cout << "  " << info.name << "\n    triple " << info.triple << "\n    payload  " << info.container
                << (info.crossViaZig ? "\n    cross    yes, with zig alone" : "\n    cross    no — build on the device")
                << "\n\n";
    }
    std::cout << "This host is " << kimia::kng::targetName(kimia::kng::hostTarget()) << "\n";
    return 0;
  }
  std::cerr << "XX unknown command: " << command << "\n";
  usage();
  return 2;
}
