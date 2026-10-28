#include <kimia/KGLTest.h>

#include <filesystem>
#include <iostream>
#include <string>

namespace {

void usage(const char* executable) {
  std::cerr << "KTests — KIMIA tests (native KGL suite runner)\n"
            << "  " << executable
            << " run <suite.kgltest> [--root PROJECT_ROOT] [--build-dir BUILD_DIR] [--python PATH] [--node PATH]\n";
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3 || std::string(argv[1]) != "run") {
    usage(argv[0]);
    return 2;
  }

  kimia::kgl::TestRunOptions options;
  options.projectRoot = std::filesystem::current_path();
  options.buildDirectory = "build";
  std::filesystem::path suiteFile;
  bool suiteSeen = false;

  for (int index = 2; index < argc; ++index) {
    const std::string argument(argv[index]);
    if (argument == "--root" || argument == "--build-dir" || argument == "--python" || argument == "--node") {
      if (index + 1 >= argc) {
        usage(argv[0]);
        return 2;
      }
      const std::string value(argv[++index]);
      if (argument == "--root") options.projectRoot = value;
      if (argument == "--build-dir") options.buildDirectory = value;
      if (argument == "--python") options.pythonExecutable = value;
      if (argument == "--node") options.nodeExecutable = value;
    } else if (!suiteSeen) {
      suiteFile = argument;
      suiteSeen = true;
    } else {
      usage(argv[0]);
      return 2;
    }
  }

  if (!suiteSeen) {
    usage(argv[0]);
    return 2;
  }
  return kimia::kgl::runTestSuite(suiteFile, options, std::cout, std::cerr) ? 0 : 1;
}
