#include <kimia/KGL.h>

#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace {

void usage(const char* executable) {
  std::cerr << "KIMIA Game Language (KGL) tools\n"
            << "  " << executable << " validate <project.kgame> [--root PROJECT_ROOT]\n";
}

void printDiagnostics(const std::vector<kimia::kgl::Diagnostic>& diagnostics) {
  for (const kimia::kgl::Diagnostic& diagnostic : diagnostics) {
    std::cerr << diagnostic.source;
    if (diagnostic.line != 0U) {
      std::cerr << ':' << diagnostic.line;
      if (diagnostic.column != 0U) std::cerr << ':' << diagnostic.column;
    }
    std::cerr << ": error: " << diagnostic.message << '\n';
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3 || std::string(argv[1]) != "validate") {
    usage(argv[0]);
    return 2;
  }

  std::filesystem::path inputFile;
  std::filesystem::path projectRoot = std::filesystem::current_path();
  bool inputSeen = false;
  for (int index = 2; index < argc; ++index) {
    const std::string argument(argv[index]);
    if (argument == "--root") {
      if (index + 1 >= argc) {
        usage(argv[0]);
        return 2;
      }
      projectRoot = argv[++index];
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
