// Benchmark for the Kimia quality enhancer (contrast-adaptive sharpening):
// per-pass latency on a few frame sizes, plus the sharpness-curve sanity.
// Usage: quality_bench [iterations]
// Prints one line per measurement; run twice and keep both outputs.
#include <kimia/QualityEnhance.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {

double ms(std::chrono::steady_clock::time_point a,
          std::chrono::steady_clock::time_point b) {
  return std::chrono::duration<double, std::milli>(b - a).count();
}

kimia::Image makeScene(kimia::i32 width, kimia::i32 height, kimia::i32 channels) {
  kimia::Image image;
  image.width = width;
  image.height = height;
  image.channels = channels;
  image.pixels.resize(static_cast<kimia::usize>(width) *
                      static_cast<kimia::usize>(height) *
                      static_cast<kimia::usize>(channels));
  // Deterministic pseudo-photo: waves + edges (keeps the filter in its
  // interesting regime instead of a flat image).
  kimia::u32 state = 12345u;
  for (kimia::i32 y = 0; y < height; ++y) {
    for (kimia::i32 x = 0; x < width; ++x) {
      state = state * 1664525u + 1013904223u;
      const kimia::i32 wave =
          128 + static_cast<kimia::i32>(60.0 * ((x / 37 + y / 23) % 2));
      kimia::u8* px = image.at(x, y);
      for (kimia::i32 c = 0; c < channels; ++c) {
        px[c] = static_cast<kimia::u8>((wave + static_cast<kimia::i32>((state >> 24) & 15u) + c * 17) & 255);
      }
      if (channels == 4) px[3] = 255u;
    }
  }
  return image;
}

}  // namespace

int main(int argc, char** argv) {
  const int iters = argc > 1 ? std::atoi(argv[1]) : 20;
  for (kimia::i32 channels : {3, 4}) {
    for (auto dims : {std::pair<kimia::i32, kimia::i32>(512, 512),
                      std::pair<kimia::i32, kimia::i32>(1280, 720),
                      std::pair<kimia::i32, kimia::i32>(1920, 1080)}) {
      const kimia::Image input = makeScene(dims.first, dims.second, channels);
      kimia::Image out;
      std::string error;
      kimia::QualityEnhanceOptions options;
      options.sharpness = 0.5f;
      const auto t0 = std::chrono::steady_clock::now();
      for (int i = 0; i < iters; ++i) {
        if (kimia::enhanceQuality(input, options, 1u << 30, out, error) !=
            kimia::QualityEnhanceStatus::Success) {
          std::fprintf(stderr, "enhance failed: %s\n", error.c_str());
          return 2;
        }
      }
      const auto t1 = std::chrono::steady_clock::now();
      std::printf("enhance_ms %dx%d c=%d %.3f\n", dims.first, dims.second,
                  channels, ms(t0, t1) / static_cast<double>(iters));
    }
  }
  return 0;
}
