// Opt-in GPU upload preparation tests (`upload_`): capability query rules per
// backend, the per-backend fallback chain (quality-first, alpha rules),
// payload layout, budget/quality gates, determinism. GPU capability claims are
// validated against vk.xml/gles.xml outside this suite (see the report).

#include <kimia/Astc.h>
#include <kimia/Bc1.h>
#include <kimia/Bc7.h>
#include <kimia/Etc2.h>
#include <kimia/TextureUpload.h>
#include <kimia_test.h>

#include <array>
#include <cstring>
#include <string>
#include <vector>

namespace {

using kimia::Image;
using kimia::UploadFormat;
using kimia::UploadOptions;
using kimia::UploadPlan;
using kimia::UploadStatus;

#define CHECK(expr) KIMIA_REQUIRE(expr)
#define CHECK_EQ(a, b) KIMIA_REQUIRE((a) == (b))

Image solidImage(kimia::i32 width, kimia::i32 height, kimia::u8 r, kimia::u8 g, kimia::u8 b,
                 bool withAlpha) {
  Image image;
  image.width = width;
  image.height = height;
  image.channels = withAlpha ? 4 : 3;
  const kimia::usize pixels = static_cast<kimia::usize>(width) * static_cast<kimia::usize>(height);
  image.pixels.assign(pixels * static_cast<kimia::usize>(image.channels), 0U);
  for (kimia::usize i = 0; i < pixels; ++i) {
    image.pixels[i * static_cast<kimia::usize>(image.channels) + 0U] = r;
    image.pixels[i * static_cast<kimia::usize>(image.channels) + 1U] = g;
    image.pixels[i * static_cast<kimia::usize>(image.channels) + 2U] = b;
    if (withAlpha) image.pixels[i * 4U + 3U] = 255U;
  }
  return image;
}

Image noiseImage(kimia::i32 width, kimia::i32 height, bool withAlpha) {
  Image image;
  image.width = width;
  image.height = height;
  image.channels = withAlpha ? 4 : 3;
  const kimia::usize pixels = static_cast<kimia::usize>(width) * static_cast<kimia::usize>(height);
  image.pixels.resize(pixels * static_cast<kimia::usize>(image.channels));
  kimia::u32 state = 0x9E3779B9U;
  for (kimia::u8& value : image.pixels) {
    state = state * 1664525U + 1013904223U;
    value = static_cast<kimia::u8>((state >> 24) & 0xFFU);
  }
  if (withAlpha) {
    for (kimia::usize i = 0; i < pixels; ++i) image.pixels[i * 4U + 3U] = 255U;
  }
  return image;
}

kimia::GpuTextureCaps allCaps() {
  kimia::GpuDeviceFacts facts;
  facts.apiMajor = 3;
  facts.apiMinor = 2;
  facts.etc2Feature = facts.astcLdrFeature = facts.bcFeature = facts.bc7Feature = true;
  facts.maxTextureSize = 4096;
  return kimia::queryTextureCaps(kimia::GpuBackend::Vulkan, facts);
}

}  // namespace

KIMIA_TEST(upload_caps_vulkan_feature_bits) {
  kimia::GpuDeviceFacts facts;
  facts.apiMajor = 1;
  facts.apiMinor = 2;
  const kimia::GpuTextureCaps none = kimia::queryTextureCaps(kimia::GpuBackend::Vulkan, facts);
  CHECK(none.rgba8);
  CHECK(!none.bc1 && !none.bc7 && !none.etc2Rgb && !none.etc2Rgba && !none.astcLdr4x4);

  facts.etc2Feature = true;
  const kimia::GpuTextureCaps etc2 = kimia::queryTextureCaps(kimia::GpuBackend::Vulkan, facts);
  CHECK(etc2.etc2Rgb && etc2.etc2Rgba);
  CHECK(!etc2.bc1 && !etc2.astcLdr4x4);

  // BC family is all-or-nothing: the single textureCompressionBC bit enables
  // BC1 and BC7 together.
  facts.bcFeature = true;
  facts.astcLdrFeature = true;
  const kimia::GpuTextureCaps full = kimia::queryTextureCaps(kimia::GpuBackend::Vulkan, facts);
  CHECK(full.bc1 && full.bc7 && full.astcLdr4x4);
}

