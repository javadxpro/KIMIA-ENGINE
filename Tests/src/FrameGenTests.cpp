#include <kimia/FrameGeneration.h>
#include <kimia_test.h>

#include <cmath>
#include <string>
#include <utility>
#include <vector>

namespace {
using kimia::FrameGenOptions;
using kimia::Image;
using kimia::f64;
using kimia::i32;
using kimia::u32;
using kimia::u8;
using kimia::usize;

Image makeImage(i32 width, i32 height, i32 channels) {
  Image image;
  image.width = width;
  image.height = height;
  image.channels = channels;
  image.pixels.assign(static_cast<usize>(width) * static_cast<usize>(height) *
                          static_cast<usize>(channels),
                      0);
  return image;
}

Image makeTexture(i32 width, i32 height, i32 channels, u32 seed) {
  Image image = makeImage(width, height, channels);
  u32 state = seed ? seed : 1u;
  for (usize i = 0; i < image.pixels.size(); ++i) {
    state = state * 1664525u + 1013904223u;
    image.pixels[i] = static_cast<u8>((state >> 24) & 255u);
  }
  return image;
}

// B(x) = A(x - shift) for x >= shift; the first `shift` columns are `fill`.
Image shifted(const Image& source, i32 shift, u8 fill) {
  Image image = source;
  for (i32 y = 0; y < source.height; ++y) {
    for (i32 x = 0; x < source.width; ++x) {
      u8* dst = image.at(x, y);
      if (x >= shift) {
        const u8* src = source.at(x - shift, y);
        for (i32 c = 0; c < source.channels; ++c) dst[c] = src[c];
      } else {
        for (i32 c = 0; c < source.channels; ++c) dst[c] = fill;
      }
    }
  }
  return image;
}

f64 mse(const Image& a, const Image& b, i32 x0, i32 x1) {
  f64 total = 0.0;
  usize count = 0;
  for (i32 y = 0; y < a.height; ++y) {
    for (i32 x = x0; x < x1; ++x) {
      for (i32 c = 0; c < a.channels; ++c) {
        const f64 d = static_cast<f64>(a.at(x, y)[c]) - static_cast<f64>(b.at(x, y)[c]);
        total += d * d;
        ++count;
      }
    }
  }
  return count ? total / static_cast<f64>(count) : 0.0;
}

Image generate(const Image& a, const Image& b, const FrameGenOptions& options) {
  Image out;
  std::string error;
  KIMIA_REQUIRE(kimia::generateFrame(a, b, options, 1u << 30, out, error));
  KIMIA_REQUIRE(error.empty());
  return out;
}
}  // namespace

KIMIA_TEST(fgen_endpoints_identity) {
  const Image a = makeTexture(16, 12, 3, 11);
  const Image b = makeTexture(16, 12, 3, 22);
  for (auto mode : {FrameGenOptions::Mode::Lerp,
                    FrameGenOptions::Mode::MotionCompensated}) {
    FrameGenOptions options;
    options.mode = mode;
    options.position = 0.0f;
    KIMIA_REQUIRE(generate(a, b, options).pixels == a.pixels);
    options.position = 1.0f;
    KIMIA_REQUIRE(generate(a, b, options).pixels == b.pixels);
  }
}

KIMIA_TEST(fgen_lerp_blend_and_rounding) {
  Image a = makeImage(3, 3, 3);
  Image b = makeImage(3, 3, 3);
  for (usize i = 0; i < a.pixels.size(); ++i) {
    a.pixels[i] = 10;
    b.pixels[i] = 20;
  }
  FrameGenOptions options;
  options.mode = FrameGenOptions::Mode::Lerp;
  options.position = 0.5f;
  const Image mid = generate(a, b, options);
  for (usize i = 0; i < mid.pixels.size(); ++i) KIMIA_REQUIRE(mid.pixels[i] == 15);
  // Round half away from zero at the byte level: 0.25 -> 0, 0.75 -> 1.
  for (usize i = 0; i < a.pixels.size(); ++i) {
    a.pixels[i] = 0;
    b.pixels[i] = 1;
  }
  options.position = 0.25f;
  KIMIA_REQUIRE(generate(a, b, options).pixels[0] == 0);
  options.position = 0.75f;
  KIMIA_REQUIRE(generate(a, b, options).pixels[0] == 1);
}

