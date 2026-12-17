// Opt-in image pipeline tests (`imagepipe_`): canonical mip chain (byte
// compatibility with the legacy encoder chains, sRGB/premultiplied/normal
// handling), real resizing (bit-exact triangle upscale parity with
// enlargeImageBilinear), and the level-by-level encoder bridge (layout,
// validation, gates). Transfer-function anchors are pinned against the IEC
// 61966-2-1 formula; the crosscheck tool additionally compares against
// stb_image_resize2 (see the report).

#include <kimia/ImagePipeline.h>
#include <kimia/ImageResize.h>
#include <kimia/Bc7.h>
#include <kimia/Etc2.h>
#include <kimia/TextureUpload.h>
#include <kimia_test.h>

#include <array>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace {

using kimia::Image;
using kimia::ImageColorSpace;
using kimia::ImageContentKind;
using kimia::MipChainOptions;
using kimia::ResizeFilter;
using kimia::ResizeOptions;
using kimia::LevelEncodeOptions;
using kimia::PipelineEncodeStatus;
using kimia::UploadFormat;
using kimia::UploadPlan;

#define CHECK(expr) KIMIA_REQUIRE(expr)
#define CHECK_EQ(a, b) KIMIA_REQUIRE((a) == (b))

Image makeImage(kimia::i32 width, kimia::i32 height, kimia::i32 channels,
                const std::vector<kimia::u8>& pixels) {
  Image image;
  image.width = width;
  image.height = height;
  image.channels = channels;
  image.pixels = pixels;
  return image;
}

// Deterministic pseudo-random image (used where structure would hide bugs).
Image randomImage(kimia::i32 width, kimia::i32 height, kimia::i32 channels) {
  Image image;
  image.width = width;
  image.height = height;
  image.channels = channels;
  image.pixels.resize(static_cast<kimia::usize>(width) * static_cast<kimia::usize>(height) *
                      static_cast<kimia::usize>(channels));
  kimia::u32 state = 12345U;
  for (kimia::u8& value : image.pixels) {
    state = state * 1664525U + 1013904223U;
    value = static_cast<kimia::u8>((state >> 24) & 0xFFU);
  }
  return image;
}

bool sameBytes(const std::vector<kimia::u8>& a, const std::vector<kimia::u8>& b) {
  return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size()) == 0;
}

}  // namespace

KIMIA_TEST(imagepipe_srgb_transfer_anchors) {
  // IEC 61966-2-1 anchors (hand-evaluated from the piecewise formula).
  CHECK(kimia::test::near(kimia::srgbByteToLinear(0U), 0.0));
  CHECK(kimia::test::near(kimia::srgbByteToLinear(255U), 1.0));
  CHECK(kimia::test::near(kimia::srgbByteToLinear(128U), 0.2158605, 1e-6));
  CHECK_EQ(kimia::linearToSrgbByte(0.0), 0U);
  CHECK_EQ(kimia::linearToSrgbByte(1.0), 255U);
  CHECK_EQ(kimia::linearToSrgbByte(0.5), 188U);  // 1.055*0.5^(1/2.4)-0.055 = 0.735357 -> 187.52
  // Round-trip is near-identity and monotonic.
  for (int v = 0; v < 256; v += 17) {
    const kimia::u8 back = kimia::linearToSrgbByte(kimia::srgbByteToLinear(
        static_cast<kimia::u8>(v)));
    CHECK(std::abs(back - v) <= 1);
  }
}

