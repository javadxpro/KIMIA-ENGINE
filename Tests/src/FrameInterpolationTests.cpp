// Engine wiring tests for the frame-interpolation capture/presentation
// helper (`finterp_`): the wrapper must reproduce generateFrame byte for
// byte at every emitted position and stay transactional.

#include <kimia/FrameInterpolation.h>
#include <kimia_test.h>

#include <string>
#include <vector>

namespace {
using kimia::FrameGenOptions;
using kimia::FrameInterpolator;
using kimia::Image;
using kimia::i32;
using kimia::u32;
using kimia::u8;
using kimia::usize;

Image makeFlat(i32 width, i32 height, u8 value) {
  Image image;
  image.width = width;
  image.height = height;
  image.channels = 3;
  image.pixels.assign(static_cast<usize>(width) * static_cast<usize>(height) * 3U, value);
  return image;
}

Image shiftedTexture() {
  Image image;
  image.width = 32;
  image.height = 24;
  image.channels = 3;
  image.pixels.resize(32U * 24U * 3U);
  u32 state = 42U;
  for (usize i = 0; i < image.pixels.size(); ++i) {
    state = state * 1664525U + 1013904223U;
    image.pixels[i] = static_cast<u8>((state >> 24) & 255U);
  }
  return image;
}

Image shifted(const Image& source, i32 shift) {
  Image image = source;
  for (i32 y = 0; y < source.height; ++y) {
    for (i32 x = 0; x < source.width; ++x) {
      u8* dst = image.at(x, y);
      if (x >= shift) {
        const u8* src = source.at(x - shift, y);
        for (i32 c = 0; c < 3; ++c) dst[c] = src[c];
      } else {
        for (i32 c = 0; c < 3; ++c) dst[c] = 0;
      }
    }
  }
  return image;
}
}  // namespace

KIMIA_TEST(finterp_oneshot_endpoints_and_positions) {
  FrameInterpolator interpolator;
  const Image a = makeFlat(8, 8, 0);
  const Image b = makeFlat(8, 8, 100);
  Image out;
  std::string error;
  KIMIA_REQUIRE(interpolator.interpolate(a, b, 0.0f, out, error));
  KIMIA_REQUIRE(out.pixels == a.pixels);
  KIMIA_REQUIRE(interpolator.interpolate(a, b, 1.0f, out, error));
  KIMIA_REQUIRE(out.pixels == b.pixels);
  KIMIA_REQUIRE(interpolator.interpolate(a, b, 0.5f, out, error));
  for (usize i = 0; i < out.pixels.size(); ++i) KIMIA_REQUIRE(out.pixels[i] == 50);
}

KIMIA_TEST(finterp_advance_emits_expected_positions) {
  FrameInterpolator::Config config;
  config.mode = FrameGenOptions::Mode::Lerp;
  FrameInterpolator interpolator(config);
  const Image first = makeFlat(8, 8, 0);
  const Image second = makeFlat(8, 8, 120);
  std::vector<Image> frames;
  std::string error;
  KIMIA_REQUIRE(!interpolator.hasPrevious());
  KIMIA_REQUIRE(interpolator.advance(first, 3U, frames, error));
  KIMIA_REQUIRE(frames.empty() && interpolator.hasPrevious());
  KIMIA_REQUIRE(interpolator.advance(second, 3U, frames, error));
  KIMIA_REQUIRE(frames.size() == 3U);
  KIMIA_REQUIRE(frames[0].pixels[0] == 30);   // t = 0.25
  KIMIA_REQUIRE(frames[1].pixels[0] == 60);   // t = 0.5
  KIMIA_REQUIRE(frames[2].pixels[0] == 90);   // t = 0.75
  interpolator.reset();
  KIMIA_REQUIRE(!interpolator.hasPrevious());
}

KIMIA_TEST(finterp_motion_matches_generate_frame_byte_exact) {
  FrameInterpolator interpolator;
  const Image a = shiftedTexture();
  const Image b = shifted(a, 2);
  std::vector<Image> frames;
  std::string error;
  KIMIA_REQUIRE(interpolator.advance(a, 0U, frames, error));
  KIMIA_REQUIRE(interpolator.advance(b, 1U, frames, error));
  KIMIA_REQUIRE(frames.size() == 1U);
  FrameGenOptions options;
  options.position = 0.5f;
  Image direct;
  KIMIA_REQUIRE(kimia::generateFrame(a, b, options, 1U << 28, direct, error));
  KIMIA_REQUIRE(frames[0].pixels == direct.pixels);
}

KIMIA_TEST(finterp_advance_is_transactional_on_failure) {
  FrameInterpolator interpolator;
  const Image first = makeFlat(8, 8, 10);
  std::vector<Image> frames;
  std::string error;
  KIMIA_REQUIRE(interpolator.advance(first, 0U, frames, error));
  const Image bad = makeFlat(7, 8, 20);  // mismatched dimensions
  KIMIA_REQUIRE(!interpolator.advance(bad, 1U, frames, error));
  KIMIA_REQUIRE(frames.empty() && !error.empty() && interpolator.hasPrevious());
  // The stored previous frame survived: the next valid pair interpolates
  // from `first`, not from the failed input.
  const Image second = makeFlat(8, 8, 50);
  FrameInterpolator::Config config;
  config.mode = FrameGenOptions::Mode::Lerp;
  FrameInterpolator lerp(config);
  const Image a = makeFlat(8, 8, 10);
  Image expected;
  KIMIA_REQUIRE(lerp.interpolate(a, second, 0.5f, expected, error));
  KIMIA_REQUIRE(interpolator.advance(second, 1U, frames, error));
  // The failing call above used MotionCompensated defaults on flat frames;
  // flat frames have zero motion, so the midpoint equals the lerp midpoint.
  KIMIA_REQUIRE(frames.size() == 1U);
  KIMIA_REQUIRE(frames[0].pixels == expected.pixels);
}
