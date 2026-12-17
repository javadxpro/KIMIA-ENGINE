// Opt-in cooked-texture tests (`texcook_`): the integrated image-pipeline ->
// encoder -> upload-plan path, its parity with prepareTextureUpload
// (single-level pin), the shared fallback chain, and the strict KTC1
// container. The payload-size rules the container enforces are validated
// against the Vulkan registry's block sizes by the crosscheck tool (report).

#include <kimia/AssetPipeline.h>
#include <kimia/ImagePipeline.h>
#include <kimia/TextureCook.h>
#include <kimia/TextureUpload.h>
#include <kimia_test.h>

#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace {

using kimia::Image;
using kimia::UploadFormat;
using kimia::UploadPlan;
using kimia::assets::CookedTexture;
using kimia::assets::TextureCookOptions;
using kimia::assets::TextureUsage;

#define CHECK(expr) KIMIA_REQUIRE(expr)
#define CHECK_EQ(a, b) KIMIA_REQUIRE((a) == (b))

const std::string kAssets = std::string(KIMIA_ASSET_DIR) + "/";

Image gradientImage(kimia::i32 width, kimia::i32 height, kimia::i32 channels) {
  Image image;
  image.width = width;
  image.height = height;
  image.channels = channels;
  image.pixels.resize(static_cast<kimia::usize>(width) * static_cast<kimia::usize>(height) *
                      static_cast<kimia::usize>(channels));
  for (kimia::i32 y = 0; y < height; ++y) {
    for (kimia::i32 x = 0; x < width; ++x) {
      const kimia::usize i = (static_cast<kimia::usize>(y) * static_cast<kimia::usize>(width) +
                              static_cast<kimia::usize>(x)) *
                             static_cast<kimia::usize>(channels);
      image.pixels[i + 0U] = static_cast<kimia::u8>((x * 255) / (width - 1));
      image.pixels[i + 1U] = static_cast<kimia::u8>((y * 255) / (height - 1));
      image.pixels[i + 2U] = static_cast<kimia::u8>(((x + y) * 127) / (width + height - 2));
      if (channels == 4) {
        const kimia::f64 cx = (x - width / 2.0) / width;
        const kimia::f64 cy = (y - height / 2.0) / height;
        image.pixels[i + 3U] = cx * cx + cy * cy < 0.04 ? 255U : 0U;
      }
    }
  }
  return image;
}

kimia::GpuTextureCaps allCaps() {
  kimia::GpuDeviceFacts facts;
  facts.apiMajor = 1;
  facts.apiMinor = 2;
  facts.etc2Feature = facts.astcLdrFeature = facts.bcFeature = facts.bc7Feature = true;
  facts.maxTextureSize = 8192;
  return kimia::queryTextureCaps(kimia::GpuBackend::Vulkan, facts);
}

bool sameBytes(const std::vector<kimia::u8>& a, const std::vector<kimia::u8>& b) {
  return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size()) == 0;
}

}  // namespace

KIMIA_TEST(texcook_matches_prepare_texture_upload_single_level) {
  // With mips off and no resizing the cook must produce EXACTLY what
  // prepareTextureUpload produces — same format choice, same bytes, same
  // quality statistics. This is the integration pin across the modules.
  const Image rgb = gradientImage(24, 16, 3);
  Image rgba = gradientImage(24, 16, 4);
  rgba.pixels[3U] = 128U;  // meaningful alpha

  const std::vector<kimia::GpuTextureCaps> capsList = {
      allCaps(),
      [] { kimia::GpuTextureCaps c; c.bc1 = c.bc7 = true; c.maxTextureSize = 8192; return c; }(),
      [] { kimia::GpuTextureCaps c; c.bc1 = true; c.maxTextureSize = 8192; return c; }(),
      [] { kimia::GpuTextureCaps c; c.maxTextureSize = 8192; return c; }(),
  };

  for (const kimia::GpuTextureCaps& caps : capsList) {
    for (int alpha = 0; alpha < 2; ++alpha) {
      const Image& source = alpha == 0 ? rgb : rgba;
      TextureCookOptions cookOptions;
      cookOptions.generateMips = false;
      cookOptions.needsAlpha = alpha == 1;
      CookedTexture cooked;
      std::string error;
      CHECK(kimia::assets::cookTexture(source, cookOptions, caps, cooked, error));

      kimia::UploadOptions uploadOptions;
      uploadOptions.needsAlpha = alpha == 1;
      UploadPlan plan;
      CHECK_EQ(kimia::prepareTextureUpload(source, caps, uploadOptions, plan),
               kimia::UploadStatus::Success);
      CHECK_EQ(cooked.plan.format, plan.format);
      CHECK(sameBytes(cooked.plan.bytes, plan.bytes));
      CHECK(kimia::test::near(cooked.plan.meanSquaredError, plan.meanSquaredError));
      CHECK_EQ(cooked.plan.maximumChannelError, plan.maximumChannelError);
      CHECK_EQ(cooked.channels, source.channels);
    }
  }
}

