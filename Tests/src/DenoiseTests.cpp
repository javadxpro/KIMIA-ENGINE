#include <kimia/Denoise.h>
#include <kimia_test.h>

#include <cmath>
#include <string>
#include <vector>

namespace {

using kimia::DenoiseOptions;
using kimia::f64;
using kimia::Image;
using kimia::denoise;
using kimia::i32;
using kimia::u8;
using kimia::usize;

Image syntheticFrame() {
  // 200x120: left half gray 100, right half gray 180 (hard vertical edge at
  // x=100), with 30 bright firefly pixels scattered on both sides.
  Image image;
  image.width = 200;
  image.height = 120;
  image.channels = 3;
  image.pixels.assign(200U * 120U * 3U, 0U);
  for (i32 y = 0; y < 120; ++y) {
    for (i32 x = 0; x < 200; ++x) {
      const u8 value = x < 100 ? 100 : 180;
      u8* pixel = image.at(x, y);
      pixel[0] = value;
      pixel[1] = value;
      pixel[2] = value;
    }
  }
  for (i32 i = 0; i < 30; ++i) {
    const i32 x = 5 + (i * 37) % 190;
    const i32 y = 5 + (i * 53) % 110;
    u8* pixel = image.at(x, y);
    pixel[0] = 255;
    pixel[1] = 255;
    pixel[2] = 255;
  }
  return image;
}

f64 regionMeanLuma(const Image& image, i32 x0, i32 x1, i32 y0, i32 y1) {
  f64 sum = 0.0;
  i32 count = 0;
  for (i32 y = y0; y < y1; ++y) {
    for (i32 x = x0; x < x1; ++x) {
      const u8* p = image.at(x, y);
      sum += (static_cast<f64>(p[0]) + static_cast<f64>(p[1]) + static_cast<f64>(p[2])) / 3.0;
      ++count;
    }
  }
  return sum / static_cast<f64>(count);
}

f64 regionMaxLuma(const Image& image, i32 x0, i32 x1, i32 y0, i32 y1) {
  f64 best = 0.0;
  for (i32 y = y0; y < y1; ++y) {
    for (i32 x = x0; x < x1; ++x) {
      const u8* p = image.at(x, y);
      const f64 v = (static_cast<f64>(p[0]) + static_cast<f64>(p[1]) + static_cast<f64>(p[2])) / 3.0;
      if (v > best) best = v;
    }
  }
  return best;
}

KIMIA_TEST(denoise_removes_fireflies_and_keeps_edges) {
  const Image noisy = syntheticFrame();
  DenoiseOptions options;
  options.iterations = 3;
  Image clean;
  std::string error;
  KIMIA_REQUIRE(denoise(noisy, clean, error));
  KIMIA_REQUIRE(clean.width == noisy.width);
  KIMIA_REQUIRE(clean.height == noisy.height);

  // Fireflies (255 dots) are gone from the flat regions.
  KIMIA_REQUIRE(regionMaxLuma(clean, 10, 90, 10, 110) < 140.0);
  KIMIA_REQUIRE(regionMaxLuma(clean, 110, 190, 10, 110) < 215.0);

  // Flat means stay close to the originals (no global blur wash).
  KIMIA_REQUIRE(std::abs(regionMeanLuma(clean, 10, 90, 10, 110) - 100.0) < 12.0);
  KIMIA_REQUIRE(std::abs(regionMeanLuma(clean, 110, 190, 10, 110) - 180.0) < 12.0);

  // The hard edge survives: regions just left/right of x=100 keep their side.
  KIMIA_REQUIRE(std::abs(regionMeanLuma(clean, 80, 95, 10, 110) - 100.0) < 12.0);
  KIMIA_REQUIRE(std::abs(regionMeanLuma(clean, 105, 120, 10, 110) - 180.0) < 12.0);
}

KIMIA_TEST(denoise_is_deterministic_and_transactional) {
  const Image noisy = syntheticFrame();
  DenoiseOptions options;
  options.iterations = 2;
  Image first;
  Image second;
  std::string error;
  KIMIA_REQUIRE(denoise(noisy, first, error));
  KIMIA_REQUIRE(denoise(noisy, second, error));
  KIMIA_REQUIRE(first.pixels == second.pixels);

  // Bad input leaves the output untouched and reports why.
  Image untouched;
  untouched.width = 7;
  untouched.height = 7;
  untouched.channels = 3;
  untouched.pixels.assign(7U * 7U * 3U, 42U);
  Image bad;
  bad.width = 4;
  bad.height = 4;
  bad.channels = 4;  // not RGB8
  bad.pixels.assign(64U, 1U);
  KIMIA_REQUIRE(!denoise(bad, untouched, error, options));
  KIMIA_REQUIRE(!error.empty());
  KIMIA_REQUIRE(untouched.width == 7);
  KIMIA_REQUIRE(untouched.pixels[0] == 42U);

  // Option validation.
  DenoiseOptions badOptions;
  badOptions.iterations = 99;
  KIMIA_REQUIRE(!denoise(noisy, untouched, error, badOptions));
  badOptions.iterations = 2;
  badOptions.sigmaColor = -1.0;
  KIMIA_REQUIRE(!denoise(noisy, untouched, error, badOptions));
}

KIMIA_TEST(denoise_zero_iterations_only_clamps_fireflies) {
  const Image noisy = syntheticFrame();
  DenoiseOptions options;
  options.iterations = 0;
  Image clean;
  std::string error;
  KIMIA_REQUIRE(denoise(noisy, clean, error));
  // Without the wavelet pass the edge is pixel-perfect...
  KIMIA_REQUIRE(clean.at(99, 60)[0] == noisy.at(99, 60)[0]);
  KIMIA_REQUIRE(clean.at(100, 60)[0] == noisy.at(100, 60)[0]);
  // ...and the fireflies are still clamped.
  KIMIA_REQUIRE(regionMaxLuma(clean, 10, 90, 10, 110) < 140.0);
}

}  // namespace