KIMIA_TEST(upload_caps_gles3_mandatory_etc2_no_bc7) {
  kimia::GpuDeviceFacts facts;
  facts.apiMajor = 3;
  facts.apiMinor = 0;
  const kimia::GpuTextureCaps caps = kimia::queryTextureCaps(kimia::GpuBackend::OpenGlEs3, facts);
  // ETC2/EAC is mandatory in GLES 3.0 even without any extension flag.
  CHECK(caps.etc2Rgb && caps.etc2Rgba);
  CHECK(!caps.astcLdr4x4 && !caps.bc1);
  CHECK(!caps.bc7);  // no BC7 on any ES version

  facts.astcLdrFeature = true;
  facts.bcFeature = true;
  const kimia::GpuTextureCaps exts = kimia::queryTextureCaps(kimia::GpuBackend::OpenGlEs3, facts);
  CHECK(exts.astcLdr4x4 && exts.bc1);
  CHECK(!exts.bc7);
}

KIMIA_TEST(upload_caps_gl4_and_metal_rules) {
  kimia::GpuDeviceFacts facts;
  facts.apiMajor = 4;
  facts.apiMinor = 6;
  facts.bcFeature = facts.bc7Feature = true;
  const kimia::GpuTextureCaps gl4 = kimia::queryTextureCaps(kimia::GpuBackend::OpenGl4, facts);
  CHECK(gl4.bc1 && gl4.bc7);
  CHECK(!gl4.etc2Rgb && !gl4.astcLdr4x4);  // only with their own flags

  facts.etc2Feature = facts.astcLdrFeature = true;
  const kimia::GpuTextureCaps gl4all = kimia::queryTextureCaps(kimia::GpuBackend::OpenGl4, facts);
  CHECK(gl4all.etc2Rgb && gl4all.astcLdr4x4);

  // Metal is a passthrough of the API's own answers.
  kimia::GpuDeviceFacts metalFacts;
  metalFacts.bcFeature = true;
  metalFacts.astcLdrFeature = true;
  const kimia::GpuTextureCaps metal =
      kimia::queryTextureCaps(kimia::GpuBackend::Metal, metalFacts);
  CHECK(metal.bc1 && metal.astcLdr4x4 && !metal.bc7 && !metal.etc2Rgb);
}

KIMIA_TEST(upload_caps_d3d11_feature_levels) {
  kimia::GpuDeviceFacts facts;
  facts.d3dFeatureLevel = 0x9100;  // 9.1 — conservative: no BC
  kimia::GpuTextureCaps caps = kimia::queryTextureCaps(kimia::GpuBackend::D3D11, facts);
  CHECK(!caps.bc1 && !caps.bc7);
  CHECK(!caps.etc2Rgb && !caps.etc2Rgba && !caps.astcLdr4x4);  // never on D3D11

  facts.d3dFeatureLevel = 0xA000;  // 10.0
  caps = kimia::queryTextureCaps(kimia::GpuBackend::D3D11, facts);
  CHECK(caps.bc1 && !caps.bc7);

  facts.d3dFeatureLevel = 0xB000;  // 11.0
  caps = kimia::queryTextureCaps(kimia::GpuBackend::D3D11, facts);
  CHECK(caps.bc1 && caps.bc7);

  facts.d3dFeatureLevel = 0xC100;  // 12.1
  caps = kimia::queryTextureCaps(kimia::GpuBackend::D3D11, facts);
  CHECK(caps.bc1 && caps.bc7);
}

KIMIA_TEST(upload_caps_software_supports_everything) {
  const kimia::GpuTextureCaps caps =
      kimia::queryTextureCaps(kimia::GpuBackend::Software, kimia::GpuDeviceFacts{});
  CHECK(caps.rgba8 && caps.bc1 && caps.bc7 && caps.etc2Rgb && caps.etc2Rgba && caps.astcLdr4x4);
}