KIMIA_TEST(texcook_end_to_end_unified_mips) {
  // Full cook with mips: the result is the unified pipeline chain encoded
  // level by level (same bytes as the manual reference build).
  const Image source = gradientImage(64, 32, 3);
  TextureCookOptions options;
  CookedTexture cooked;
  std::string error;
  CHECK(kimia::assets::cookTexture(source, options, allCaps(), cooked, error));
  CHECK_EQ(cooked.plan.format, UploadFormat::AstcLdr4x4);
  CHECK_EQ(cooked.plan.levels.size(), 7U);  // 64x32 -> 32x16 -> ... -> 1x1
  CHECK(cooked.plan.fallbackReason == nullptr);

  kimia::MipChainOptions mipOptions;
  mipOptions.colorSpace = kimia::ImageColorSpace::Srgb;  // the cook's Color default
  std::vector<Image> levels;
  CHECK(kimia::buildMipChain(source, mipOptions, 64U * 1024U * 1024U, levels, error));
  kimia::LevelEncodeOptions encodeOptions;
  UploadPlan reference;
  CHECK_EQ(kimia::encodeTextureLevels(levels, UploadFormat::AstcLdr4x4, encodeOptions, reference),
           kimia::PipelineEncodeStatus::Success);
  CHECK(sameBytes(cooked.plan.bytes, reference.bytes));
  CHECK_EQ(cooked.plan.levels.size(), reference.levels.size());
  for (kimia::usize i = 0; i < reference.levels.size(); ++i) {
    CHECK_EQ(cooked.plan.levels[i].width, reference.levels[i].width);
    CHECK_EQ(cooked.plan.levels[i].size, reference.levels[i].size);
    CHECK_EQ(cooked.plan.levels[i].offset, reference.levels[i].offset);
  }
}

KIMIA_TEST(texcook_fallback_chain_and_reasons) {
  const Image source = gradientImage(32, 32, 3);
  TextureCookOptions options;
  options.generateMips = false;
  CookedTexture cooked;
  std::string error;

  // ETC2-only device: ASTC skipped, reason recorded.
  kimia::GpuTextureCaps etc2Only;
  etc2Only.etc2Rgb = etc2Only.etc2Rgba = true;
  etc2Only.maxTextureSize = 8192;
  CHECK(kimia::assets::cookTexture(source, options, etc2Only, cooked, error));
  CHECK_EQ(cooked.plan.format, UploadFormat::Etc2Rgb);
  CHECK(cooked.plan.fallbackReason != nullptr);
  CHECK(std::strcmp(cooked.plan.fallbackReason, "unsupported by caps") == 0);

  // Preferred pin: start at BC7 even when ASTC is available.
  options.preferred = UploadFormat::Bc7Rgba;
  CHECK(kimia::assets::cookTexture(source, options, allCaps(), cooked, error));
  CHECK_EQ(cooked.plan.format, UploadFormat::Bc7Rgba);
  CHECK(cooked.plan.fallbackReason == nullptr);
  CHECK_EQ(cooked.plan.requested, UploadFormat::Bc7Rgba);

  // Alpha content on a BC1-only device lands on the uncompressed copy.
  Image transparent = gradientImage(16, 16, 4);
  transparent.pixels[3U] = 7U;
  options.preferred = UploadFormat::AstcLdr4x4;
  options.needsAlpha = true;
  kimia::GpuTextureCaps bc1Only;
  bc1Only.bc1 = true;
  bc1Only.maxTextureSize = 8192;
  CHECK(kimia::assets::cookTexture(transparent, options, bc1Only, cooked, error));
  CHECK_EQ(cooked.plan.format, UploadFormat::Rgba8Unorm);
  CHECK(cooked.plan.fallbackReason != nullptr);
  CHECK_EQ(cooked.channels, 4);
}