KIMIA_TEST(imagepipe_default_mips_match_legacy_chains) {
  // The default chain (Linear byte box) must be byte-identical to the built-in
  // ETC2/BC7 chain encoders — the unification pin.
  const Image base = randomImage(16, 8, 3);
  MipChainOptions options;
  std::vector<Image> levels;
  std::string error;
  CHECK(kimia::buildMipChain(base, options, 64U * 1024U * 1024U, levels, error));
  CHECK_EQ(levels.size(), 5U);  // 16x8 -> ... -> 1x1

  LevelEncodeOptions encodeOptions;
  UploadPlan viaPipeline;
  CHECK_EQ(kimia::encodeTextureLevels(levels, UploadFormat::Etc2Rgb, encodeOptions, viaPipeline),
           PipelineEncodeStatus::Success);

  kimia::Etc2Options chainOptions;
  chainOptions.maxMeanSquaredError = 1e9;  // random noise: gates off for the pin
  chainOptions.maxChannelError = 255U;
  kimia::Etc2MipChain chain;
  kimia::Etc2Quality quality;
  CHECK_EQ(kimia::encodeEtc2RgbMipChain(base, chainOptions, chain, quality),
           kimia::Etc2Status::Success);
  std::vector<kimia::u8> legacyBytes;
  for (const kimia::Etc2Image& level : chain.levels)
    legacyBytes.insert(legacyBytes.end(), level.blocks.begin(), level.blocks.end());
  CHECK_EQ(viaPipeline.bytes.size(), legacyBytes.size());
  CHECK(sameBytes(viaPipeline.bytes, legacyBytes));

  // Same pin for the BC7 chain (3-channel content -> the RGB variant on both
  // sides of the comparison).
  UploadPlan viaPipelineBc7;
  CHECK_EQ(kimia::encodeTextureLevels(levels, UploadFormat::Bc7Rgba, encodeOptions, viaPipelineBc7),
           PipelineEncodeStatus::Success);
  kimia::Bc7Options bc7Options;
  bc7Options.maxMeanSquaredError = 1e9;
  bc7Options.maxChannelError = 255U;
  kimia::Bc7MipChain bc7Chain;
  kimia::Bc7Quality bc7Quality;
  CHECK_EQ(kimia::encodeBc7RgbMipChain(base, bc7Options, bc7Chain, bc7Quality),
           kimia::Bc7Status::Success);
  std::vector<kimia::u8> bc7LegacyBytes;
  for (const kimia::Bc7Image& level : bc7Chain.levels)
    bc7LegacyBytes.insert(bc7LegacyBytes.end(), level.blocks.begin(), level.blocks.end());
  CHECK(sameBytes(viaPipelineBc7.bytes, bc7LegacyBytes));
}

KIMIA_TEST(imagepipe_srgb_mips_average_linear_light) {
  // Half black / half white: byte-wise box gives 128; linear-light averaging
  // gives sRGB(0.5) = 188 (the anchor pinned above).
  const Image base = makeImage(2, 1, 3, {0U, 0U, 0U, 255U, 255U, 255U});
  MipChainOptions options;
  std::vector<Image> chain;
  std::string error;
  CHECK(kimia::buildMipChain(base, options, 1024U, chain, error));
  CHECK_EQ(chain[1].pixels[0], 128U);

  options.colorSpace = ImageColorSpace::Srgb;
  std::vector<Image> srgbChain;
  CHECK(kimia::buildMipChain(base, options, 1024U, srgbChain, error));
  CHECK_EQ(srgbChain[1].pixels[0], 188U);
  CHECK_EQ(srgbChain[1].pixels[1], 188U);
  CHECK_EQ(srgbChain[1].pixels[2], 188U);
}

KIMIA_TEST(imagepipe_premultiplied_alpha_mips) {
  // Opaque white next to fully transparent black: straight filtering drags the
  // colour to grey; premultiplied filtering keeps white and only blends the
  // coverage.
  const Image base = makeImage(2, 1, 4, {255U, 255U, 255U, 255U, 0U, 0U, 0U, 0U});
  MipChainOptions options;
  std::vector<Image> chain;
  std::string error;
  CHECK(kimia::buildMipChain(base, options, 1024U, chain, error));
  CHECK_EQ(chain[1].pixels[0], 128U);  // straight: grey
  CHECK_EQ(chain[1].pixels[3], 128U);

  options.premultiplyAlpha = true;
  std::vector<Image> premultiplied;
  CHECK(kimia::buildMipChain(base, options, 1024U, premultiplied, error));
  CHECK_EQ(premultiplied[1].pixels[0], 255U);  // colour preserved
  CHECK_EQ(premultiplied[1].pixels[1], 255U);
  CHECK_EQ(premultiplied[1].pixels[2], 255U);
  CHECK_EQ(premultiplied[1].pixels[3], 128U);  // coverage blended
}

