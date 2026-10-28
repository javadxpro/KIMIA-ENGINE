#include <kimia/KGL.h>
#include <kimia/KGLTest.h>

#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace {

void usage(const char* executable) {
  std::cerr << "KIMIA KGL native tools\n"
            << "  " << executable << " validate <project.kgame> [--root PROJECT_ROOT]\n"
            << "  " << executable
            << " test <suite.kgltest> [--root PROJECT_ROOT] [--build-dir BUILD_DIR] [--python PATH] [--node PATH]\n";
}

bool printDiagnostics(const std::vector<kimia::kgl::Diagnostic>& diagnostics) {
  for (const kimia::kgl::Diagnostic& diagnostic : diagnostics) {
    std::cerr << diagnostic.source;
    if (diagnostic.line != 0U) {
      std::cerr << ':' << diagnostic.line;
      if (diagnostic.column != 0U) std::cerr << ':' << diagnostic.column;
    }
    std::cerr << ": error: " << diagnostic.message << '\n';
  }
  return !diagnostics.empty();
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    usage(argv[0]);
    return 2;
  }
  const std::string command(argv[1]);
  if (command != "validate" && command != "test") {
    usage(argv[0]);
    return 2;
  }

  std::filesystem::path inputFile;
  std::filesystem::path projectRoot = std::filesystem::current_path();
  std::filesystem::path buildDirectory = "build";
  std::string pythonExecutable;
  std::string nodeExecutable;
  bool inputSeen = false;
  for (int index = 2; index < argc; ++index) {
    const std::string argument(argv[index]);
    if (argument == "--root" || argument == "--build-dir" || argument == "--python" || argument == "--node") {
      if (index + 1 >= argc) {
        usage(argv[0]);
        return 2;
      }
      const std::string value(argv[++index]);
      if (argument == "--root") projectRoot = value;
      if (argument == "--build-dir") buildDirectory = value;
      if (argument == "--python") pythonExecutable = value;
      if (argument == "--node") nodeExecutable = value;
    } else if (!inputSeen) {
      inputFile = argument;
      inputSeen = true;
    } else {
      usage(argv[0]);
      return 2;
    }
  }
  if (!inputSeen) {
    usage(argv[0]);
    return 2;
  }

  if (command == "validate") {
    const std::filesystem::path manifest = inputFile.is_absolute() ? inputFile : projectRoot / inputFile;
    kimia::kgl::GameProject project;
    std::vector<kimia::kgl::Diagnostic> diagnostics;
    kimia::usize checkedAssets = 0U;
    if (!kimia::kgl::loadProject(manifest, projectRoot, project, diagnostics, &checkedAssets)) {
      printDiagnostics(diagnostics);
      return 1;
    }
    std::cout << "KGL v1 valid: " << project.title << " (" << project.id << ") -> " << project.target << '\n'
              << "World: " << project.world << " | checked asset references: " << checkedAssets << '\n';
    return 0;
  }

  kimia::kgl::TestRunOptions options;
  options.projectRoot = projectRoot;
  options.buildDirectory = buildDirectory;
  options.pythonExecutable = pythonExecutable;
  options.nodeExecutable = nodeExecutable;
  return kimia::kgl::runTestSuite(inputFile, options, std::cout, std::cerr) ? 0 : 1;
}
