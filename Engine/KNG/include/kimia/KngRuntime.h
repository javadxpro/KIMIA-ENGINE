#pragma once

#include <kimia/KngFormat.h>

#include <filesystem>
#include <string>
#include <vector>

namespace kimia::kng::runtime {

// The KNG runtime: verify a package, lay it down in a directory, and run the
// payload it carries. This is the whole "no compiler, no project, no loose
// files on the device" story, and it is deliberately the smallest part of KNG:
// it knows the container and nothing about games.
//
// `kimia_kng` (Tools/kimia_kng on Termux, kimia_kng.exe on Windows) is built
// from these functions, and `kimia inspect|verify|run` calls the same code, so
// there is one implementation of "what a valid package is" in the tree.

struct Report {
  Package package;
  Layout layout;
  std::vector<std::string> lines;  // human-readable listing, one per entry
  bool ok = false;
  u64 totalBytes = 0U;
};

// Read + check every checksum + check the payload's image for its target.
// `problems` stays empty on a healthy package.
bool inspect(const std::filesystem::path& path, Report& out, std::vector<std::string>& problems);

struct ExtractOptions {
  std::filesystem::path package;
  std::filesystem::path dest;
  bool skipSameSize = true;  // a package is immutable, so size is enough to skip re-writing
  bool onlyPayload = false;  // `--payload-only` for a device that already has its assets
};

// Writes every entry under `dest`, refusing any path that escapes it. Returns
// the files actually written (skipped ones are counted in `skipped`).
bool extract(const ExtractOptions& options, std::vector<std::string>& written, usize& skipped, std::string& error);

struct RunOptions {
  std::filesystem::path package;
  std::filesystem::path workDir;  // extract here first (defaults to <package>.run/, the name `kimia build --run` uses)
  std::vector<std::string> args;  // passed to the game
  bool dryRun = false;            // print the launch instead of running it
  bool fresh = false;             // rewrite files even if they look current
};

struct RunResult {
  std::filesystem::path payloadPath;
  std::filesystem::path root;
  std::string launchLine;
  u32 extracted = 0U;
  int exitCode = -127;
  bool ran = false;
};

// Extract, then exec the payload with `KNG_ROOT` and `KNG_PACKAGE` in its
// environment, so the game finds its own assets by the same relative paths the
// recipe used. Exit code is the payload's; a signal becomes 128 + number, the
// shell convention, because a KNG that died in a launcher script must still
// look like a program that died.
bool run(const RunOptions& options, RunResult& out, std::string& error);

}  // namespace kimia::kng::runtime
