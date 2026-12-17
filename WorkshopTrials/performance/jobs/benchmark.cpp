#include <kimia/JobSystem.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <future>
#include <vector>

namespace {
constexpr std::size_t kChunks = 64;
std::uint64_t work(std::size_t index, int iterations) {
  std::uint64_t value = static_cast<std::uint64_t>(index) + 1U;
  for (int i = 0; i < iterations; ++i) value = value * 6364136223846793005ULL + 1442695040888963407ULL;
  return value;
}
}

int main() {
  kimia::JobSystem pool(4, kChunks);
  for (int iterations : {8, 200000}) {
    std::array<std::uint64_t, kChunks> reference{};
    for (std::size_t i = 0; i < kChunks; ++i) reference[i] = work(i, iterations);
    for (int mode : {0, 1, 2}) {
      std::vector<double> times;
      for (int sample = -2; sample < 12; ++sample) {
        std::array<std::uint64_t, kChunks> result{};
        std::array<std::future<void>, kChunks> futures;
        const auto begin = std::chrono::steady_clock::now();
        if (mode == 2) {
          pool.parallelFor(kChunks, [&](std::size_t i) { result[i] = work(i, iterations); });
        } else {
          for (std::size_t i = 0; i < kChunks; ++i) {
            if (mode == 1) {
              if (!pool.trySubmit([&, i] { result[i] = work(i, iterations); }, futures[i])) return 1;
            } else {
              result[i] = work(i, iterations);
            }
          }
          if (mode == 1) for (auto& future : futures) future.get();
        }
        const auto end = std::chrono::steady_clock::now();
        if (result != reference) return 2;
        if (sample >= 0) times.push_back(std::chrono::duration<double, std::milli>(end - begin).count());
      }
      std::sort(times.begin(), times.end());
      std::printf("iterations=%d %s: median=%.4f ms max=%.4f ms n=%zu identical=yes\n", iterations,
                  mode == 0 ? "serial" : (mode == 1 ? "64 jobs" : "parallelFor"),
                  (times[5] + times[6]) / 2.0, times.back(), times.size());
    }
  }
}