KIMIA_TEST(imagepipe_normal_map_filtering) {
  // +X normal next to +Z normal: averaged vector (0.5, 0, 0.5).
  const Image base = makeImage(2, 1, 3, {255U, 128U, 128U, 128U, 128U, 255U});
  MipChainOptions options;
  options.content = ImageContentKind::NormalMap;
  std::vector<Image> chain;
  std::string error;
  CHECK(kimia::buildMipChain(base, options, 1024U, chain, error));
  // Renormalized (0.7071, 0, 0.7071) -> (218, 128, 218).
  CHECK_EQ(chain[1].pixels[0], 218U);
  CHECK_EQ(chain[1].pixels[1], 128U);
  CHECK_EQ(chain[1].pixels[2], 218U);

  options.reconstructNormalZ = true;
  std::vector<Image> reconstructed;
  CHECK(kimia::buildMipChain(base, options, 1024U, reconstructed, error));
  // Z rebuilt from the averaged vector (0.50196, 0.00392, 0.50196):
  // (192, 128, 238) after renormalization.
  CHECK_EQ(reconstructed[1].pixels[0], 192U);
  CHECK_EQ(reconstructed[1].pixels[1], 128U);
  CHECK_EQ(reconstructed[1].pixels[2], 238U);

  // Normal maps reject the colour-space/alpha options outright.
  options.reconstructNormalZ = false;
  options.colorSpace = ImageColorSpace::Srgb;
  std::vector<Image> rejected;
  CHECK(!kimia::buildMipChain(base, options, 1024U, rejected, error));
  options.colorSpace = ImageColorSpace::Linear;
  options.premultiplyAlpha = true;
  CHECK(!kimia::buildMipChain(base, options, 1024U, rejected, error));
}

KIMIA_TEST(imagepipe_resize_box_downscale) {
  // 4x4 -> 2x2 exact-ratio box: each cell averages its 2x2 quadrant. All
  // channels carry the same scalar so the checks read one value per texel.
  std::vector<kimia::u8> pixels(4U * 4U * 3U);
  const std::array<kimia::u8, 16> scalars = {10U, 20U, 30U, 40U, 50U, 60U, 70U, 80U,
                                             90U, 100U, 110U, 120U, 130U, 140U, 150U, 160U};
  for (kimia::usize i = 0; i < 16U; ++i) {
    pixels[i * 3U + 0U] = scalars[i];
    pixels[i * 3U + 1U] = scalars[i];
    pixels[i * 3U + 2U] = scalars[i];
  }
  const Image base = makeImage(4, 4, 3, pixels);
  Image resized;
  std::string error;
  CHECK(kimia::resizeImage(base, 2, 2, ResizeFilter::BoxExact, ResizeOptions(), 1024U, resized,
                           error));
  CHECK_EQ(resized.width, 2);
  CHECK_EQ(resized.pixels.size(), 12U);
  CHECK_EQ(resized.pixels[0], 35U);   // (10+20+50+60)/4
  CHECK_EQ(resized.pixels[3], 55U);   // (30+40+70+80)/4
  CHECK_EQ(resized.pixels[6], 115U);  // (90+100+130+140)/4
  CHECK_EQ(resized.pixels[9], 135U);  // (110+120+150+160)/4

  // Odd shrink keeps every texel (exact-ratio rule): 5x1 -> 2x1.
  std::vector<kimia::u8> oddPixels(5U * 3U, 0U);
  for (kimia::usize i = 3U; i < 5U; ++i) {
    oddPixels[i * 3U + 0U] = 255U;
    oddPixels[i * 3U + 1U] = 255U;
    oddPixels[i * 3U + 2U] = 255U;
  }
  const Image odd = makeImage(5, 1, 3, oddPixels);
  CHECK(kimia::resizeImage(odd, 2, 1, ResizeFilter::BoxExact, ResizeOptions(), 1024U, resized,
                           error));
  CHECK_EQ(resized.pixels[0], 0U);   // [0, 2) -> 0
  CHECK_EQ(resized.pixels[3], 170U); // [2, 5) -> (0+255+255)/3 = 170
}

