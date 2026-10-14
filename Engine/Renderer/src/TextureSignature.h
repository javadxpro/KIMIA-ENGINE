#pragma once

#include <kimia/Image.h>
#include <kimia/Types.h>

namespace kimia {

// Content signature of an image, for the GPU texture caches. Workbench
// images are mutable and frame-owned: their pixels may be edited in place
// while the caller keeps the same Image object, so a cache keyed on the
// pointer alone would keep showing the old texture. FNV-1a over the size,
// channel count and every byte; every backend (GL, GLES3, D3D11) uses this
// one function so an edit is noticed the same way everywhere.
inline u64 textureSignature(const Image& image) {
  u64 hash = 1469598103934665603ULL;
  const auto mix = [&hash](u8 value) {
    hash ^= static_cast<u64>(value);
    hash *= 1099511628211ULL;
  };
  mix(static_cast<u8>(image.width & 0xff));
  mix(static_cast<u8>((image.width >> 8) & 0xff));
  mix(static_cast<u8>(image.height & 0xff));
  mix(static_cast<u8>((image.height >> 8) & 0xff));
  mix(static_cast<u8>(image.channels));
  for (const u8 value : image.pixels) mix(value);
  return hash;
}

}  // namespace kimia
