#include <kimia/Bc1.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <vector>

int main() {
  constexpr int width = 256, height = 256;
  for (int kind = 0; kind < 3; ++kind) {
    kimia::Image image;
    image.width = width;
    image.height = height;
    image.channels = 4;
    unsigned int seed = 0x1234abcdU;
    for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
      kimia::u8 r = 30, g = 80, b = 145;
      if (kind == 1) r = g = b = static_cast<kimia::u8>(x);
      if (kind == 2) {
        seed = 1664525U * seed + 1013904223U; r = static_cast<kimia::u8>(seed >> 24U);
        seed = 1664525U * seed + 1013904223U; g = static_cast<kimia::u8>(seed >> 24U);
        seed = 1664525U * seed + 1013904223U; b = static_cast<kimia::u8>(seed >> 24U);
      }
      image.pixels.insert(image.pixels.end(), {r, g, b, 255U});
    }
    kimia::Bc1Options options;
    options.maxMeanSquaredError = 65025.0;
    options.maxChannelError = 255U;
    kimia::Bc1Image bc;
    kimia::Bc1Quality quality;
    std::vector<double> samples;
    for (int i = -2; i < 12; ++i) {
      const auto begin = std::chrono::steady_clock::now();
      const auto status = kimia::encodeBc1Opaque(image, options, bc, quality);
      const auto end = std::chrono::steady_clock::now();
      if (status != kimia::Bc1Status::Success) return 1;
      if (i >= 0) samples.push_back(std::chrono::duration<double, std::milli>(end - begin).count());
    }
    std::sort(samples.begin(), samples.end());
    kimia::Bc1Image strict;
    kimia::Bc1Quality strictQuality;
    const auto strictStatus = kimia::encodeBc1Opaque(image, {}, strict, strictQuality);
    std::printf("%s rgba=%zu bytes bc1=%zu bytes mse=%.3f max=%u strict=%s median=%.3f ms max=%.3f ms\n",
                kind == 0 ? "uniform" : (kind == 1 ? "gradient" : "noise"), image.pixels.size(), bc.blocks.size(),
                quality.meanSquaredError, static_cast<unsigned int>(quality.maximumChannelError),
                strictStatus == kimia::Bc1Status::Success ? "accepted" :
                (strictStatus == kimia::Bc1Status::QualityRejected ? "rejected" : "error"),
                (samples[5] + samples[6]) / 2.0, samples.back());
  }
}