KIMIA_TEST(imagepipe_resize_triangle_upscale_matches_bilinear) {
  // Triangle enlargement must be bit-exact with the existing enlargeImageBilinear.
  const Image base = randomImage(5, 3, 4);
  Image mine;
  Image theirs;
  std::string error;
  CHECK(kimia::resizeImage(base, 11, 7, ResizeFilter::Triangle, ResizeOptions(), 1024U * 1024U,
                           mine, error));
  CHECK(kimia::enlargeImageBilinear(base, 11, 7, 1024U * 1024U, theirs, error));
  CHECK(sameBytes(mine.pixels, theirs.pixels));

  const Image rgb = randomImage(7, 5, 3);
  CHECK(kimia::resizeImage(rgb, 23, 23, ResizeFilter::Triangle, ResizeOptions(), 1024U * 1024U,
                           mine, error));
  CHECK(kimia::enlargeImageBilinear(rgb, 23, 23, 1024U * 1024U, theirs, error));
  CHECK(sameBytes(mine.pixels, theirs.pixels));
}

KIMIA_TEST(imagepipe_resize_triangle_downscale_properties) {
  // Constant image survives any resize exactly.
  Image constant;
  constant.width = 8;
  constant.height = 8;
  constant.channels = 3;
  constant.pixels.assign(8U * 8U * 3U, 0U);
  for (kimia::usize i = 0; i < 8U * 8U; ++i) {
    constant.pixels[i * 3U + 0U] = 230U;
    constant.pixels[i * 3U + 1U] = 40U;
    constant.pixels[i * 3U + 2U] = 90U;
  }
  Image resized;
  std::string error;
  CHECK(kimia::resizeImage(constant, 3, 3, ResizeFilter::Triangle, ResizeOptions(), 1024U, resized,
                           error));
  for (kimia::usize i = 0; i < resized.pixels.size(); i += 3U) {
    CHECK_EQ(resized.pixels[i], 230U);
    CHECK_EQ(resized.pixels[i + 1U], 40U);
    CHECK_EQ(resized.pixels[i + 2U], 90U);
  }
  // Equal size is an identity for both filters.
  const Image base = randomImage(6, 4, 3);
  CHECK(kimia::resizeImage(base, 6, 4, ResizeFilter::Triangle, ResizeOptions(), 1024U * 1024U,
                           resized, error));
  CHECK(sameBytes(resized.pixels, base.pixels));
  CHECK(kimia::resizeImage(base, 6, 4, ResizeFilter::BoxExact, ResizeOptions(), 1024U * 1024U,
                           resized, error));
  CHECK(sameBytes(resized.pixels, base.pixels));
}

KIMIA_TEST(imagepipe_resize_validation_and_aliasing) {
  const Image base = randomImage(4, 4, 4);
  Image resized;
  std::string error;

  // BoxExact refuses to enlarge.
  CHECK(!kimia::resizeImage(base, 8, 8, ResizeFilter::BoxExact, ResizeOptions(), 1024U * 1024U,
                            resized, error));
  CHECK(kimia::test::contains(error, "BoxExact"));
  // premultiplyAlpha requires RGBA.
  const Image rgb = randomImage(4, 4, 3);
  CHECK(!kimia::resizeImage(rgb, 2, 2, ResizeFilter::BoxExact, [&] {
    ResizeOptions options;
    options.premultiplyAlpha = true;
    return options;
  }(), 1024U * 1024U, resized, error));
  // Budget.
  CHECK(!kimia::resizeImage(base, 2, 2, ResizeFilter::BoxExact, ResizeOptions(), 4U, resized,
                            error));
  // Transactional: out unchanged after a failure.
  CHECK(resized.pixels.empty());

  // Aliasing (in-place) works.
  Image inPlace = randomImage(4, 4, 3);
  const std::vector<kimia::u8> original = inPlace.pixels;
  CHECK(kimia::resizeImage(inPlace, 8, 8, ResizeFilter::Triangle, ResizeOptions(),
                           1024U * 1024U, inPlace, error));
  CHECK_EQ(inPlace.width, 8);
  CHECK(inPlace.pixels != original);
}

