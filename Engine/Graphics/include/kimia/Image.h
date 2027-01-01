#pragma once

#include <kimia/Types.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

namespace kimia {

// CPU-side image (u8 per channel). Row-major, row 0 = top.
struct Image {
  i32 width = 0;
  i32 height = 0;
  i32 channels = 0;
  std::vector<u8> pixels;  // width * height * channels

  bool isEmpty() const { return width <= 0 || height <= 0 || channels <= 0 || pixels.empty(); }

  // True when dimensions are sane (1..8192 per axis, 3 or 4 channels) and the
  // pixel buffer exactly matches width*height*channels.
  bool hasValidShape() const {
    if (width <= 0 || height <= 0 || width > 8192 || height > 8192) return false;
    if (channels != 3 && channels != 4) return false;
    return pixels.size() == static_cast<usize>(width) * static_cast<usize>(height) *
                                static_cast<usize>(channels);
  }

  u8* at(i32 x, i32 y) {
    return pixels.data() + (static_cast<usize>(y) * static_cast<usize>(width) + static_cast<usize>(x)) *
                               static_cast<usize>(channels);
  }
  const u8* at(i32 x, i32 y) const {
    return pixels.data() + (static_cast<usize>(y) * static_cast<usize>(width) + static_cast<usize>(x)) *
                               static_cast<usize>(channels);
  }

  // Loads PNG / JPG / JPEG (and BMP/TGA/GIF via stb_image). Sets `error` and
  // returns nullopt on failure.
  static std::optional<Image> load(const std::string& path, std::string& error);

  std::vector<u8> encodePNG() const;
  // JPEG is lossy but several times faster to encode than PNG, so the web
  // frame stream uses it to keep a phone CPU cool. quality: 1..100 (80 is a
  // good speed/quality balance). Channels must be 3 (RGB) or 4 (RGBA).
  std::vector<u8> encodeJPG(i32 quality = 80) const;
  bool writePNG(const std::string& path) const;
  bool writeJPG(const std::string& path, i32 quality = 90) const;
};

// Clamp a floating-point channel value to a byte (0..255, rounded).
inline u8 clampToByte(f64 value) {
  return static_cast<u8>(std::lround(std::clamp(value, 0.0, 255.0)));
}

// Bytes occupied by one mip level of a block-compressed texture: the level
// is padded up to whole 4x4 blocks, each contributing `bytesPerBlock` bytes
// (8 for BC1/ETC2, 16 for ASTC/BC7). Shared by the CPU codec encoders.
inline usize mipLevelBytes(i32 width, i32 height, usize bytesPerBlock) {
  const usize blocks = static_cast<usize>((width + 3) / 4) *
                       static_cast<usize>((height + 3) / 4);
  return blocks * bytesPerBlock;
}

}  // namespace kimia