KIMIA_TEST(fgen_determinism_purity_aliasing) {
  const Image a = makeTexture(16, 16, 4, 5);
  const Image b = makeTexture(16, 16, 4, 6);
  const Image snapshotA = a;
  const Image snapshotB = b;
  FrameGenOptions options;
  options.position = 0.4f;
  const Image first = generate(a, b, options);
  KIMIA_REQUIRE(generate(a, b, options).pixels == first.pixels);
  KIMIA_REQUIRE(a.pixels == snapshotA.pixels && b.pixels == snapshotB.pixels);
  // Aliasing: writing over frame A must match the non-aliased result.
  Image aliased = snapshotA;
  std::string error;
  KIMIA_REQUIRE(kimia::generateFrame(aliased, snapshotB, options, 1u << 30,
                                     aliased, error));
  KIMIA_REQUIRE(aliased.pixels == first.pixels);
}

KIMIA_TEST(fgen_invalid_inputs) {
  std::string error;
  FrameGenOptions options;
  Image out = makeImage(4, 4, 3);

  const Image a = makeImage(8, 8, 3);
  const Image b = makeImage(8, 8, 3);
  const Image otherSize = makeImage(7, 8, 3);
  const Image otherChannels = makeImage(8, 8, 4);
  KIMIA_REQUIRE(!kimia::generateFrame(a, otherSize, options, 1u << 30, out, error));
  KIMIA_REQUIRE(!kimia::generateFrame(a, otherChannels, options, 1u << 30, out, error));

  options.position = -0.01f;
  KIMIA_REQUIRE(!kimia::generateFrame(a, b, options, 1u << 30, out, error));
  options.position = 1.01f;
  KIMIA_REQUIRE(!kimia::generateFrame(a, b, options, 1u << 30, out, error));
  options.position = 0.5f;

  options.blockSize = 3;
  KIMIA_REQUIRE(!kimia::generateFrame(a, b, options, 1u << 30, out, error));
  options.blockSize = 33;
  KIMIA_REQUIRE(!kimia::generateFrame(a, b, options, 1u << 30, out, error));
  options.blockSize = 8;

  options.searchRadius = -1;
  KIMIA_REQUIRE(!kimia::generateFrame(a, b, options, 1u << 30, out, error));
  options.searchRadius = 65;
  KIMIA_REQUIRE(!kimia::generateFrame(a, b, options, 1u << 30, out, error));
  options.searchRadius = 8;

  Image badBytes = makeImage(8, 8, 3);
  badBytes.pixels.pop_back();
  KIMIA_REQUIRE(!kimia::generateFrame(badBytes, b, options, 1u << 30, out, error));

  const Image sentinel = out;
  KIMIA_REQUIRE(!kimia::generateFrame(a, b, options, 16, out, error));
  KIMIA_REQUIRE(out.pixels == sentinel.pixels);
}

KIMIA_TEST(fgen_motion_beats_lerp) {
  // A texture translated by exactly 2 px: the true half-step frame is the
  // 1-px translation. Motion compensation must find (2, 0) and reproduce it;
  // plain lerp ghosts.
  const Image a = makeTexture(64, 48, 3, 99);
  const Image b = shifted(a, 2, 250);
  const Image truth = shifted(a, 1, 240);
  FrameGenOptions options;
  options.position = 0.5f;
  options.searchRadius = 4;
  const Image mc = generate(a, b, options);
  options.mode = FrameGenOptions::Mode::Lerp;
  const Image lerp = generate(a, b, options);
  const f64 mseMc = mse(mc, truth, 2, 62);
  const f64 mseLerp = mse(lerp, truth, 2, 62);
  KIMIA_REQUIRE(mseMc < 0.5);
  KIMIA_REQUIRE(mseMc * 5.0 < mseLerp);
}

KIMIA_TEST(fgen_occlusion_fallback) {
  // Global translation by 6 px leaves a "new content" strip at the left of B
  // where the two warped samples disagree; with a low threshold those pixels
  // must fall back to the plain lerp of the raw pixels (and with the check
  // disabled they must not).
  const Image a = makeTexture(32, 16, 3, 7);
  const Image b = shifted(a, 6, 0);
  FrameGenOptions strict;
  strict.position = 0.5f;
  strict.searchRadius = 8;
  strict.occlusionThreshold = 0;
  const Image fallback = generate(a, b, strict);
  strict.occlusionThreshold = 255;
  const Image warped = generate(a, b, strict);
  FrameGenOptions lerpOptions;
  lerpOptions.mode = FrameGenOptions::Mode::Lerp;
  lerpOptions.position = 0.5f;
  const Image lerp = generate(a, b, lerpOptions);

  bool differsSomewhere = false;
  for (i32 y = 0; y < a.height; ++y) {
    for (i32 x = 0; x < 3; ++x) {
      for (i32 c = 0; c < 3; ++c) {
        KIMIA_REQUIRE(fallback.at(x, y)[c] == lerp.at(x, y)[c]);
        if (warped.at(x, y)[c] != lerp.at(x, y)[c]) differsSomewhere = true;
      }
    }
  }
  KIMIA_REQUIRE(differsSomewhere);
}
