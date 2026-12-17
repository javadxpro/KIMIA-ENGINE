// GPU upload preparation benchmark: time `prepareTextureUpload` (capability
// query + fallback chain + CPU encode) across device caps profiles that force
// each chain format (ASTC -> ETC2 -> BC7 -> BC1 -> RGBA8), plus mip-chain and
// quality-gate runs. Honest scope: CPU-side preparation only — no GPU, no
// driver, no VRAM transfer is measured (see the report).
#include <kimia/TextureUpload.h>

#include <chrono>
#include <cstdio>
#include <vector>

namespace {

kimia::Image makeScene(int size) {
  kimia::Image image;
  image.width = size;
  image.height = size;
  image.channels = 3;
  image.pixels.resize(static_cast<kimia::usize>(size) * static_cast<kimia::usize>(size) * 3U);
  for (int y = 0; y < size; ++y) {
    for (int x = 0; x < size; ++x) {
      const double u = static_cast<double>(x) / size, v = static_cast<double>(y) / size;
      unsigned r, g, b;
      if (u < 0.5 && v < 0.5) {
        r = static_cast<unsigned>(40 + 200 * u);
        g = static_cast<unsigned>(30 + 180 * v);
        b = 90U;
      } else if (u >= 0.5 && v < 0.5) {
        r = (x / 8 + y / 8) % 2 == 0 ? 235U : 30U;
        g = (x / 8 + y / 8) % 2 == 0 ? 40U : 220U;
        b = 120U;
      } else {
        r = static_cast<unsigned>((x * 255) / size);
        g = static_cast<unsigned>((y * 255) / size);
        b = static_cast<unsigned>(128 + 120 * u * v);
      }
      const kimia::usize i = (static_cast<kimia::usize>(y) * static_cast<kimia::usize>(size) +
                              static_cast<kimia::usize>(x)) * 3U;
      image.pixels[i + 0U] = static_cast<kimia::u8>(r);
      image.pixels[i + 1U] = static_cast<kimia::u8>(g);
      image.pixels[i + 2U] = static_cast<kimia::u8>(b);
    }
  }
  return image;
}

kimia::Image makeAlphaScene(int size) {
  kimia::Image image = makeScene(size);
  image.channels = 4;
  const kimia::usize pixels = static_cast<kimia::usize>(size) * static_cast<kimia::usize>(size);
  std::vector<kimia::u8> rgba(pixels * 4U);
  for (kimia::usize i = 0; i < pixels; ++i) {
    rgba[i * 4U + 0U] = image.pixels[i * 3U + 0U];
    rgba[i * 4U + 1U] = image.pixels[i * 3U + 1U];
    rgba[i * 4U + 2U] = image.pixels[i * 3U + 2U];
    // Soft radial alpha so the encoder actually has to carry it.
    const int x = static_cast<int>(i % static_cast<kimia::usize>(size));
    const int y = static_cast<int>(i / static_cast<kimia::usize>(size));
    const double dx = (x - size / 2) / static_cast<double>(size);
    const double dy = (y - size / 2) / static_cast<double>(size);
    const double d2 = dx * dx + dy * dy;
    const double a = d2 < 0.16 ? 1.0 : (d2 < 0.20 ? (0.20 - d2) / 0.04 : 0.0);
    rgba[i * 4U + 3U] = static_cast<kimia::u8>(a * 255.0 + 0.5);
  }
  image.pixels = std::move(rgba);
  return image;
}

void runCase(const char* label, const kimia::Image& image, const kimia::GpuTextureCaps& caps,
             const kimia::UploadOptions& options) {
  kimia::UploadPlan plan;
  const auto start = std::chrono::steady_clock::now();
  const kimia::UploadStatus status = kimia::prepareTextureUpload(image, caps, options, plan);
  const auto end = std::chrono::steady_clock::now();
  const double ms = std::chrono::duration<double, std::milli>(end - start).count();
  if (status != kimia::UploadStatus::Success) {
    std::printf("%-26s -> %s\n", label,
                status == kimia::UploadStatus::BudgetExceeded ? "BUDGET" : "INVALID");
    return;
  }
  std::printf("%-26s -> %-13s %8.2f ms  bytes=%-9zu levels=%zu mse=%.3f max=%u fallback=%s\n",
              label, kimia::uploadFormatName(plan.format), ms, plan.bytes.size(),
              plan.levels.size(), plan.meanSquaredError,
              static_cast<unsigned>(plan.maximumChannelError),
              plan.fallbackReason ? plan.fallbackReason : "-");
}

}  // namespace

