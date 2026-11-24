#include <kimia/KngRuntime.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <system_error>

#ifndef _WIN32
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#else
#include <process.h>
#endif

namespace kimia::kng::runtime {
namespace {

u64 fileSizeOf(const std::filesystem::path& path) {
  std::error_code code;
  if (!std::filesystem::exists(path, code) || code) return 0U;
  const auto size = std::filesystem::file_size(path, code);
  return code ? 0U : static_cast<u64>(size);
}

std::string quoteForLine(const std::string& text) {
  if (text.find_first_of(" \t\"\\") == std::string::npos && !text.empty()) return text;
  std::string out = "\"";
  for (const char c : text) {
    if (c == '"' || c == '\\') out += '\\';
    out += c;
  }
  out += '"';
  return out;
}

// The one rule that makes `extract` safe to point at a directory that already
// has things in it: an entry may land inside `dest` and nowhere else. The
// format already refuses `..` when it is written, but a package is a file
// anyone can edit, so the reader checks again.
bool insideDest(const std::filesystem::path& dest, const std::filesystem::path& target, std::string& error) {
  const std::filesystem::path relative = std::filesystem::weakly_canonical(target).lexically_relative(
      std::filesystem::weakly_canonical(dest));
  const std::string text = relative.generic_string();
  if (relative.empty() || text.rfind("..", 0) == 0 || text.empty() || relative.is_absolute()) {
    error = "refusing to write '" + target.string() + "' — it resolves outside the extraction directory";
    return false;
  }
  return true;
}

bool markExecutable(const std::filesystem::path& path, std::string& error) {
#ifndef _WIN32
  // A package carries the mode as well as the bytes: an extracted ELF that is
  // not +x is an extraction bug, not something the user should meet.
  if (::chmod(path.c_str(), 0755) != 0) {
    error = "chmod 0755 failed for " + path.string();
    return false;
  }
#else
  (void)path;
  (void)error;  // Windows decides by extension; there is nothing to set.
#endif
  return true;
}

}  // namespace

bool inspect(const std::filesystem::path& path, Report& out, std::vector<std::string>& problems) {
  problems.clear();
  out = Report{};
  std::string error;
  if (!readHeader(path, out.package, out.layout, error)) {
    problems.push_back(error);
  } else {
    out.lines.push_back(std::string("target    ") + targetName(out.package.target));
    out.lines.push_back(std::string("game      ") + out.package.gameId + (out.package.title.empty() ? "" : " — " + out.package.title));
    out.lines.push_back(std::string("toolchain ") + out.package.toolchain);
    out.lines.push_back(std::string("payload   ") + std::to_string(out.layout.blobSize) + " B in the blob region, " +
                        std::to_string(out.package.entries.size()) + " entries");
    for (const auto& note : out.package.notes) {
      out.lines.push_back("note      " + note.first + " = " + note.second);
    }
    usize payloadCount = 0U;
    for (const PackageEntry& entry : out.package.entries) {
      std::vector<u8> bytes;
      if (!readEntry(path, out.layout, entry, bytes, error)) {
        problems.push_back(error);
        continue;
      }
      out.totalBytes += entry.size;
      if (entry.kind == FileKind::Payload) {
        ++payloadCount;
        std::string reason;
        if (!payloadMatchesTarget(bytes, out.package.target, reason)) problems.push_back(reason);
      }
      char size[32];
      std::snprintf(size, sizeof(size), "%llu B", static_cast<unsigned long long>(entry.size));
      std::string line = "  ";
      line += fileKindName(entry.kind);
      while (line.size() < 14U) line += ' ';
      line += entry.path;
      const usize pathEnd = line.size();
      while (line.size() < 60U) line += ' ';
      // A real game's texture path is longer than the column, and a size that
      // starts against the last letter of it reads as part of the name.
      if (pathEnd >= 60U) line += ' ';
      line += size;
      out.lines.push_back(line);
    }
    if (payloadCount != 1U) {
      problems.push_back("the package has " + std::to_string(payloadCount) + " payloads; exactly one is runnable");
    }
    out.ok = problems.empty();
  }
  return out.ok;
}

bool extract(const ExtractOptions& options, std::vector<std::string>& written, usize& skipped, std::string& error) {
  written.clear();
  skipped = 0U;
  Package package;
  Layout layout;
  if (!readHeader(options.package, package, layout, error)) return false;
  std::filesystem::create_directories(options.dest);
  if (!std::filesystem::is_directory(options.dest)) {
    error = "cannot create the extraction directory " + options.dest.string();
    return false;
  }
  for (const PackageEntry& entry : package.entries) {
    if (options.onlyPayload && entry.kind != FileKind::Payload) continue;
    const std::filesystem::path target = options.dest / entry.path;
    if (!insideDest(options.dest, target, error)) return false;
    if (options.skipSameSize && fileSizeOf(target) == entry.size && entry.size > 0U) {
      std::ifstream cached(target, std::ios::binary);
      std::vector<u8> content(static_cast<usize>(entry.size));
      cached.read(reinterpret_cast<char*>(content.data()), static_cast<std::streamsize>(content.size()));
      if (cached && checksum(content.data(), content.size()) == entry.sum) {
        if (entry.kind == FileKind::Payload && !markExecutable(target, error)) return false;
        skipped += 1U;
        continue;
      }
    }
    std::vector<u8> bytes;
    if (!readEntry(options.package, layout, entry, bytes, error)) return false;
    const std::filesystem::path parent = target.parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent);
    std::ofstream output(target, std::ios::binary | std::ios::trunc);
    if (!output) {
      error = "cannot write " + target.string();
      return false;
    }
    if (!bytes.empty()) {
      output.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }
    output.flush();
    if (!output) {
      error = "the disk refused " + target.string();
      return false;
    }
    output.close();
    if (entry.kind == FileKind::Payload && !markExecutable(target, error)) return false;
    written.push_back(entry.path);
  }
  return true;
}

