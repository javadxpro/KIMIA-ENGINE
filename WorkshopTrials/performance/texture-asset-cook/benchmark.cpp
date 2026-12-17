// Cooked-texture benchmark: the integrated cook (mip chain -> per-level
// encode -> payload) across device caps profiles and usages, plus the KTC1
// container save/load. CPU-only asset preparation; no GPU is involved (see
// the report for the honest scope).
#include <kimia/TextureCook.h>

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
  const kimia::usize pixels = static_cast<kimia::usize>(size) * static_cast<kimia::usize>(size);
  std::vector<kimia::u8> rgba(pixels * 4U);
  for (kimia::usize i = 0; i < pixels; ++i) {
    rgba[i * 4U + 0U] = image.pixels[i * 3U + 0U];
    rgba[i * 4U + 1U] = image.pixels[i * 3U + 1U];
    rgba[i * 4U + 2U] = image.pixels[i * 3U + 2U];
    const int x = static_cast<int>(i % static_cast<kimia::usize>(size));
    const int y = static_cast<int>(i / static_cast<kimia::usize>(size));
    const double dx = (x - size / 2) / static_cast<double>(size);
    const double dy = (y - size / 2) / static_cast<double>(size);
    const double d2 = dx * dx + dy * dy;
    const double a = d2 < 0.16 ? 1.0 : (d2 < 0.20 ? (0.20 - d2) / 0.04 : 0.0);
    rgba[i * 4U + 3U] = static_cast<kimia::u8>(a * 255.0 + 0.5);
  }
  image.channels = 4;
  image.pixels = std::move(rgba);
  return image;
}

void cookCase(const char* label, const kimia::Image& image,
              const kimia::assets::TextureCookOptions& options,
              const kimia::GpuTextureCaps& caps) {
  kimia::assets::CookedTexture cooked;
  std::string error;
  const auto start = std::chrono::steady_clock::now();
  const bool ok = kimia::assets::cookTexture(image, options, caps, cooked, error);
  const auto end = std::chrono::steady_clock::now();
  const double ms = std::chrono::duration<double, std::milli>(end - start).count();
  if (!ok) {
    std::printf("%-32s FAILED: %s\n", label, error.c_str());
    return;
  }
  std::printf("%-32s %10.2f ms  %-13s bytes=%-9zu levels=%zu mse=%.3f max=%u\n", label, ms,
              kimia::uploadFormatName(cooked.plan.format), cooked.plan.bytes.size(),
              cooked.plan.levels.size(), cooked.plan.meanSquaredError,
              static_cast<unsigned>(cooked.plan.maximumChannelError));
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

  using kimia::assets::TextureCookOptions;
  using kimia::assets::TextureUsage;

  std::puts("== cook 512x512 RGB with mips (caps force each chain format) ==");
  TextureCookOptions mips;
  cookCase("vulkan-full (->astc)", scene, mips, vulkanFull);
  cookCase("gles3 (->etc2)", scene, mips, gles3);
  cookCase("none (->rgba8)", scene, mips, none);

  std::puts("== cook 512x512 RGB single level ==");
  TextureCookOptions single;
  single.generateMips = false;
  cookCase("d3d11-fl11 (->bc7)", scene, single, d3d11);
  cookCase("bc1-only (->bc1)", scene, single, bc1Only);

  std::puts("== cook 512x512 RGBA (alpha) with mips ==");
  TextureCookOptions alphaOptions;
  alphaOptions.needsAlpha = true;
  cookCase("vulkan-full (->astc)", alpha, alphaOptions, vulkanFull);
  cookCase("bc1-only (->rgba8)", alpha, alphaOptions, bc1Only);

  std::puts("== usage and sizing ==");
  TextureCookOptions normal;
  normal.usage = TextureUsage::NormalMap;
  cookCase("normal map (->astc)", scene, normal, vulkanFull);
  TextureCookOptions capped;
  capped.maxDimension = 256;
  cookCase("maxDimension=256 (->astc)", scene, capped, vulkanFull);

  std::puts("== container save/load (512x512 astc cook) ==");
  kimia::assets::CookedTexture cooked;
  std::string error;
  kimia::assets::cookTexture(scene, mips, vulkanFull, cooked, error);
  const std::string path = "/tmp/kimia-cook-bench.ktc";
  auto saveStart = std::chrono::steady_clock::now();
  const bool saved = kimia::assets::saveCookedTexture(path, cooked, error);
  auto saveEnd = std::chrono::steady_clock::now();
  kimia::assets::CookedTexture loaded;
  auto loadStart = std::chrono::steady_clock::now();
  const bool loadedOk = saved && kimia::assets::loadCookedTexture(path, loaded, error);
  auto loadEnd = std::chrono::steady_clock::now();
  std::printf("save %8.2f ms (%zu bytes)   load %8.2f ms (%s)\n",
              std::chrono::duration<double, std::milli>(saveEnd - saveStart).count(),
              cooked.plan.bytes.size(),
              std::chrono::duration<double, std::milli>(loadEnd - loadStart).count(),
              loadedOk ? "ok" : error.c_str());
  return 0;
}
