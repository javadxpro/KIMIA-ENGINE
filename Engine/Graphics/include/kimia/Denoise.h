// KIMIA Engine — Simple CPU denoiser for path-traced images
// (حذف نویز با یک دنایزر سادهٔ CPU)
//
// Kills the speckle noise of a low-sample path-traced frame while keeping
// edges sharp. Two deterministic passes, no external libraries:
//
//  1. Firefly suppression (optional): a pixel whose luminance is many times
//     brighter than its local neighborhood mean is a sampling outlier; it is
//     pulled back to the neighborhood level. Sparse white dots vanish.
//  2. Edge-aware a-trous wavelet filter: a 5x5 tent kernel applied over a
//     few levels with growing stride, weighted by color similarity, so flat
//     regions average away noise while edges (big color jumps) are kept.
//
// Pure CPU, fully deterministic: the same input and options always produce
// the same output bytes. A failed call is transactional (out untouched).
#pragma once

#include <kimia/Image.h>
#include <kimia/Types.h>

#include <string>

namespace kimia {

struct DenoiseOptions {
  u32 iterations = 3;        // a-trous levels (1..6); 0 = only firefly pass
  f64 sigmaColor = 0.12;     // color similarity width (0.01..1); smaller = sharper edges
  bool suppressFireflies = true;
  // A pixel whose luminance exceeds fireflyRatio x its neighborhood mean
  // (the 8 surrounding pixels) is a sampling outlier: it is pulled down to
  // 1.15x that mean, keeping its hue. The low default catches even mild
  // speckle on bright backgrounds; smooth real highlights spread over more
  // than one pixel and survive the neighborhood test.
  f64 fireflyRatio = 1.35;
};

// `in` must be a non-empty RGB8 (3-channel) image of at most 16384x16384.
bool denoise(const Image& in, Image& out, std::string& error,
             const DenoiseOptions& options = DenoiseOptions{});

}  // namespace kimia