KIMIA_TEST(texcook_normal_usage) {
  // NormalMap usage takes the linear vector path; srgb is a colour-space
  // option and is documented as ignored here (not an error).
  const Image source = gradientImage(32, 16, 3);
  TextureCookOptions options;
  options.usage = TextureUsage::NormalMap;  // srgb stays at its default true
  CookedTexture cooked;
  std::string error;
  CHECK(kimia::assets::cookTexture(source, options, allCaps(), cooked, error));

  kimia::MipChainOptions mipOptions;
  mipOptions.content = kimia::ImageContentKind::NormalMap;
  mipOptions.reconstructNormalZ = true;
  std::vector<Image> levels;
  CHECK(kimia::buildMipChain(source, mipOptions, 64U * 1024U * 1024U, levels, error));
  kimia::LevelEncodeOptions encodeOptions;
  UploadPlan reference;
  CHECK_EQ(kimia::encodeTextureLevels(levels, UploadFormat::AstcLdr4x4, encodeOptions, reference),
           kimia::PipelineEncodeStatus::Success);
  CHECK(sameBytes(cooked.plan.bytes, reference.bytes));
}

KIMIA_TEST(texcook_max_dimension_and_mip_toggle) {
  const Image source = gradientImage(64, 32, 3);
  TextureCookOptions options;
  options.maxDimension = 16;  // longest side (64) caps to 16 -> 16x8
  CookedTexture cooked;
  std::string error;
  CHECK(kimia::assets::cookTexture(source, options, allCaps(), cooked, error));
  CHECK_EQ(cooked.plan.levels[0].width, 16);
  CHECK_EQ(cooked.plan.levels[0].height, 8);

  options.maxDimension = 0;
  options.generateMips = false;
  CHECK(kimia::assets::cookTexture(source, options, allCaps(), cooked, error));
  CHECK_EQ(cooked.plan.levels.size(), 1U);
  CHECK_EQ(cooked.plan.levels[0].width, 64);
}

KIMIA_TEST(texcook_container_roundtrip) {
  Image source = gradientImage(32, 16, 4);
  source.pixels[3U] = 128U;
  source.pixels[7U] = 64U;
  TextureCookOptions options;
  options.needsAlpha = true;
  CookedTexture cooked;
  std::string error;
  CHECK(kimia::assets::cookTexture(source, options, allCaps(), cooked, error));

  const std::string path = kimia::test::tmpPath("texcook_roundtrip.ktc");
  CHECK(kimia::assets::saveCookedTexture(path, cooked, error));
  CookedTexture loaded;
  CHECK(kimia::assets::loadCookedTexture(path, loaded, error));
  CHECK_EQ(loaded.plan.format, cooked.plan.format);
  CHECK_EQ(loaded.channels, cooked.channels);
  CHECK_EQ(loaded.plan.levels.size(), cooked.plan.levels.size());
  CHECK(sameBytes(loaded.plan.bytes, cooked.plan.bytes));
  CHECK(kimia::test::near(loaded.plan.meanSquaredError, cooked.plan.meanSquaredError));
  CHECK_EQ(loaded.plan.maximumChannelError, cooked.plan.maximumChannelError);
  for (kimia::usize i = 0; i < cooked.plan.levels.size(); ++i) {
    CHECK_EQ(loaded.plan.levels[i].width, cooked.plan.levels[i].width);
    CHECK_EQ(loaded.plan.levels[i].height, cooked.plan.levels[i].height);
    CHECK_EQ(loaded.plan.levels[i].offset, cooked.plan.levels[i].offset);
    CHECK_EQ(loaded.plan.levels[i].size, cooked.plan.levels[i].size);
  }
}