KIMIA_TEST(upload_fallback_prefers_quality_per_caps) {
  const Image image = solidImage(8, 8, 200U, 40U, 120U, false);
  const std::array<kimia::GpuTextureCaps, 4> capsList = {
      allCaps(),                          // -> astc
      [] { kimia::GpuTextureCaps c; c.bc1 = c.bc7 = true; return c; }(),  // -> bc7
      [] { kimia::GpuTextureCaps c; c.bc1 = true; return c; }(),         // -> bc1
      kimia::GpuTextureCaps{},                                            // -> rgba8
  };
  const std::array<UploadFormat, 4> expected = {
      UploadFormat::AstcLdr4x4, UploadFormat::Bc7Rgba, UploadFormat::Bc1Rgb,
      UploadFormat::Rgba8Unorm};
  for (kimia::usize i = 0; i < capsList.size(); ++i) {
    UploadOptions options;
    UploadPlan plan;
    CHECK_EQ(kimia::prepareTextureUpload(image, capsList[i], options, plan), UploadStatus::Success);
    CHECK_EQ(plan.format, expected[i]);
    CHECK_EQ(plan.requested, UploadFormat::AstcLdr4x4);
    if (plan.format == UploadFormat::AstcLdr4x4) {
      CHECK(plan.fallbackReason == nullptr);
    } else {
      CHECK(plan.fallbackReason != nullptr);
    }
  }
}

KIMIA_TEST(upload_alpha_chain_skips_etc2_and_bc1) {
  Image image = solidImage(8, 8, 10U, 20U, 30U, true);
  image.pixels[3U] = 128U;  // meaningful alpha
  UploadOptions options;
  options.needsAlpha = true;

  // BC1-only caps cannot carry alpha -> uncompressed.
  kimia::GpuTextureCaps bc1Only;
  bc1Only.bc1 = true;
  UploadPlan plan;
  CHECK_EQ(kimia::prepareTextureUpload(image, bc1Only, options, plan), UploadStatus::Success);
  CHECK_EQ(plan.format, UploadFormat::Rgba8Unorm);

  // ETC2-only caps cannot carry alpha (RGB-only encoder) -> uncompressed.
  kimia::GpuTextureCaps etc2Only;
  etc2Only.etc2Rgb = etc2Only.etc2Rgba = true;
  CHECK_EQ(kimia::prepareTextureUpload(image, etc2Only, options, plan), UploadStatus::Success);
  CHECK_EQ(plan.format, UploadFormat::Rgba8Unorm);

  // BC1+BC7 -> BC7 (never BC1).
  kimia::GpuTextureCaps bc;
  bc.bc1 = bc.bc7 = true;
  CHECK_EQ(kimia::prepareTextureUpload(image, bc, options, plan), UploadStatus::Success);
  CHECK_EQ(plan.format, UploadFormat::Bc7Rgba);

  // Everything -> ASTC (which can carry alpha).
  CHECK_EQ(kimia::prepareTextureUpload(image, allCaps(), options, plan), UploadStatus::Success);
  CHECK_EQ(plan.format, UploadFormat::AstcLdr4x4);
}

KIMIA_TEST(upload_preferred_pins_chain_start) {
  const Image image = solidImage(8, 8, 200U, 40U, 120U, false);
  UploadOptions options;
  options.preferred = UploadFormat::Bc7Rgba;
  UploadPlan plan;
  CHECK_EQ(kimia::prepareTextureUpload(image, allCaps(), options, plan), UploadStatus::Success);
  CHECK_EQ(plan.format, UploadFormat::Bc7Rgba);
  CHECK(plan.fallbackReason == nullptr);  // first entry used

  // Preferred but unsupported -> falls through with the reason.
  options.preferred = UploadFormat::Etc2Rgb;
  kimia::GpuTextureCaps bcOnly;
  bcOnly.bc1 = bcOnly.bc7 = true;
  CHECK_EQ(kimia::prepareTextureUpload(image, bcOnly, options, plan), UploadStatus::Success);
  CHECK_EQ(plan.format, UploadFormat::Bc7Rgba);
  CHECK(plan.fallbackReason != nullptr);
  CHECK(std::strcmp(plan.fallbackReason, "unsupported by caps") == 0);

  // Rejections up front.
  options.preferred = UploadFormat::Bc1Rgb;
  options.needsAlpha = true;
  Image alpha = solidImage(8, 8, 1U, 2U, 3U, true);
  alpha.pixels[3U] = 7U;
  CHECK_EQ(kimia::prepareTextureUpload(alpha, allCaps(), options, plan), UploadStatus::InvalidInput);
  options.needsAlpha = false;
  options.preferred = UploadFormat::Etc2Rgba;
  CHECK_EQ(kimia::prepareTextureUpload(image, allCaps(), options, plan), UploadStatus::InvalidInput);
}

