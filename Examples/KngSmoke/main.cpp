// The C++ half of the KNG smoke example: a game the size of a README, but built
// and run through the whole pipeline — compiled by a real toolchain, linked,
// wrapped in a .kng container, verified, extracted and launched. It prints one
// line per tick and exits, so a test can assert on it.
//
// It reads its asset through KNG_ROOT, which the launcher sets to the directory
// it extracted the package into. A game that instead opened "scene.txt" relative
// to its own cwd would work on this machine and break on a device, and that is
// exactly the class of bug this example exists to catch.
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {

// The fixed step the engine runs on: the same 1/60 s the runtime loop uses, so
// this example ticks like a game instead of like a shell script.
constexpr double kFixedStep = 1.0 / 60.0;
constexpr int kTicks = 5;

std::string firstLineOf(const std::filesystem::path& path) {
  std::ifstream input(path);
  std::string line;
  if (!input || !std::getline(input, line)) return {};
  return line;
}

// Where the launcher unpacked us. Empty when the payload was run by hand, and
// then the current directory is the best guess there is.
std::filesystem::path packageRoot() {
  const char* fromLauncher = std::getenv("KNG_ROOT");
  if (fromLauncher != nullptr && fromLauncher[0] != '\0') return std::filesystem::path(fromLauncher);
  return std::filesystem::current_path();
}

}  // namespace

int main() {
  const std::string scene = firstLineOf(packageRoot() / "assets" / "scene.txt");
  if (scene.empty()) {
    std::cerr << "KNG-SMOKE asset 'assets/scene.txt' is missing from the package\n";
    return 1;
  }
  std::cout << "KNG-SMOKE payload alive, target="
            <<
#if defined(_WIN32)
            "windows"
#elif defined(__APPLE__)
            "apple"
#elif defined(__linux__)
            "linux"
#else
            "unknown"
#endif
            << '\n';
  std::cout << "KNG-SMOKE asset " << scene << '\n';
  for (int tick = 0; tick < kTicks; ++tick) {
    std::cout << "KNG-SMOKE tick " << tick << " t=" << tick * kFixedStep << '\n';
  }
  std::cout << "KNG-SMOKE done\n";
  return 0;
}