bool run(const RunOptions& options, RunResult& out, std::string& error) {
  out = RunResult{};
  // Run nothing that does not verify. This is the whole point of the format:
  // a build that finished is a package whose bytes are known, and a package
  // whose bytes are not known is a corruption, not a version.
  Report report;
  std::vector<std::string> problems;
  if (!inspect(options.package, report, problems)) {
    error = "this package does not verify:";
    for (const std::string& problem : problems) error += "\n  - " + problem;
    return false;
  }
  // Extracting a package is the expensive half, and for the wrong platform it
  // is also a lie: `kng-win.exe` sitting in a directory on a phone looks like a
  // game that failed to boot, when what failed is the idea of running a PE
  // image on Linux. KNG does not translate payloads and does not pretend to.
  const Target host = hostTarget();
  if (report.package.target != host) {
    error = "this package is for " + std::string(targetName(report.package.target)) + ", and this machine is " +
            std::string(targetName(host)) + " — KNG carries the payload as it was built, so nothing here can run it";
    return false;
  }
  std::filesystem::path workDir = options.workDir;
  if (workDir.empty()) {
    workDir = options.package.parent_path() / (options.package.stem().string() + ".run");
  }
  out.root = workDir;
  ExtractOptions extractOptions;
  extractOptions.package = options.package;
  extractOptions.dest = workDir;
  extractOptions.skipSameSize = !options.fresh;
  usize skipped = 0U;
  std::vector<std::string> written;
  if (!extract(extractOptions, written, skipped, error)) return false;
  out.extracted = static_cast<u32>(written.size());

  const PackageEntry* payload = nullptr;
  for (const PackageEntry& entry : report.package.entries) {
    if (entry.kind == FileKind::Payload) {
      payload = &entry;
      break;
    }
  }
  if (payload == nullptr) {
    error = "no payload in the package";
    return false;
  }
  out.payloadPath = workDir / payload->path;
  out.launchLine = quoteForLine(out.payloadPath.string());
  for (const std::string& arg : options.args) out.launchLine += " " + quoteForLine(arg);

  if (options.dryRun) return true;

  // The game finds its assets by the same relative paths the recipe listed, so
  // the only thing it needs from the launcher is where the root is.
#ifndef _WIN32
  ::setenv("KNG_ROOT", workDir.string().c_str(), 1);
  ::setenv("KNG_PACKAGE", options.package.string().c_str(), 1);
  std::vector<std::string> storage;
  storage.push_back(out.payloadPath.string());
  for (const std::string& arg : options.args) storage.push_back(arg);
  std::vector<char*> argv;
  for (std::string& item : storage) argv.push_back(item.data());
  argv.push_back(nullptr);

  const pid_t child = ::fork();
  if (child < 0) {
    error = "fork failed";
    return false;
  }
  if (child == 0) {
    ::execv(argv[0], argv.data());
    // execv only returns on failure, and the shell's 127 is what a missing
    // program means; anything else the parent sees is the game's own exit.
    std::fprintf(stderr, "XX cannot exec %s\n", argv[0]);
    ::_exit(127);
  }
  int status = 0;
  while (::waitpid(child, &status, 0) < 0) {
    if (errno != EINTR) {
      error = "waitpid failed";
      return false;
    }
  }
  out.ran = true;
  if (WIFEXITED(status)) {
    out.exitCode = WEXITSTATUS(status);
  } else if (WIFSIGNALED(status)) {
    out.exitCode = 128 + WTERMSIG(status);
  } else {
    out.exitCode = -1;
  }
  return true;
#else
  _putenv_s("KNG_ROOT", workDir.string().c_str());
  _putenv_s("KNG_PACKAGE", options.package.string().c_str());
  std::vector<const char*> argv;
  std::string program = out.payloadPath.string();
  argv.push_back(program.c_str());
  for (const std::string& arg : options.args) argv.push_back(arg.c_str());
  argv.push_back(nullptr);
  const int status = _spawnvp(_P_WAIT, program.c_str(), const_cast<char* const*>(argv.data()));
  out.ran = true;
  out.exitCode = status;  // _P_WAIT returns the child's exit code, or -1 with errno set
  return status >= 0;
#endif
}

}  // namespace kimia::kng::runtime
