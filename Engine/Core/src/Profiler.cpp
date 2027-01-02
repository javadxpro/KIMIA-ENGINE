#include <kimia/Profiler.h>

#include <cmath>
#include <utility>

namespace kimia {

Profiler& Profiler::instance() {
  static Profiler profiler;
  return profiler;
}

void Profiler::addSample(const std::string& name, f64 milliseconds) {
  if (!std::isfinite(milliseconds) || milliseconds < 0.0) milliseconds = 0.0;
  std::lock_guard<std::mutex> lock(mutex_);
  if (samples_.size() >= kMaxSamples) samples_.pop_front();
  samples_.push_back(ProfileSample{name, milliseconds});
}

std::vector<ProfileSample> Profiler::samples() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return std::vector<ProfileSample>(samples_.begin(), samples_.end());
}

void Profiler::clear() {
  std::lock_guard<std::mutex> lock(mutex_);
  samples_.clear();
}

ScopedProfile::ScopedProfile(const char* name)
    : name_(name != nullptr ? name : ""), start_(std::chrono::steady_clock::now()) {}

ScopedProfile::~ScopedProfile() {
  const auto elapsed = std::chrono::steady_clock::now() - start_;
  const f64 milliseconds = std::chrono::duration<f64, std::milli>(elapsed).count();
  Profiler::instance().addSample(name_, milliseconds);
}

}  // namespace kimia
