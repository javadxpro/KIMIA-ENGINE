#include <kimia/KGLTest.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <set>
#include <system_error>

#ifdef _WIN32
#include <process.h>
#else
#include <sys/wait.h>
#endif

namespace kimia::kgl {
namespace {

struct Word {
  std::string value;
  usize column = 1U;
};

bool isSpace(char value) { return std::isspace(static_cast<unsigned char>(value)) != 0; }

void diagnostic(std::vector<Diagnostic>& diagnostics, const std::string& source, usize line, usize column,
                std::string message) {
  diagnostics.push_back(Diagnostic{source, line, column, std::move(message)});
}

bool splitWords(std::string_view line, std::vector<Word>& words, std::string& message, usize& column) {
  usize offset = 0U;
  while (offset < line.size()) {
    while (offset < line.size() && isSpace(line[offset])) ++offset;
    if (offset == line.size() || line[offset] == '#') return true;
    const usize start = offset;
    std::string value;
    if (line[offset] == '"') {
      ++offset;
      bool closed = false;
      while (offset < line.size()) {
        const char current = line[offset++];
        if (current == '"') {
          closed = true;
          break;
        }
        if (current == '\\') {
          if (offset == line.size() || (line[offset] != '"' && line[offset] != '\\')) {
            message = "unsupported escape in quoted value";
            column = offset;
            return false;
          }
          value.push_back(line[offset++]);
        } else {
          value.push_back(current);
        }
      }
      if (!closed) {
        message = "unterminated quoted value";
        column = start + 1U;
        return false;
      }
      if (offset < line.size() && !isSpace(line[offset]) && line[offset] != '#') {
        message = "expected whitespace or comment after quoted value";
        column = offset + 1U;
        return false;
      }
    } else {
      while (offset < line.size() && !isSpace(line[offset]) && line[offset] != '#') {
        if (line[offset] == '"' || line[offset] == '\\') {
          message = "quote and escape characters are only valid inside quoted values";
          column = offset + 1U;
          return false;
        }
        value.push_back(line[offset++]);
      }
    }
    words.push_back(Word{std::move(value), start + 1U});
    if (offset < line.size() && line[offset] == '#') return true;
  }
  return true;
}

std::string replaceAll(std::string value, const std::string& marker, const std::string& replacement) {
  if (marker.empty()) return value;
  std::string::size_type at = 0U;
  while ((at = value.find(marker, at)) != std::string::npos) {
    value.replace(at, marker.size(), replacement);
    at += replacement.size();
  }
  return value;
}

std::string findOnPath(const std::string& executable) {
  if (executable.empty()) return {};
  const char* pathEnvironment = std::getenv("PATH");
  if (pathEnvironment == nullptr) return {};
#ifdef _WIN32
  constexpr char separator = ';';
#else
  constexpr char separator = ':';
#endif
  const std::string pathValue(pathEnvironment);
  usize start = 0U;
  while (start <= pathValue.size()) {
    const usize end = pathValue.find(separator, start);
    const std::string directory = pathValue.substr(start, end == std::string::npos ? end : end - start);
    std::filesystem::path candidate = std::filesystem::path(directory) / executable;
    std::error_code error;
    if (std::filesystem::is_regular_file(candidate, error) && !error) return candidate.string();
#ifdef _WIN32
    for (const char* suffix : {".exe", ".cmd", ".bat"}) {
      candidate += suffix;
      error.clear();
      if (std::filesystem::is_regular_file(candidate, error) && !error) return candidate.string();
      candidate = std::filesystem::path(directory) / executable;
    }
#endif
    if (end == std::string::npos) break;
    start = end + 1U;
  }
  return {};
}

std::string quoteArgument(const std::string& value) {
#ifdef _WIN32
  std::string quoted = "\"";
  usize slashes = 0U;
  for (char character : value) {
    if (character == '\\') {
      ++slashes;
    } else if (character == '"') {
      quoted.append(slashes * 2U + 1U, '\\');
      quoted.push_back('"');
      slashes = 0U;
    } else {
      quoted.append(slashes, '\\');
      slashes = 0U;
      quoted.push_back(character);
    }
  }
  quoted.append(slashes * 2U, '\\');
  quoted.push_back('"');
  return quoted;
#else
  std::string quoted = "'";
  for (char character : value) {
    if (character == '\'')
      quoted += "'\\''";
    else
      quoted.push_back(character);
  }
  quoted.push_back('\'');
  return quoted;
#endif
}

int decodedExitCode(int status) {
  if (status == -1) return -1;
#ifdef _WIN32
  return status;
#else
  if (WIFEXITED(status)) return WEXITSTATUS(status);
  if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
  return status;
#endif
}

std::string resolveRequirement(const std::string& name, const TestRunOptions& options) {
  if (name == "unix") {
#ifdef _WIN32
    return {};
#else
    return "built-in";
#endif
  }
  if (name == "python") {
    if (!options.pythonExecutable.empty()) return options.pythonExecutable;
    std::string found = findOnPath("python3");
    return found.empty() ? findOnPath("python") : found;
  }
  if (name == "node") {
    if (!options.nodeExecutable.empty()) return options.nodeExecutable;
    const std::string found = findOnPath("node");
    return found.empty() ? findOnPath("nodejs") : found;
  }
  return findOnPath(name);
}

std::string expandArgument(std::string argument, const TestRunOptions& options) {
  argument = replaceAll(std::move(argument), "{root}", options.projectRoot.string());
  argument = replaceAll(std::move(argument), "{build}", options.buildDirectory.string());
  argument = replaceAll(std::move(argument), "{python}", resolveRequirement("python", options));
  argument = replaceAll(std::move(argument), "{node}", resolveRequirement("node", options));
  return argument;
}

bool runCase(const TestCase& test, const TestRunOptions& options, std::ostream& output, std::ostream& error) {
  for (const std::string& requirement : test.requirements) {
    if (resolveRequirement(requirement, options).empty()) {
      output << "[SKIP] " << test.name << " (missing " << requirement << ")\n";
      return true;
    }
  }

  std::vector<std::string> command;
  command.reserve(test.command.size());
  for (const std::string& token : test.command) command.push_back(expandArgument(token, options));
  if (command.empty() || command.front().empty()) {
    error << "[FAIL] " << test.name << ": command expanded to an empty executable\n";
    return false;
  }
  std::filesystem::path executable(command.front());
#ifdef _WIN32
  if (!std::filesystem::exists(executable) && executable.extension().empty()) {
    executable += ".exe";
    if (std::filesystem::exists(executable)) command.front() = executable.string();
  }
#endif

  std::ostringstream shellCommand;
  for (usize index = 0U; index < command.size(); ++index) {
    if (index != 0U) shellCommand << ' ';
    shellCommand << quoteArgument(command[index]);
  }
  output << "[RUN ] " << test.name << '\n';
  output.flush();
  const int status = decodedExitCode(std::system(shellCommand.str().c_str()));
  if (status != test.expectedExit) {
    error << "[FAIL] " << test.name << ": expected exit " << test.expectedExit << ", got " << status << '\n';
    return false;
  }
  output << "[PASS] " << test.name << " (exit " << status << ")\n";
  return true;
}

}  // namespace

bool parseTestSuite(std::string_view sourceText, const std::string& sourceName, std::vector<TestCase>& out,
                    std::vector<Diagnostic>& diagnostics) {
  diagnostics.clear();
  out.clear();
  if (sourceText.size() > 1024U * 1024U) {
    diagnostic(diagnostics, sourceName, 1U, 1U, "test suite exceeds the 1 MiB size limit");
    return false;
  }

  std::istringstream input{std::string(sourceText)};
  std::string line;
  usize lineNumber = 0U;
  bool headerSeen = false;
  bool insideTest = false;
  std::set<std::string> testNames;
  TestCase current;
  bool commandSeen = false;
  bool expectedExitSeen = false;
  while (std::getline(input, line)) {
    ++lineNumber;
    if (line.size() > 8192U) {
      diagnostic(diagnostics, sourceName, lineNumber, 8193U, "line exceeds the 8192 byte limit");
      continue;
    }
    std::vector<Word> words;
    std::string lexError;
    usize errorColumn = 1U;
    if (!splitWords(line, words, lexError, errorColumn)) {
      diagnostic(diagnostics, sourceName, lineNumber, errorColumn, std::move(lexError));
      continue;
    }
    if (words.empty()) continue;
    if (!headerSeen) {
      headerSeen = true;
      if (words.size() != 2U || words[0].value != "KIMIA_TESTS" || words[1].value != "1") {
        diagnostic(diagnostics, sourceName, lineNumber, words[0].column, "expected 'KIMIA_TESTS 1' header");
      }
      continue;
    }

    if (!insideTest) {
      if (words.size() != 3U || words[0].value != "test" || words[2].value != "{") {
        diagnostic(diagnostics, sourceName, lineNumber, words[0].column, "expected: test \"name\" {");
        continue;
      }
      if (words[1].value.empty() || words[1].value.size() > 256U) {
        diagnostic(diagnostics, sourceName, lineNumber, words[1].column, "test name must contain 1-256 bytes");
        continue;
      }
      if (!testNames.insert(words[1].value).second) {
        diagnostic(diagnostics, sourceName, lineNumber, words[1].column, "duplicate test name '" + words[1].value + "'");
        continue;
      }
      current = TestCase{};
      current.name = words[1].value;
      current.expectedExit = 0;
      commandSeen = false;
      expectedExitSeen = false;
      insideTest = true;
      continue;
    }

    if (words.size() == 1U && words[0].value == "}") {
      if (!commandSeen) diagnostic(diagnostics, sourceName, lineNumber, words[0].column, "test requires one exec statement");
      out.push_back(std::move(current));
      insideTest = false;
      continue;
    }
    const std::string& directive = words[0].value;
    if (directive == "exec") {
      if (commandSeen) {
        diagnostic(diagnostics, sourceName, lineNumber, words[0].column, "duplicate exec statement");
        continue;
      }
      if (words.size() < 2U) {
        diagnostic(diagnostics, sourceName, lineNumber, words[0].column, "exec requires an executable and optional arguments");
        continue;
      }
      for (usize index = 1U; index < words.size(); ++index) current.command.push_back(words[index].value);
      commandSeen = true;
    } else if (directive == "requires") {
      const bool validRequirement = words.size() == 2U && !words[1].value.empty() &&
                                    std::all_of(words[1].value.begin(), words[1].value.end(), [](char character) {
                                      return (character >= 'a' && character <= 'z') ||
                                             (character >= 'A' && character <= 'Z') ||
                                             (character >= '0' && character <= '9') || character == '-' ||
                                             character == '_';
                                    });
      if (!validRequirement) {
        diagnostic(diagnostics, sourceName, lineNumber, words[0].column,
                   "requires expects one executable name (or the platform marker 'unix')");
        continue;
      }
      if (std::find(current.requirements.begin(), current.requirements.end(), words[1].value) !=
          current.requirements.end()) {
        diagnostic(diagnostics, sourceName, lineNumber, words[1].column, "duplicate requirement");
        continue;
      }
      current.requirements.push_back(words[1].value);
    } else if (directive == "expect-exit") {
      if (expectedExitSeen) {
        diagnostic(diagnostics, sourceName, lineNumber, words[0].column, "duplicate expect-exit statement");
        continue;
      }
      expectedExitSeen = true;
      if (words.size() != 2U) {
        diagnostic(diagnostics, sourceName, lineNumber, words[0].column, "expect-exit requires one integer");
        continue;
      }
      int value = -1;
      try {
        usize parsed = 0U;
        value = std::stoi(words[1].value, &parsed, 10);
        if (parsed != words[1].value.size() || value < 0 || value > 255) value = -1;
      } catch (...) {
        value = -1;
      }
      if (value < 0) {
        diagnostic(diagnostics, sourceName, lineNumber, words[1].column, "expected exit code must be from 0 to 255");
      } else {
        current.expectedExit = value;
      }
    } else {
      diagnostic(diagnostics, sourceName, lineNumber, words[0].column, "unknown test directive '" + directive + "'");
    }
  }

  if (!headerSeen) diagnostic(diagnostics, sourceName, 1U, 1U, "missing 'KIMIA_TESTS 1' header");
  if (insideTest) diagnostic(diagnostics, sourceName, lineNumber, 1U, "unterminated test block '" + current.name + "'");
  if (out.empty() && diagnostics.empty()) diagnostic(diagnostics, sourceName, 1U, 1U, "test suite has no tests");
  return diagnostics.empty();
}

bool runTestSuite(const std::filesystem::path& suiteFile, const TestRunOptions& suppliedOptions, std::ostream& output,
                  std::ostream& error) {
  TestRunOptions options = suppliedOptions;
  std::error_code fsError;
  options.projectRoot = std::filesystem::canonical(options.projectRoot, fsError);
  if (fsError || !std::filesystem::is_directory(options.projectRoot)) {
    error << "kgl: project root is not an accessible directory\n";
    return false;
  }
  if (options.buildDirectory.is_relative()) options.buildDirectory = options.projectRoot / options.buildDirectory;
  options.buildDirectory = std::filesystem::absolute(options.buildDirectory, fsError).lexically_normal();
  if (fsError) {
    error << "kgl: build directory cannot be resolved\n";
    return false;
  }

  const std::filesystem::path requestedSuite = suiteFile.is_absolute() ? suiteFile : options.projectRoot / suiteFile;
  const std::filesystem::path resolvedSuite = std::filesystem::weakly_canonical(requestedSuite, fsError);
  if (fsError) {
    error << "kgl: test suite path cannot be resolved: " << requestedSuite.string() << '\n';
    return false;
  }
  const std::uintmax_t suiteSize = std::filesystem::file_size(resolvedSuite, fsError);
  if (fsError || suiteSize > static_cast<std::uintmax_t>(1024U * 1024U)) {
    error << "kgl: test suite is missing, unreadable, or exceeds the 1 MiB size limit\n";
    return false;
  }
  std::ifstream file(resolvedSuite, std::ios::binary);
  if (!file) {
    error << "kgl: cannot open test suite: " << resolvedSuite.string() << '\n';
    return false;
  }
  const std::string source{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  std::vector<TestCase> tests;
  std::vector<Diagnostic> diagnostics;
  if (!parseTestSuite(source, resolvedSuite.string(), tests, diagnostics)) {
    for (const Diagnostic& item : diagnostics) {
      error << item.source;
      if (item.line != 0U) error << ':' << item.line << ':' << item.column;
      error << ": error: " << item.message << '\n';
    }
    return false;
  }

  const std::filesystem::path originalDirectory = std::filesystem::current_path(fsError);
  if (fsError) {
    error << "kgl: current directory cannot be read\n";
    return false;
  }
  std::filesystem::current_path(options.projectRoot, fsError);
  if (fsError) {
    error << "kgl: cannot switch to project root before running tests\n";
    return false;
  }
  usize passed = 0U;
  usize failed = 0U;
  usize skipped = 0U;
  for (const TestCase& test : tests) {
    bool missingRequirement = false;
    for (const std::string& requirement : test.requirements) {
      if (resolveRequirement(requirement, options).empty()) {
        output << "[SKIP] " << test.name << " (missing " << requirement << ")\n";
        ++skipped;
        missingRequirement = true;
        break;
      }
    }
    if (missingRequirement) continue;
    if (runCase(test, options, output, error))
      ++passed;
    else
      ++failed;
  }
  std::error_code restoreError;
  std::filesystem::current_path(originalDirectory, restoreError);
  output << "Test suite: " << passed << " passed, " << failed << " failed, " << skipped << " skipped\n";
  return failed == 0U;
}

}  // namespace kimia::kgl