KIMIA_TEST(texcook_container_rejects_corruption) {
  const Image source = gradientImage(16, 16, 3);
  TextureCookOptions options;
  CookedTexture cooked;
  std::string error;
  CHECK(kimia::assets::cookTexture(source, options, allCaps(), cooked, error));
  const std::string path = kimia::test::tmpPath("texcook_corrupt.ktc");
  CHECK(kimia::assets::saveCookedTexture(path, cooked, error));

  std::ifstream in(path, std::ios::binary | std::ios::ate);
  const std::streamsize size = in.tellg();
  in.seekg(0, std::ios::beg);
  std::vector<kimia::u8> valid(static_cast<kimia::usize>(size));
  in.read(reinterpret_cast<char*>(valid.data()), size);
  in.close();

  auto mutate = [&](std::vector<kimia::u8> bytes, const std::string& name) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    out.close();
    CookedTexture ignored;
    std::string localError;
    KIMIA_REQUIRE(!kimia::assets::loadCookedTexture(path, ignored, localError));
    KIMIA_REQUIRE(!localError.empty());
    static_cast<void>(name);
  };

  std::vector<kimia::u8> badMagic = valid;
  badMagic[0] = 'X';
  mutate(std::move(badMagic), "magic");
  std::vector<kimia::u8> badVersion = valid;
  badVersion[4] = 9U;
  mutate(std::move(badVersion), "version");
  std::vector<kimia::u8> badFormat = valid;
  badFormat[20] = 77U;
  mutate(std::move(badFormat), "format");
  std::vector<kimia::u8> badLevelCount = valid;
  badLevelCount[24] = 0U;
  mutate(std::move(badLevelCount), "levelCount");
  std::vector<kimia::u8> badOffset = valid;
  badOffset[48] = 5U;  // level 0's offset field (entry at 40: w40 h44 off48 size52)
  mutate(std::move(badOffset), "offset");
  std::vector<kimia::u8> truncated(valid.begin(), valid.end() - 1);
  mutate(std::move(truncated), "truncated");
  std::vector<kimia::u8> extra = valid;
  extra.push_back(0U);
  mutate(std::move(extra), "extra byte");

  // The valid file still loads after the corruption parade.
  CookedTexture loaded;
  CHECK(kimia::assets::loadCookedTexture(path, loaded, error) == false);  // last mutation left it bad
  CHECK(kimia::assets::saveCookedTexture(path, cooked, error));
  CHECK(kimia::assets::loadCookedTexture(path, loaded, error));
  CHECK(sameBytes(loaded.plan.bytes, cooked.plan.bytes));
}

KIMIA_TEST(texcook_file_entry_points) {
  TextureCookOptions options;
  options.maxDimension = 3;  // 2x3.png is 6x3: longest side caps to 3 -> 3x2
  CookedTexture cooked;
  std::string error;
  CHECK(kimia::assets::cookTextureFile(kAssets + "2x3.png", options, allCaps(), cooked, error));
  CHECK_EQ(cooked.plan.levels[0].width, 3);
  CHECK_EQ(cooked.plan.levels[0].height, 2);
  CHECK_EQ(cooked.channels, 3);  // the PNG is RGB; stb keeps native channels

  // The cooked artifact persists through the container.
  const std::string path = kimia::test::tmpPath("texcook_file.ktc");
  CHECK(kimia::assets::saveCookedTexture(path, cooked, error));
  CookedTexture loaded;
  CHECK(kimia::assets::loadCookedTexture(path, loaded, error));
  CHECK(sameBytes(loaded.plan.bytes, cooked.plan.bytes));

  CHECK(!kimia::assets::cookTextureFile(kAssets + "missing-file.png", options, allCaps(), cooked,
                                       error));
}

