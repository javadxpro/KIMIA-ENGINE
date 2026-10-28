#pragma once

#include <kimia/KGL.h>

#include <filesystem>
#include <iosfwd>
#include <string>
#include <string_view>
#include <vector>

namespace kimia::kgl {

struct TestCase {
  std::string name;
  std::vector<std::string> requirements;
  std::vector<std::string> command;
  int expectedExit = 0;
};

struct TestRunOptions {
  std::filesystem::path projectRoot;
  std::filesystem::path buildDirectory;
  std::string pythonExecutable;
  std::string nodeExecutable;
};

bool parseTestSuite(std::string_view sourceText, const std::string& sourceName, std::vector<TestCase>& out,
                    std::vector<Diagnostic>& diagnostics);

// Runs each declared command in order, from the project root. Requirement
// names `python` and `node` are optional: the case is reported SKIP if its
// interpreter is not available. Other cases fail on an unexpected exit code.
bool runTestSuite(const std::filesystem::path& suiteFile, const TestRunOptions& options, std::ostream& output,
                  std::ostream& error);

}  // namespace kimia::kgl
