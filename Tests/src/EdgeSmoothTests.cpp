#include <kimia/EdgeSmooth.h>
#include <kimia_test.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

namespace {
using kimia::EdgeSmoothOptions;
using kimia::Image;
using kimia::f64;
using kimia::i32;
using kimia::u32;
using kimia::u8;
using kimia::usize;

Image makeImage(i32 width, i32 height, i32 channels, u8 value) {
  Image image;
  image.width = width;
  image.height = height;
  image.channels = channels;
  image.pixels.assign(static_cast<usize>(width) * static_cast<usize>(height) *
                          static_cast<usize>(channels),
                      value);
  return image;
}

// Binary staircase edge: fg=200 where x + slope*y < cut, else bg=40.
Image makeStaircase(i32 width, i32 height, i32 slope, i32 cut) {
  Image image = makeImage(width, height, 3, 40);
  for (i32 y = 0; y < height; ++y) {
    for (i32 x = 0; x < width; ++x) {
      if (x + slope * y < cut) {
        u8* pixel = image.at(x, y);
        pixel[0] = pixel[1] = pixel[2] = 200;
      }
    }
  }
  return image;
}

u8 clampByte(f64 value) {
  return static_cast<u8>(std::lround(std::clamp(value, 0.0, 255.0)));
}

// 8x8 supersampled coverage ground truth of the same half-plane edge.
Image staircaseTruth(i32 width, i32 height, i32 slope, i32 cut) {
  Image image = makeImage(width, height, 3, 40);
  for (i32 y = 0; y < height; ++y) {
    for (i32 x = 0; x < width; ++x) {
      i32 covered = 0;
      for (i32 j = 0; j < 8; ++j) {
        for (i32 i = 0; i < 8; ++i) {
          const f64 sx = static_cast<f64>(x) + (i + 0.5) / 8.0;
          const f64 sy = static_cast<f64>(y) + (j + 0.5) / 8.0;
          if (sx + static_cast<f64>(slope) * sy < static_cast<f64>(cut)) ++covered;
        }
      }
      const f64 coverage = static_cast<f64>(covered) / 64.0;
      const u8 value = clampByte(40.0 * (1.0 - coverage) + 200.0 * coverage);
      u8* pixel = image.at(x, y);
      pixel[0] = pixel[1] = pixel[2] = value;
    }
  }
  return image;
}

f64 mse(const Image& a, const Image& b) {
  f64 total = 0.0;
  for (usize i = 0; i < a.pixels.size(); ++i) {
    const f64 d = static_cast<f64>(a.pixels[i]) - static_cast<f64>(b.pixels[i]);
    total += d * d;
  }
  return total / static_cast<f64>(a.pixels.size());
}

Image smooth(const Image& input, const EdgeSmoothOptions& options) {
  Image out;
  std::string error;
  KIMIA_REQUIRE(kimia::smoothEdges(input, options, 1u << 30, out, error));
  KIMIA_REQUIRE(error.empty());
  return out;
}
}  // namespace

KIMIA_TEST(esm_flat_and_strength_zero_identity) {
  const Image flat = makeImage(12, 9, 3, 77);
  EdgeSmoothOptions options;
  KIMIA_REQUIRE(smooth(flat, options).pixels == flat.pixels);
  const Image staircase = makeStaircase(24, 16, 2, 12);
  options.strength = 0.0f;
  KIMIA_REQUIRE(smooth(staircase, options).pixels == staircase.pixels);
  options.strength = 1.0f;
  options.lumaThreshold = 255;
  KIMIA_REQUIRE(smooth(staircase, options).pixels == staircase.pixels);
}

KIMIA_TEST(esm_quality_staircase) {
  const Image input = makeStaircase(48, 24, 2, 24);
  const Image truth = staircaseTruth(48, 24, 2, 24);
  EdgeSmoothOptions options;
  const Image out = smooth(input, options);
  const f64 before = mse(input, truth);
  const f64 after = mse(out, truth);
  KIMIA_REQUIRE(after < before / 1.4);
  // Pixels far from the edge must stay byte-identical.
  i32 unchanged = 0;
  for (i32 y = 0; y < input.height; ++y) {
    for (i32 x = 0; x < input.width; ++x) {
      const bool same = out.at(x, y)[0] == input.at(x, y)[0];
      const bool farFromEdge =
          x + 2 * y < 24 - 3 || x + 2 * y > 24 + 3;
      if (farFromEdge) KIMIA_REQUIRE(same);
      if (same) ++unchanged;
    }
  }
  KIMIA_REQUIRE(unchanged > input.width * input.height / 2);
}

KIMIA_TEST(esm_determinism_purity_aliasing) {
  const Image input = makeStaircase(20, 14, 1, 9);
  const Image snapshot = input;
  EdgeSmoothOptions options;
  const Image first = smooth(input, options);
  KIMIA_REQUIRE(smooth(input, options).pixels == first.pixels);
  KIMIA_REQUIRE(input.pixels == snapshot.pixels);
  Image aliased = snapshot;
  std::string error;
  KIMIA_REQUIRE(kimia::smoothEdges(aliased, options, 1u << 30, aliased, error));
  KIMIA_REQUIRE(aliased.pixels == first.pixels);
}

KIMIA_TEST(esm_invalid_inputs) {
  std::string error;
  EdgeSmoothOptions options;
  Image out = makeImage(4, 4, 3, 0);

  const Image ok = makeImage(8, 8, 3, 0);
  const Image otherChannels = makeImage(8, 8, 2, 0);
  KIMIA_REQUIRE(!kimia::smoothEdges(otherChannels, options, 1u << 30, out, error));
  const Image empty;
  KIMIA_REQUIRE(!kimia::smoothEdges(empty, options, 1u << 30, out, error));

  options.strength = -0.01f;
  KIMIA_REQUIRE(!kimia::smoothEdges(ok, options, 1u << 30, out, error));
  options.strength = 1.01f;
  KIMIA_REQUIRE(!kimia::smoothEdges(ok, options, 1u << 30, out, error));
  options.strength = 0.75f;

  Image badBytes = makeImage(8, 8, 3, 0);
  badBytes.pixels.pop_back();
  KIMIA_REQUIRE(!kimia::smoothEdges(badBytes, options, 1u << 30, out, error));

  const Image sentinel = out;
  KIMIA_REQUIRE(!kimia::smoothEdges(ok, options, 16, out, error));
  KIMIA_REQUIRE(out.pixels == sentinel.pixels);
}

KIMIA_TEST(esm_rgba_luma_ignores_alpha) {
  // Alpha is blended like colour, but luma (edge detection) ignores it: a
  // flat-RGB image with a hard alpha step must not be treated as an edge.
  Image input = makeImage(9, 5, 4, 0);
  for (i32 y = 0; y < input.height; ++y) {
    for (i32 x = 0; x < input.width; ++x) {
      u8* pixel = input.at(x, y);
      pixel[0] = 60;
      pixel[1] = 120;
      pixel[2] = 90;
      pixel[3] = x < 4 ? 0 : 255;
    }
  }
  const Image snapshot = input;
  EdgeSmoothOptions options;
  const Image out = smooth(input, options);
  KIMIA_REQUIRE(out.pixels == snapshot.pixels);
}