KIMIA_TEST(texcook_budget_and_quality_gate) {
  const Image source = gradientImage(32, 32, 3);
  TextureCookOptions options;
  options.maxOutputBytes = 8;  // nothing fits, not even RGBA8
  CookedTexture cooked;
  std::string error;
  CHECK(!kimia::assets::cookTexture(source, options, allCaps(), cooked, error));
  CHECK(cooked.plan.bytes.empty());  // transactional

  // Enforced quality gate rejects the compressed candidates on chaotic input
  // and the chain lands on the uncompressed copy.
  Image chaotic = source;
  kimia::u32 state = 7U;
  for (kimia::u8& value : chaotic.pixels) {
    state = state * 1664525U + 1013904223U;
    value = static_cast<kimia::u8>((state >> 24) & 0xFFU);
  }
  options.maxOutputBytes = 64U * 1024U * 1024U;
  options.enforceQualityGate = true;
  options.maxMeanSquaredError = 1.0;
  options.maxChannelError = 1;
  CHECK(kimia::assets::cookTexture(chaotic, options, allCaps(), cooked, error));
  CHECK_EQ(cooked.plan.format, UploadFormat::Rgba8Unorm);
  CHECK(cooked.plan.fallbackReason != nullptr);
  CHECK(std::strcmp(cooked.plan.fallbackReason, "quality gate") == 0);
}

KIMIA_TEST(texcook_validation) {
  CookedTexture cooked;
  std::string error;

  Image transparent = gradientImage(8, 8, 4);
  transparent.pixels[3U] = 9U;
  TextureCookOptions options;
  CHECK(!kimia::assets::cookTexture(transparent, options, allCaps(), cooked, error));
  CHECK(kimia::test::contains(error, "needsAlpha"));
  options.needsAlpha = true;
  options.preferred = UploadFormat::Bc1Rgb;
  CHECK(!kimia::assets::cookTexture(transparent, options, allCaps(), cooked, error));
  options.preferred = UploadFormat::Etc2Rgba;
  CHECK(!kimia::assets::cookTexture(transparent, options, allCaps(), cooked, error));
  options.preferred = UploadFormat::AstcLdr4x4;
  CHECK(kimia::assets::cookTexture(transparent, options, allCaps(), cooked, error));

  options.premultiplyAlpha = true;  // RGBA source: fine
  CHECK(kimia::assets::cookTexture(transparent, options, allCaps(), cooked, error));
  Image rgb = gradientImage(8, 8, 3);
  options.needsAlpha = false;
  CHECK(!kimia::assets::cookTexture(rgb, options, allCaps(), cooked, error));
  CHECK(kimia::test::contains(error, "RGBA"));

  options.premultiplyAlpha = false;
  Image corrupt = rgb;
  corrupt.pixels.pop_back();
  CHECK(!kimia::assets::cookTexture(corrupt, options, allCaps(), cooked, error));
  options.maxOutputBytes = 0;
  CHECK(!kimia::assets::cookTexture(rgb, options, allCaps(), cooked, error));
}

KIMIA_TEST(texcook_deterministic_output) {
  Image source = gradientImage(24, 24, 4);
  source.pixels[3U] = 200U;
  source.pixels[11U] = 33U;
  TextureCookOptions options;
  options.needsAlpha = true;
  options.usage = TextureUsage::Color;
  options.srgb = true;
  options.premultiplyAlpha = true;
  CookedTexture first;
  CookedTexture second;
  std::string error;
  CHECK(kimia::assets::cookTexture(source, options, allCaps(), first, error));
  CHECK(kimia::assets::cookTexture(source, options, allCaps(), second, error));
  CHECK(sameBytes(first.plan.bytes, second.plan.bytes));
  CHECK(kimia::test::near(first.plan.meanSquaredError, second.plan.meanSquaredError));
  CHECK_EQ(first.plan.maximumChannelError, second.plan.maximumChannelError);
}