KIMIA_TEST(upload_payload_matches_direct_encoder) {
  const Image image = solidImage(8, 8, 200U, 40U, 120U, false);
  UploadOptions options;
  UploadPlan plan;
  CHECK_EQ(kimia::prepareTextureUpload(image, allCaps(), options, plan), UploadStatus::Success);
  CHECK_EQ(plan.format, UploadFormat::AstcLdr4x4);
  CHECK_EQ(plan.levels.size(), 1U);
  CHECK_EQ(plan.levels[0].width, 8);
  CHECK_EQ(plan.levels[0].height, 8);

  // The plan payload is exactly what a direct encoder call produces.
  kimia::AstcOptions astcOptions;
  kimia::AstcImage encoded;
  kimia::AstcQuality quality;
  CHECK_EQ(kimia::encodeAstcRgb(image, astcOptions, encoded, quality), kimia::AstcStatus::Success);
  CHECK_EQ(plan.bytes.size(), encoded.blocks.size());
  CHECK(std::memcmp(plan.bytes.data(), encoded.blocks.data(), plan.bytes.size()) == 0);

  // The uncompressed terminal copies the source exactly.
  kimia::GpuTextureCaps none;
  UploadPlan rgba;
  CHECK_EQ(kimia::prepareTextureUpload(image, none, options, rgba), UploadStatus::Success);
  CHECK_EQ(rgba.format, UploadFormat::Rgba8Unorm);
  CHECK_EQ(rgba.bytes.size(), image.pixels.size());
  CHECK(std::memcmp(rgba.bytes.data(), image.pixels.data(), rgba.bytes.size()) == 0);
  CHECK(kimia::test::near(rgba.meanSquaredError, 0.0));
}

KIMIA_TEST(upload_mips_levels_and_layout) {
  const Image image = solidImage(16, 8, 60U, 120U, 180U, false);
  UploadOptions options;
  options.generateMips = true;
  UploadPlan plan;
  CHECK_EQ(kimia::prepareTextureUpload(image, allCaps(), options, plan), UploadStatus::Success);
  CHECK_EQ(plan.levels.size(), 5U);  // 16x8, 8x4, 4x2, 2x1, 1x1
  const std::array<int, 5> widths = {16, 8, 4, 2, 1};
  const std::array<int, 5> heights = {8, 4, 2, 1, 1};
  kimia::usize cursor = 0;
  for (kimia::usize i = 0; i < plan.levels.size(); ++i) {
    CHECK_EQ(plan.levels[i].width, widths[static_cast<kimia::usize>(i)]);
    CHECK_EQ(plan.levels[i].height, heights[static_cast<kimia::usize>(i)]);
    CHECK_EQ(plan.levels[i].offset, cursor);
    cursor += plan.levels[i].size;
  }
  CHECK_EQ(cursor, plan.bytes.size());

  // RGBA8 mips follow the same layout.
  kimia::GpuTextureCaps none;
  UploadPlan rgba;
  CHECK_EQ(kimia::prepareTextureUpload(image, none, options, rgba), UploadStatus::Success);
  CHECK_EQ(rgba.levels.size(), 5U);
  CHECK_EQ(rgba.levels[0].size, image.pixels.size());
  cursor = 0;
  for (const kimia::UploadMipLevel& level : rgba.levels) {
    CHECK_EQ(level.offset, cursor);
    cursor += level.size;
    CHECK_EQ(static_cast<kimia::usize>(level.width) * static_cast<kimia::usize>(level.height) *
                 3U,
             level.size);
  }
  CHECK_EQ(cursor, rgba.bytes.size());
}

