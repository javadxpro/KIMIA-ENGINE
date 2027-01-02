#pragma once

#include <kimia/Types.h>

#include <chrono>
#include <cstddef>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

namespace kimia {

struct ProfileSample {
  std::string name;
  f64 milliseconds;
};

// Process-wide sample sink for ScopedProfile scopes and direct addSample
// calls. Thread-safe: every method may be called from any thread (including
// JobSystem workers) concurrently. samples() returns a snapshot copy in
// chronological (oldest-first) order.
//
// Storage is a bounded ring: at most kMaxSamples samples are kept, and new
// samples overwrite the oldest. The bound exists so that a forgotten scoped
// profile in a hot loop cannot grow memory without limit during a long
// session; 65536 samples cost roughly 3 MB and, at one sample per 60 Hz
// frame, hold about 18 minutes of history.
//
// Cost per sample: one mutex lock, one string copy/alloc (short names are
// SSO), and two steady-clock reads when used through ScopedProfile. This is
// a diagnostic instrument, not a telemetry system: do not wrap per-vertex or
// per-sample inner loops in it.
class Profiler final {
 public:
  static constexpr std::size_t kMaxSamples = 65536U;

  static Profiler& instance();
  // Records one sample. A negative or non-finite duration is stored as 0:
  // a NaN sample would poison every aggregate a reader computes from it.
  void addSample(const std::string& name, f64 milliseconds);
  std::vector<ProfileSample> samples() const;
  void clear();

 private:
  mutable std::mutex mutex_;
  std::deque<ProfileSample> samples_;
};

class ScopedProfile final {
 public:
  // A null name is recorded as an empty name (never dereferenced).
  explicit ScopedProfile(const char* name);
  ~ScopedProfile();
  ScopedProfile(const ScopedProfile&) = delete;
  ScopedProfile& operator=(const ScopedProfile&) = delete;

 private:
  const char* name_;
  std::chrono::steady_clock::time_point start_;
};

}  // namespace kimia
