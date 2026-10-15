#pragma once

#include <kimia/Types.h>

#include <chrono>
#include <string>
#include <vector>

namespace kimia {

struct ProfileSample {
  std::string name;
  f64 milliseconds;
};

class Profiler final {
 public:
  static Profiler& instance();
  void addSample(const std::string& name, f64 milliseconds);
  std::vector<ProfileSample> samples() const;
  void clear();

 private:
  std::vector<ProfileSample> samples_;
};

class ScopedProfile final {
 public:
  explicit ScopedProfile(const char* name);
  ~ScopedProfile();
  ScopedProfile(const ScopedProfile&) = delete;
  ScopedProfile& operator=(const ScopedProfile&) = delete;

 private:
  const char* name_;
  std::chrono::steady_clock::time_point start_;
};

}  // namespace kimia
