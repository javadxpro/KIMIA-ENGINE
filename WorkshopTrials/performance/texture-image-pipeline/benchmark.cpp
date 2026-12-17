// Image pipeline benchmark: mip-chain building (byte box / sRGB linear-light
// / premultiplied alpha / normal-map), resizing (box downscale, triangle
// down+up), and the level-by-level encoder bridge (chain -> one payload).
// CPU-only preparation time; no GPU is involved (see the report).
#include <kimia/ImagePipeline.h>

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

void timeChain(const char* label, const kimia::Image& image, const kimia::MipChainOptions& options) {
  std::vector<kimia::Image> chain;
  std::string error;
  const auto start = std::chrono::steady_clock::now();
  const bool ok = kimia::buildMipChain(image, options, 256U * 1024U * 1024U, chain, error);
  const auto end = std::chrono::steady_clock::now();
  const double ms = std::chrono::duration<double, std::milli>(end - start).count();
  kimia::usize bytes = 0;
  for (const kimia::Image& level : chain) bytes += level.pixels.size();
  std::printf("%-30s %9.2f ms  levels=%zu bytes=%zu %s\n", label, ms, chain.size(), bytes,
              ok ? "" : error.c_str());
}

void timeResize(const char* label, const kimia::Image& image, int tw, int th,
                kimia::ResizeFilter filter, bool srgb) {
  kimia::Image out;
  std::string error;
  kimia::ResizeOptions options;
  options.colorSpace = srgb ? kimia::ImageColorSpace::Srgb : kimia::ImageColorSpace::Linear;
  const auto start = std::chrono::steady_clock::now();
  const bool ok = kimia::resizeImage(image, tw, th, filter, options, 256U * 1024U * 1024U, out,
                                     error);
  const auto end = std::chrono::steady_clock::now();
  const double ms = std::chrono::duration<double, std::milli>(end - start).count();
  std::printf("%-30s %9.2f ms  %dx%d %s\n", label, ms, out.width, out.height,
              ok ? "" : error.c_str());
}

void timeBridge(const char* label, const std::vector<kimia::Image>& levels,
                kimia::UploadFormat format, bool needsAlpha) {
  kimia::LevelEncodeOptions options;
  options.needsAlpha = needsAlpha;
  kimia::UploadPlan plan;
  const auto start = std::chrono::steady_clock::now();
  const kimia::PipelineEncodeStatus status =
      kimia::encodeTextureLevels(levels, format, options, plan);
  const auto end = std::chrono::steady_clock::now();
  const double ms = std::chrono::duration<double, std::milli>(end - start).count();
  if (status != kimia::PipelineEncodeStatus::Success) {
    std::printf("%-30s %9.2f ms  -> status %d\n", label, ms, static_cast<int>(status));
    return;
  }
  std::printf("%-30s %9.2f ms  bytes=%zu levels=%zu mse=%.3f max=%u\n", label, ms,
              plan.bytes.size(), plan.levels.size(), plan.meanSquaredError,
              static_cast<unsigned>(plan.maximumChannelError));
}

}  // namespace

int main() {
  const kimia::Image scene = makeScene(512);
  const kimia::Image alpha = makeAlphaScene(512);

  std::puts("== mip chains (512x512) ==");
  kimia::MipChainOptions box;
  timeChain("box (byte-wise, legacy)", scene, box);
  kimia::MipChainOptions srgb;
  srgb.colorSpace = kimia::ImageColorSpace::Srgb;
  timeChain("srgb (linear-light)", scene, srgb);
  kimia::MipChainOptions premultiplied;
  premultiplied.premultiplyAlpha = true;
  timeChain("premultiplied alpha (RGBA)", alpha, premultiplied);
  kimia::MipChainOptions normal;
  normal.content = kimia::ImageContentKind::NormalMap;
  normal.reconstructNormalZ = true;
  timeChain("normal map + reconstruct Z", scene, normal);

  std::puts("== resizing ==");
  const kimia::Image big = makeScene(1024);
  timeResize("box 1024->256 (down)", big, 256, 256, kimia::ResizeFilter::BoxExact, false);
  timeResize("triangle 512->37 srgb (down)", scene, 37, 37, kimia::ResizeFilter::Triangle, true);
  timeResize("triangle 512->1024 (up)", scene, 1024, 1024, kimia::ResizeFilter::Triangle, false);

  std::puts("== bridge: chain -> one payload (mip levels encoded per level) ==");
  std::vector<kimia::Image> levels;
  std::string error;
  kimia::buildMipChain(scene, box, 256U * 1024U * 1024U, levels, error);
  timeBridge("etc2-rgb chain", levels, kimia::UploadFormat::Etc2Rgb, false);
  timeBridge("bc1-rgb chain", levels, kimia::UploadFormat::Bc1Rgb, false);
  timeBridge("rgba8 chain (concat)", levels, kimia::UploadFormat::Rgba8Unorm, false);
  std::vector<kimia::Image> alphaLevels;
  kimia::buildMipChain(alpha, premultiplied, 256U * 1024U * 1024U, alphaLevels, error);
  timeBridge("bc7-rgba chain (alpha)", alphaLevels, kimia::UploadFormat::Bc7Rgba, true);
  return 0;
}