int main() {
  const kimia::Image scene = makeScene(512);
  const kimia::Image alpha = makeAlphaScene(512);

  kimia::GpuDeviceFacts fullFacts;
  fullFacts.apiMajor = 1;
  fullFacts.apiMinor = 2;
  fullFacts.etc2Feature = fullFacts.astcLdrFeature = fullFacts.bcFeature = true;
  fullFacts.bc7Feature = true;
  fullFacts.maxTextureSize = 4096;
  const kimia::GpuTextureCaps vulkanFull =
      kimia::queryTextureCaps(kimia::GpuBackend::Vulkan, fullFacts);

  kimia::GpuDeviceFacts glesFacts;
  glesFacts.apiMajor = 3;
  glesFacts.apiMinor = 1;
  glesFacts.maxTextureSize = 4096;
  const kimia::GpuTextureCaps gles3 =
      kimia::queryTextureCaps(kimia::GpuBackend::OpenGlEs3, glesFacts);

  kimia::GpuDeviceFacts d3dFacts;
  d3dFacts.d3dFeatureLevel = 0xB000;
  d3dFacts.maxTextureSize = 4096;
  const kimia::GpuTextureCaps d3d11 =
      kimia::queryTextureCaps(kimia::GpuBackend::D3D11, d3dFacts);

  kimia::GpuTextureCaps bc1Only;
  bc1Only.bc1 = true;
  bc1Only.maxTextureSize = 4096;
  const kimia::GpuTextureCaps none;
  const kimia::UploadOptions plain;

  std::puts("== single level, 512x512 RGB (caps profile forces each chain format) ==");
  runCase("vulkan-full (->astc)", scene, vulkanFull, plain);
  runCase("gles3 (->etc2)", scene, gles3, plain);
  runCase("d3d11-fl11 (->bc7)", scene, d3d11, plain);
  runCase("bc1-only (->bc1)", scene, bc1Only, plain);
  runCase("none (->rgba8 copy)", scene, none, plain);

  std::puts("== single level, 512x512 RGBA with alpha ==");
  kimia::UploadOptions alphaOptions;
  alphaOptions.needsAlpha = true;
  runCase("vulkan-full (->astc)", alpha, vulkanFull, alphaOptions);
  runCase("d3d11-fl11 (->bc7)", alpha, d3d11, alphaOptions);
  runCase("bc1-only (->rgba8)", alpha, bc1Only, alphaOptions);

  std::puts("== mip chains ==");
  kimia::UploadOptions mips;
  mips.generateMips = true;
  runCase("vulkan-full mips", scene, vulkanFull, mips);
  runCase("rgba8 mips", scene, none, mips);

  std::puts("== quality gate (falls through) ==");
  kimia::UploadOptions gated;
  gated.enforceQualityGate = true;
  gated.maxMeanSquaredError = 1.0;
  gated.maxChannelError = 1;
  kimia::Image chaotic = scene;  // replace with dense checker+noise
  for (kimia::usize i = 0; i < chaotic.pixels.size(); ++i) {
    chaotic.pixels[i] = static_cast<kimia::u8>((i * 1664525U + 1013904223U) >> 24);
  }
  runCase("gated->rgba8", chaotic, vulkanFull, gated);
  return 0;
}