KIMIA_TEST(texcook_min_dimension_upscales_base_level) {
  // 16x32 (longest side 32) with a 64 floor -> aspect-preserving 32x64 base.
  const Image source = gradientImage(16, 32, 3);
  TextureCookOptions options;
  options.usage = TextureUsage::Color;
  options.srgb = true;
  options.minDimension = 64;
  options.upscaleFilter = kimia::UpscaleFilter::Bilinear;
  CookedTexture cooked;
  std::string error;
  CHECK(kimia::assets::cookTexture(source, options, allCaps(), cooked, error));
  CHECK_EQ(cooked.plan.levels[0].width, 32);
  CHECK_EQ(cooked.plan.levels[0].height, 64);
  // Without the floor the base keeps the source size.
  options.minDimension = 0;
  CookedTexture plain;
  CHECK(kimia::assets::cookTexture(source, options, allCaps(), plain, error));
  CHECK_EQ(plain.plan.levels[0].width, 16);
  CHECK_EQ(plain.plan.levels[0].height, 32);
}

KIMIA_TEST(texcook_sharpen_option_changes_edges_only) {
  // Hard-edged checkerboard: the CAS pass must change the lossless payload;
  // a flat image must stay byte-identical.
  Image checker;
  checker.width = 24;
  checker.height = 24;
  checker.channels = 3;
  checker.pixels.resize(24U * 24U * 3U);
  for (kimia::i32 y = 0; y < 24; ++y) {
    for (kimia::i32 x = 0; x < 24; ++x) {
      const kimia::u8 value = ((x / 4) + (y / 4)) % 2 == 0 ? 40U : 220U;
      kimia::u8* pixel = checker.at(x, y);
      pixel[0] = pixel[1] = pixel[2] = value;
    }
  }
  TextureCookOptions options;
  options.usage = TextureUsage::Color;
  options.preferred = UploadFormat::Rgba8Unorm;
  options.generateMips = false;
  options.sharpen = 0.9f;
  CookedTexture sharpened;
  std::string error;
  CHECK(kimia::assets::cookTexture(checker, options, allCaps(), sharpened, error));
  options.sharpen = 0.0f;
  CookedTexture plain;
  CHECK(kimia::assets::cookTexture(checker, options, allCaps(), plain, error));
  CHECK(!sameBytes(sharpened.plan.bytes, plain.plan.bytes));

  Image flat;
  flat.width = 16;
  flat.height = 16;
  flat.channels = 3;
  flat.pixels.assign(16U * 16U * 3U, 77U);
  options.sharpen = 1.0f;
  CookedTexture flatSharp;
  CHECK(kimia::assets::cookTexture(flat, options, allCaps(), flatSharp, error));
  options.sharpen = 0.0f;
  CookedTexture flatPlain;
  CHECK(kimia::assets::cookTexture(flat, options, allCaps(), flatPlain, error));
  CHECK(sameBytes(flatSharp.plan.bytes, flatPlain.plan.bytes));
}

KIMIA_TEST(texcook_size_policy_validation_is_transactional) {
  const Image source = gradientImage(8, 8, 3);
  TextureCookOptions options;
  CookedTexture sentinel;
  std::string error;
  CHECK(kimia::assets::cookTexture(source, options, allCaps(), sentinel, error));
  CookedTexture out = sentinel;

  options.minDimension = -1;
  CHECK(!kimia::assets::cookTexture(source, options, allCaps(), out, error));
  CHECK(!error.empty());
  options.minDimension = 64;
  options.maxDimension = 32;
  CHECK(!kimia::assets::cookTexture(source, options, allCaps(), out, error));
  options.minDimension = 0;
  options.maxDimension = 0;
  options.sharpen = 1.5f;
  CHECK(!kimia::assets::cookTexture(source, options, allCaps(), out, error));
  options.sharpen = -0.1f;
  CHECK(!kimia::assets::cookTexture(source, options, allCaps(), out, error));
  CHECK(sameBytes(out.plan.bytes, sentinel.plan.bytes));
}