KIMIA_TEST(upload_budget_and_transactional) {
  const Image image = solidImage(64, 64, 200U, 40U, 120U, false);
  UploadOptions options;
  options.maxOutputBytes = 64;  // far below any compressed payload here
  UploadPlan plan;
  CHECK_EQ(kimia::prepareTextureUpload(image, allCaps(), options, plan), UploadStatus::BudgetExceeded);
  CHECK(plan.bytes.empty());  // unchanged
  CHECK(plan.levels.empty());

  options.maxOutputBytes = 0;
  CHECK_EQ(kimia::prepareTextureUpload(image, allCaps(), options, plan), UploadStatus::BudgetExceeded);
}

KIMIA_TEST(upload_quality_gate_falls_through) {
  // Two-dimensional chaotic content is the documented hard case: the gate
  // rejects the compressed candidates and the chain lands on RGBA8.
  const Image image = noiseImage(16, 16, false);
  UploadOptions options;
  options.enforceQualityGate = true;
  options.maxMeanSquaredError = 1.0;
  options.maxChannelError = 1;
  UploadPlan plan;
  CHECK_EQ(kimia::prepareTextureUpload(image, allCaps(), options, plan), UploadStatus::Success);
  CHECK_EQ(plan.format, UploadFormat::Rgba8Unorm);
  CHECK(plan.fallbackReason != nullptr);
  CHECK(std::strcmp(plan.fallbackReason, "quality gate") == 0);
}

KIMIA_TEST(upload_input_validation) {
  UploadOptions options;
  UploadPlan plan;

  // Transparency present but needsAlpha not set -> rejected up front.
  Image transparent = solidImage(8, 8, 1U, 2U, 3U, true);
  transparent.pixels[3U] = 200U;
  CHECK_EQ(kimia::prepareTextureUpload(transparent, allCaps(), options, plan),
           UploadStatus::InvalidInput);
  options.needsAlpha = true;
  CHECK_EQ(kimia::prepareTextureUpload(transparent, allCaps(), options, plan), UploadStatus::Success);
  options.needsAlpha = false;

  // Dimensions must fit the reported device limit.
  const Image large = solidImage(64, 32, 1U, 2U, 3U, false);
  kimia::GpuTextureCaps small = allCaps();
  small.maxTextureSize = 16;
  CHECK_EQ(kimia::prepareTextureUpload(large, small, options, plan), UploadStatus::InvalidInput);

  // Corrupt pixel buffer size -> rejected.
  Image corrupt = solidImage(8, 8, 1U, 2U, 3U, false);
  corrupt.pixels.pop_back();
  CHECK_EQ(kimia::prepareTextureUpload(corrupt, allCaps(), options, plan),
           UploadStatus::InvalidInput);
}

KIMIA_TEST(upload_image_has_transparency_helper) {
  const Image opaque3 = solidImage(4, 4, 1U, 2U, 3U, false);
  CHECK(!kimia::imageHasTransparency(opaque3));
  const Image opaque4 = solidImage(4, 4, 1U, 2U, 3U, true);
  CHECK(!kimia::imageHasTransparency(opaque4));
  Image transparent = opaque4;
  transparent.pixels[3U] = 0U;  // alpha of texel 0
  CHECK(kimia::imageHasTransparency(transparent));
}

KIMIA_TEST(upload_deterministic_bytes) {
  const Image image = noiseImage(12, 20, true);
  UploadOptions options;
  options.needsAlpha = true;
  options.generateMips = true;
  UploadPlan first;
  UploadPlan second;
  CHECK_EQ(kimia::prepareTextureUpload(image, allCaps(), options, first), UploadStatus::Success);
  CHECK_EQ(kimia::prepareTextureUpload(image, allCaps(), options, second), UploadStatus::Success);
  CHECK_EQ(first.format, UploadFormat::AstcLdr4x4);
  CHECK_EQ(first.bytes.size(), second.bytes.size());
  CHECK(std::memcmp(first.bytes.data(), second.bytes.data(), first.bytes.size()) == 0);
  CHECK(kimia::test::near(first.meanSquaredError, second.meanSquaredError));
  CHECK_EQ(first.maximumChannelError, second.maximumChannelError);
}