KIMIA_TEST(imagepipe_chain_layout_and_budget) {
  const Image base = randomImage(16, 8, 3);
  MipChainOptions options;
  std::vector<Image> chain;
  std::string error;
  CHECK(kimia::buildMipChain(base, options, 64U * 1024U * 1024U, chain, error));
  CHECK_EQ(chain.size(), 5U);
  const std::array<int, 5> widths = {16, 8, 4, 2, 1};
  const std::array<int, 5> heights = {8, 4, 2, 1, 1};
  for (kimia::usize i = 0; i < chain.size(); ++i) {
    CHECK_EQ(chain[i].width, widths[static_cast<kimia::usize>(i)]);
    CHECK_EQ(chain[i].height, heights[static_cast<kimia::usize>(i)]);
  }
  CHECK(sameBytes(chain[0].pixels, base.pixels));

  // Budget failure leaves `out` untouched (transactional).
  std::vector<Image> untouched;
  untouched.push_back(base);
  CHECK(!kimia::buildMipChain(base, options, 16U, untouched, error));
  CHECK_EQ(untouched.size(), 1U);
}

KIMIA_TEST(imagepipe_encode_levels_bridge_layout) {
  const Image base = randomImage(16, 8, 3);
  MipChainOptions chainOptions;
  std::vector<Image> levels;
  std::string error;
  CHECK(kimia::buildMipChain(base, chainOptions, 64U * 1024U * 1024U, levels, error));

  LevelEncodeOptions encodeOptions;
  UploadPlan plan;
  CHECK_EQ(kimia::encodeTextureLevels(levels, UploadFormat::Bc7Rgba, encodeOptions, plan),
           PipelineEncodeStatus::Success);
  CHECK_EQ(plan.format, UploadFormat::Bc7Rgba);
  CHECK_EQ(plan.requested, UploadFormat::Bc7Rgba);
  CHECK(plan.fallbackReason == nullptr);
  CHECK_EQ(plan.levels.size(), 5U);
  kimia::usize cursor = 0;
  for (const kimia::UploadMipLevel& level : plan.levels) {
    CHECK_EQ(level.offset, cursor);
    CHECK_EQ(level.size, static_cast<kimia::usize>((level.width + 3) / 4) *
                             static_cast<kimia::usize>((level.height + 3) / 4) * 16U);
    cursor += level.size;
  }
  CHECK_EQ(cursor, plan.bytes.size());
  // Quality statistics describe level 0 (TextureUpload convention): identical
  // to a direct single-level encode of the base.
  kimia::Bc7Options directOptions;
  directOptions.maxMeanSquaredError = 1e9;  // random noise: gates off for the pin
  directOptions.maxChannelError = 255U;
  kimia::Bc7Image directImage;
  kimia::Bc7Quality directQuality;
  CHECK_EQ(kimia::encodeBc7Rgb(base, directOptions, directImage, directQuality),
           kimia::Bc7Status::Success);
  CHECK(kimia::test::near(plan.meanSquaredError, directQuality.meanSquaredError));
  CHECK_EQ(plan.maximumChannelError, directQuality.maximumChannelError);

  // The uncompressed format is a raw concatenation of the level images.
  UploadPlan rgba;
  CHECK_EQ(kimia::encodeTextureLevels(levels, UploadFormat::Rgba8Unorm, encodeOptions, rgba),
           PipelineEncodeStatus::Success);
  cursor = 0;
  for (const Image& level : levels) {
    CHECK(std::memcmp(rgba.bytes.data() + cursor, level.pixels.data(), level.pixels.size()) == 0);
    cursor += level.pixels.size();
  }
  CHECK_EQ(cursor, rgba.bytes.size());
  CHECK(kimia::test::near(rgba.meanSquaredError, 0.0));
}

