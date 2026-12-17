// KIMIA Engine — Edge Smoother (نرم‌کنندهٔ لبه)
//
// Deterministic, opt-in edge anti-aliasing/softening for RGB/RGBA byte images.
// Jagged (stair-step) edges are softened toward subpixel coverage values
// estimated from the pixel's four corner samples; flat interiors and
// non-edge pixels are preserved byte-for-byte. Not wired into the asset
// pipeline or renderer — call it explicitly when you want it.
//
// Spec (single source of truth; the Python crosscheck mirrors this exactly):
//
// * Luma: luma(x,y) = (77*r + 151*g + 28*b) / 256 with f64 left-to-right
//   additions, computed from the raw bytes of the three colour channels
//   (alpha never contributes to luma).
// * Gradients (fetch clamped to the frame, like enlargeImageBilinear):
//     hx(x,y) = luma(x+1,y) - luma(x-1,y)
//     vy(x,y) = luma(x,y+1) - luma(x,y-1)
//     g(x,y)  = max(|hx|, |vy|)
// * A pixel is processed only when g > lumaThreshold (255 therefore disables
//   the filter). Otherwise the pixel is copied unchanged.
// * Axis: if |hx| >= |vy| the cross-axis is horizontal (dx,dy) = (1,0),
//   else vertical (0,1). Neighbours n1 = pixel(x-dx,y-dy) and
//   n2 = pixel(x+dx,y+dy) with clamped fetches.
// * Pure sides: with l1 = luma(n1), l2 = luma(n2), if l2 >= l1 then
//   F = n2 and B = n1, else F = n1 and B = n2. lmid = (l1 + l2) / 2.
// * Coverage estimate: the four diagonal neighbours (clamped fetches) act as
//   the pixel's corner samples; coverage = count(luma(corner) > lmid) / 4,
//   an integer multiple of 0.25.
// * mixed = B * (1 - coverage) + F * coverage, per channel including alpha.
// * Blend: out = pixel * (1 - strength) + mixed * strength, per channel
//   including alpha (the same weight for every channel of a pixel).
// * Output byte = lround(clamp(value, 0, 255)) — the engine-wide rounding.
//
// Aliasing (out == input) is supported; on any failure `out` is left
// unchanged and `error` explains why. Output must fit maxOutputBytes.
#pragma once

#include <kimia/Image.h>
#include <kimia/Types.h>

#include <string>

namespace kimia {

struct EdgeSmoothOptions {
  f32 strength = 0.75f;      // 0..1; 0 = exact identity
  u8 lumaThreshold = 16;     // 0..255; 255 disables the filter
};

bool smoothEdges(const Image& input, const EdgeSmoothOptions& options,
                 usize maxOutputBytes, Image& out, std::string& error);

}  // namespace kimia
