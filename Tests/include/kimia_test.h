#pragma once

#include <kimia/Types.h>
#include <kimia/Vec.h>

#include <sys/stat.h>

#include <cerrno>
#include <cmath>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace kimia::test {
using Test = std::pair<std::string, std::function<void()>>;
inline std::vector<Test>& registry() {
  static std::vector<Test> tests;
  return tests;
}
struct Register {
  Register(const char* name, std::function<void()> fn) { registry().emplace_back(name, std::move(fn)); }
};
inline void require(bool condition, const char* expression, const char* file, int line) {
  if (!condition)
    throw std::runtime_error(std::string(file) + ":" + std::to_string(line) + ": " + expression);
}

// --- Helpers every suite used to define for itself ---

// Tolerant comparison. 1e-9 is tight enough to catch a wrong formula and
// loose enough to forgive summation order; a suite that needs a looser
// tolerance passes it explicitly (or keeps its own helper).
inline bool near(f64 a, f64 b, f64 eps = 1e-9) { return std::abs(a - b) <= eps; }
inline bool near3(const Vec3& a, const Vec3& b, f64 eps = 1e-9) {
  return near(a.x, b.x, eps) && near(a.y, b.y, eps) && near(a.z, b.z, eps);
}

inline bool contains(const std::string& text, const std::string& part) {
  return text.find(part) != std::string::npos;
}

// A file name inside the per-build scratch directory (KIMIA_TEST_TMP, set by
// CMake), creating the directory on first use. Tests that write files use
// this so nothing lands in the source tree.
inline std::string tmpPath(const std::string& name) {
  static const bool created = ::mkdir(KIMIA_TEST_TMP, 0755) == 0 || errno == EEXIST;
  static_cast<void>(created);
  return std::string(KIMIA_TEST_TMP) + "/" + name;
}
}  // namespace kimia::test
#define KIMIA_TEST(name)                                  \
  static void name();                                     \
  static ::kimia::test::Register reg_##name(#name, name); \
  static void name()
#define KIMIA_REQUIRE(expr) ::kimia::test::require((expr), #expr, __FILE__, __LINE__)