KIMIA_TEST(imagepipe_encode_levels_validation) {
  const Image base = randomImage(8, 8, 3);
  std::vector<Image> levels = {base};
  LevelEncodeOptions encodeOptions;
  UploadPlan plan;

  CHECK_EQ(kimia::encodeTextureLevels(levels, UploadFormat::Etc2Rgba, encodeOptions, plan),
           PipelineEncodeStatus::InvalidInput);
  encodeOptions.needsAlpha = true;
  CHECK_EQ(kimia::encodeTextureLevels(levels, UploadFormat::Bc1Rgb, encodeOptions, plan),
           PipelineEncodeStatus::InvalidInput);
  CHECK_EQ(kimia::encodeTextureLevels(levels, UploadFormat::Etc2Rgb, encodeOptions, plan),
           PipelineEncodeStatus::InvalidInput);
  encodeOptions.needsAlpha = false;
  CHECK_EQ(kimia::encodeTextureLevels({}, UploadFormat::Rgba8Unorm, encodeOptions, plan),
           PipelineEncodeStatus::InvalidInput);

  // Transparent level with needsAlpha=false is rejected up front.
  Image transparent = randomImage(8, 8, 4);
  transparent.pixels[3U] = 7U;
  std::vector<Image> alphaLevels = {transparent};
  CHECK_EQ(kimia::encodeTextureLevels(alphaLevels, UploadFormat::AstcLdr4x4, encodeOptions, plan),
           PipelineEncodeStatus::InvalidInput);
  encodeOptions.needsAlpha = true;
  CHECK_EQ(kimia::encodeTextureLevels(alphaLevels, UploadFormat::AstcLdr4x4, encodeOptions, plan),
           PipelineEncodeStatus::Success);
}

KIMIA_TEST(imagepipe_encode_levels_gates) {
  const Image base = randomImage(8, 8, 3);
  std::vector<Image> levels = {base};

  LevelEncodeOptions budgetOptions;
  budgetOptions.maxOutputBytes = 4;
  UploadPlan plan;
  CHECK_EQ(kimia::encodeTextureLevels(levels, UploadFormat::Bc1Rgb, budgetOptions, plan),
           PipelineEncodeStatus::BudgetExceeded);
  CHECK(plan.bytes.empty());  // transactional

  LevelEncodeOptions gateOptions;
  gateOptions.maxMeanSquaredError = 0.0;
  gateOptions.maxChannelError = 0;
  CHECK_EQ(kimia::encodeTextureLevels(levels, UploadFormat::Bc7Rgba, gateOptions, plan),
           PipelineEncodeStatus::QualityRejected);
  CHECK(plan.bytes.empty());
}

KIMIA_TEST(imagepipe_deterministic_output) {
  const Image base = randomImage(20, 12, 4);
  MipChainOptions chainOptions;
  chainOptions.colorSpace = ImageColorSpace::Srgb;
  chainOptions.premultiplyAlpha = true;
  std::vector<Image> first;
  std::vector<Image> second;
  std::string error;
  CHECK(kimia::buildMipChain(base, chainOptions, 64U * 1024U * 1024U, first, error));
  CHECK(kimia::buildMipChain(base, chainOptions, 64U * 1024U * 1024U, second, error));
  CHECK_EQ(first.size(), second.size());
  for (kimia::usize i = 0; i < first.size(); ++i) CHECK(sameBytes(first[i].pixels, second[i].pixels));

  LevelEncodeOptions encodeOptions;
  encodeOptions.needsAlpha = true;
  UploadPlan planA;
  UploadPlan planB;
  CHECK_EQ(kimia::encodeTextureLevels(first, UploadFormat::AstcLdr4x4, encodeOptions, planA),
           PipelineEncodeStatus::Success);
  CHECK_EQ(kimia::encodeTextureLevels(second, UploadFormat::AstcLdr4x4, encodeOptions, planB),
           PipelineEncodeStatus::Success);
  CHECK(sameBytes(planA.bytes, planB.bytes));
}
