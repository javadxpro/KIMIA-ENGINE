// Engine/KNG/src/KngRuntimeMain.cpp — the KNG runtime.
//
// This is the only program a device needs to run a `.kng`: it checks the
// package, lays the payload and its assets down, and starts the game. It links
// `kimia_kng_format` and nothing else — no KGL, no compiler, no engine — so a
// static build of it is a few hundred kilobytes and needs nothing installed.
//
//   kimia_kng verify  <package.kng>
//   kimia_kng inspect <package.kng>
//   kimia_kng extract <package.kng> [destDir] [--payload-only] [--fresh]
//   kimia_kng run     <package.kng> [--dir D] [--fresh] [--dry-run] [-- args]
//
// `kimia inspect|verify|run` calls the same three functions, so "what is a
// valid package" is decided in exactly one place.
#include <kimia/KngRuntime.h>

#include <cstdio>
#include <iostream>
#include <string>
#include <vector>

namespace {

using kimia::kng::FileKind;
using kimia::usize;

int usage() {
  std::cout << "kimia_kng — the KNG runtime\n"
            << "\n"
            << "  verify  <package.kng>                    check every checksum and the payload's image\n"
            << "  inspect <package.kng>                    the same, with the index listed\n"
            << "  extract <package.kng> [dir]              lay it down: --payload-only, --fresh\n"
            << "                                             (dir also as `-d DIR`; default <package>.run)\n"
            << "  run     <package.kng> [--dir D] [--fresh] [--dry-run] [-- game args]\n"
            << "                                             extract, then start the payload\n"
            << "\n"
            << "A package whose verification fails is never run, and a failure is printed as one\n"
            << "line per problem, because a phone has no scrollback for a stack trace.\n";
  return 2;
}

std::string bytes(kimia::u64 value) {
  char buffer[48];
  if (value >= 1024ULL * 1024ULL) {
    std::snprintf(buffer, sizeof(buffer), "%.2f MB", static_cast<double>(value) / (1024.0 * 1024.0));
  } else if (value >= 1024ULL) {
    std::snprintf(buffer, sizeof(buffer), "%.1f KiB", static_cast<double>(value) / 1024.0);
  } else {
    std::snprintf(buffer, sizeof(buffer), "%llu B", static_cast<unsigned long long>(value));
  }
  return buffer;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) return usage();
  const std::string command = argv[1];
  const std::filesystem::path path = argv[2];

  if (command == "inspect" || command == "verify") {
    kimia::kng::runtime::Report report;
    std::vector<std::string> problems;
    const bool ok = kimia::kng::runtime::inspect(path, report, problems);
    if (command == "inspect") {
      for (const std::string& line : report.lines) std::cout << line << "\n";
    }
    if (!ok) {
      for (const std::string& problem : problems) std::cerr << "XX " << problem << "\n";
      return 1;
    }
    std::cout << " ok  " << path.string() << " — " << report.package.entries.size() << " entries, "
              << bytes(report.totalBytes) << " stored, payload is a native image for "
              << kimia::kng::targetName(report.package.target) << "\n";
    return 0;
  }

  if (command == "extract") {
    kimia::kng::runtime::ExtractOptions options;
    options.package = path;
    // One loop for every argument after the package, and an option is never
    // mistaken for the directory: `extract pkg -d DIR` used to unpack into a
    // folder literally named "-d", which is the kind of thing a container
    // format is supposed to make impossible.
    bool destGiven = false;
    const auto setDest = [&](const std::string& value) -> bool {
      // Two destinations is a typo, not a merge: picking one silently is how a
      // script ends up shipping a half-filled directory.
      if (destGiven) {
        std::cerr << "XX two destination directories: " << options.dest.string() << " and " << value << "\n";
        return false;
      }
      options.dest = value;
      destGiven = true;
      return true;
    };
    for (int i = 3; i < argc; ++i) {
      const std::string arg = argv[i];
      if (arg == "-d" || arg == "--dir") {
        if (i + 1 >= argc) {
          std::cerr << "XX " << arg << " needs a directory\n";
          return 2;
        }
        if (!setDest(argv[++i])) return 2;
      } else if (arg == "--payload-only") {
        options.onlyPayload = true;
      } else if (arg == "--all") {
        options.onlyPayload = false;
      } else if (arg == "--fresh") {
        options.skipSameSize = false;
      } else if (!arg.empty() && arg[0] == '-') {
        std::cerr << "XX unknown option: " << arg << "\n";
        return usage();
      } else if (!setDest(arg)) {
        return 2;
      }
    }
    if (!destGiven) options.dest = path.parent_path() / (path.stem().string() + ".run");
    std::vector<std::string> written;
    usize skipped = 0U;
    std::string error;
    if (!kimia::kng::runtime::extract(options, written, skipped, error)) {
      std::cerr << "XX " << error << "\n";
      return 1;
    }
    std::cout << " ok  " << options.dest.string() << " — " << written.size() << " file(s) written, " << skipped
              << " already current\n";
    return 0;
  }

  if (command == "run") {
    kimia::kng::runtime::RunOptions options;
    options.package = path;
    bool dryRun = false;
    for (int i = 3; i < argc; ++i) {
      const std::string arg = argv[i];
      if (arg == "--dir" && i + 1 < argc) {
        options.workDir = argv[++i];
      } else if (arg == "--fresh") {
        options.fresh = true;
      } else if (arg == "--dry-run") {
        dryRun = true;
      } else if (arg == "--") {
        for (++i; i < argc; ++i) options.args.push_back(argv[i]);
        break;
      } else {
        options.args.push_back(arg);
      }
    }
    options.dryRun = dryRun;
    kimia::kng::runtime::RunResult result;
    std::string error;
    if (!kimia::kng::runtime::run(options, result, error)) {
      std::cerr << "XX " << error << "\n";
      return 1;
    }
    if (dryRun) {
      std::cout << "would run " << result.launchLine << " in " << result.root.string() << "\n";
      return 0;
    }
    return result.exitCode == 0 ? 0 : result.exitCode;
  }

  std::cerr << "XX unknown command: " << command << "\n";
  return usage();
}
