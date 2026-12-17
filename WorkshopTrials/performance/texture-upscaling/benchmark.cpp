// Benchmark for the Kimia texture upscaler: per-pass latency per kernel and
// output size. Usage: upscale_bench [iterations]
// Prints one line per measurement; run twice and keep both outputs.
#include <kimia/TextureUpscale.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>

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
  kimia::u32 state = 12345u;
  for (kimia::i32 y = 0; y < height; ++y) {
    for (kimia::i32 x = 0; x < width; ++x) {
      state = state * 1664525u + 1013904223u;
      const kimia::i32 wave =
          128 + static_cast<kimia::i32>(60.0 * ((x / 37 + y / 23) % 2));
      kimia::u8* px = image.at(x, y);
      for (kimia::i32 c = 0; c < channels; ++c) {
        px[c] = static_cast<kimia::u8>(
            (wave + static_cast<kimia::i32>((state >> 24) & 15u) + c * 17) & 255);
      }
      if (channels == 4) px[3] = 255u;
    }
  }
  return image;
}

}  // namespace

int main(int argc, char** argv) {
  const int iters = argc > 1 ? std::atoi(argv[1]) : 10;
  struct Case {
    const char* name;
    kimia::UpscaleFilter filter;
  };
  const Case cases[] = {
      {"bilinear", kimia::UpscaleFilter::Bilinear},
      {"catmull", kimia::UpscaleFilter::CatmullRom},
      {"lanczos3", kimia::UpscaleFilter::Lanczos3},
  };
  const std::pair<kimia::i32, kimia::i32> sizes[] = {
      {256, 512}, {512, 2048}, {1280, 2560}};
  for (const Case& kase : cases) {
    for (const auto& dims : sizes) {
      const kimia::Image input = makeScene(dims.first, dims.first, 3);
      kimia::Image out;
      std::string error;
      kimia::TextureUpscaleOptions options;
      options.filter = kase.filter;
      const auto t0 = std::chrono::steady_clock::now();
      for (int i = 0; i < iters; ++i) {
        if (!kimia::upscaleTexture(input, dims.second, dims.second, options,
                                   1u << 30, out, error)) {
          std::fprintf(stderr, "upscale failed: %s\n", error.c_str());
          return 2;
        }
      }
      const auto t1 = std::chrono::steady_clock::now();
      std::printf("upscale_ms %s %dx%d->%dx%d %.3f\n", kase.name, dims.first,
                  dims.first, dims.second, dims.second,
                  ms(t0, t1) / static_cast<double>(iters));
    }
  }
  return 0;
}
