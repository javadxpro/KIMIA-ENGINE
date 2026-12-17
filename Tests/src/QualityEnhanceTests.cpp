#include <kimia/QualityEnhance.h>
#include <kimia_test.h>

#include <string>
#include <vector>

namespace {
using kimia::Image;
using kimia::QualityEnhanceOptions;
using kimia::QualityEnhanceStatus;
using kimia::f32;
using kimia::i32;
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

// A vertical step edge: left half `left`, right half `right`.
Image makeStep(i32 width, i32 height, i32 channels, u8 left, u8 right) {
  Image image = makeImage(width, height, channels, left);
  for (i32 y = 0; y < height; ++y) {
    for (i32 x = width / 2; x < width; ++x) {
      for (i32 c = 0; c < image.channels; ++c) image.at(x, y)[c] = right;
    }
  }
  return image;
}

Image enhance(const Image& input, f32 sharpness, usize budget = 1u << 30) {
  QualityEnhanceOptions options;
  options.sharpness = sharpness;
  Image out;
  std::string error;
  const QualityEnhanceStatus status = kimia::enhanceQuality(input, options, budget, out, error);
  KIMIA_REQUIRE(status == QualityEnhanceStatus::Success && error.empty());
  return out;
}
}  // namespace

KIMIA_TEST(qenhance_flat_identity) {
  for (f32 sharpness : {0.0f, 0.5f, 1.0f}) {
    for (i32 channels : {3, 4}) {
      for (u8 level : {u8(0), u8(1), u8(128), u8(254), u8(255)}) {
        const Image input = makeImage(7, 5, channels, level);
        const Image out = enhance(input, sharpness);
        KIMIA_REQUIRE(out.pixels == input.pixels);
      }
    }
  }
  // 1x1 is the degenerate window: identity at any sharpness.
  const Image tiny = makeImage(1, 1, 4, 77);
  KIMIA_REQUIRE(enhance(tiny, 1.0f).pixels == tiny.pixels);
}

KIMIA_TEST(qenhance_determinism_and_purity) {
  Image input = makeStep(8, 8, 3, 40, 200);
  const Image snapshot = input;
  const Image first = enhance(input, 0.7f);
  const Image second = enhance(input, 0.7f);
  KIMIA_REQUIRE(first.pixels == second.pixels);
  KIMIA_REQUIRE(input.pixels == snapshot.pixels);  // pure: input untouched
  // Aliasing (out == input) is supported and matches the non-aliased result.
  QualityEnhanceOptions options;
  options.sharpness = 0.7f;
  std::string error;
  Image aliased = snapshot;
  KIMIA_REQUIRE(kimia::enhanceQuality(aliased, options, 1u << 30, aliased, error) ==
                QualityEnhanceStatus::Success);
  KIMIA_REQUIRE(aliased.pixels == first.pixels);
}

KIMIA_TEST(qenhance_alpha_passthrough) {
  const Image input = makeStep(9, 6, 4, 10, 250);
  const Image out = enhance(input, 1.0f);
  for (usize i = 0; i < input.pixels.size(); i += 4) {
    KIMIA_REQUIRE(out.pixels[i + 3] == input.pixels[i + 3]);
  }
}

KIMIA_TEST(qenhance_invalid_inputs) {
  std::string error;
  QualityEnhanceOptions options;
  Image out = makeImage(3, 3, 3, 9);

  Image wrongChannels = makeImage(3, 3, 2, 9);
  KIMIA_REQUIRE(kimia::enhanceQuality(wrongChannels, options, 1u << 30, out, error) ==
                QualityEnhanceStatus::InvalidInput);
  KIMIA_REQUIRE(!error.empty());

  Image empty;
  KIMIA_REQUIRE(kimia::enhanceQuality(empty, options, 1u << 30, out, error) ==
                QualityEnhanceStatus::InvalidInput);

  Image badSize = makeImage(3, 3, 3, 9);
  badSize.pixels.pop_back();
  KIMIA_REQUIRE(kimia::enhanceQuality(badSize, options, 1u << 30, out, error) ==
                QualityEnhanceStatus::InvalidInput);

  options.sharpness = -0.01f;
  Image ok = makeImage(3, 3, 3, 9);
  KIMIA_REQUIRE(kimia::enhanceQuality(ok, options, 1u << 30, out, error) ==
                QualityEnhanceStatus::InvalidInput);
  options.sharpness = 1.01f;
  KIMIA_REQUIRE(kimia::enhanceQuality(ok, options, 1u << 30, out, error) ==
                QualityEnhanceStatus::InvalidInput);
  options.sharpness = 0.5f;

  // Budget failure: out must stay unchanged.
  const Image sentinel = out;
  KIMIA_REQUIRE(kimia::enhanceQuality(ok, options, 8, out, error) ==
                QualityEnhanceStatus::BudgetExceeded);
  KIMIA_REQUIRE(out.pixels == sentinel.pixels);
  KIMIA_REQUIRE(kimia::qualityEnhancePeak(2.0f) == 0.0);
}

KIMIA_TEST(qenhance_sharpness_knob) {
  const Image input = makeStep(16, 9, 3, 40, 200);
  const Image mild = enhance(input, 0.0f);
  const Image strong = enhance(input, 1.0f);
  KIMIA_REQUIRE(mild.pixels != strong.pixels);
  // Stronger sharpness overshoots the edge more: compare the pixel just left
  // of the step (below the left level for a bright right side).
  const i32 x = input.width / 2 - 1;
  const i32 y = input.height / 2;
  KIMIA_REQUIRE(mild.at(x, y)[0] < 40);       // dark side darkened...
  KIMIA_REQUIRE(strong.at(x, y)[0] < mild.at(x, y)[0]);
  // ...and the bright side brightened (clamped, no wraparound).
  KIMIA_REQUIRE(mild.at(x + 1, y)[0] > 200);
  KIMIA_REQUIRE(strong.at(x + 1, y)[0] >= mild.at(x + 1, y)[0]);
  KIMIA_REQUIRE(strong.at(x + 1, y)[0] <= 255);
  // Peak curve: 0 -> -1/8, 1 -> -1/5 (the FidelityFX CasSetup mapping).
  KIMIA_REQUIRE(kimia::test::near(kimia::qualityEnhancePeak(0.0f), -0.125, 1e-12));
  KIMIA_REQUIRE(kimia::test::near(kimia::qualityEnhancePeak(1.0f), -0.2, 1e-12));
  KIMIA_REQUIRE(kimia::test::near(kimia::qualityEnhancePeak(0.5f), -1.0 / 6.5, 1e-12));
}
