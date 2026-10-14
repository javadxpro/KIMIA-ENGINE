#include <kimia_test.h>

#include <cstring>
#include <exception>

// Runs every registered test and reports EVERY failure, not just the first:
// a run that stops at the first red test hides how many others are red, and
// a fix for one then costs a whole rebuild-and-rerun to find the next.
//
//   kimia_tests            all tests
//   kimia_tests <text>     only the tests whose name contains <text>
int main(int argc, char** argv) {
  const char* filter = argc > 1 ? argv[1] : nullptr;
  int passed = 0;
  int failed = 0;
  int ran = 0;
  for (const auto& test : kimia::test::registry()) {
    if (filter != nullptr && test.first.find(filter) == std::string::npos) continue;
    ++ran;
    try {
      test.second();
      ++passed;
    } catch (const std::exception& error) {
      std::cerr << "FAIL " << test.first << ": " << error.what() << '\n';
      ++failed;
    } catch (...) {
      std::cerr << "FAIL " << test.first << ": non-standard exception\n";
      ++failed;
    }
  }
  if (filter != nullptr && ran == 0) {
    std::cerr << "no test name contains \"" << filter << "\"\n";
    return 1;
  }
  std::cout << passed << "/" << ran << " tests passed";
  if (failed > 0) std::cout << ", " << failed << " FAILED";
  std::cout << '\n';
  return failed == 0 ? 0 : 1;
}
