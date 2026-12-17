#pragma once

#include <kimia/Image.h>
#include <kimia/Types.h>

#include <string>

namespace kimia {

// Opt-in CPU frame generation: synthesizes the in-between frame(s) of two
// consecutive 8-bit RGB/RGBA frames (the "تولید فریم" stage of the Kimia
// image technologies). Two modes:
//   * Lerp: plain per-pixel cross-fade (the baseline; ghosts on motion).
//   * MotionCompensated (default): block-matched motion estimation on luma,
//     bidirectional warping of both frames toward the requested time, and a
//     consistency fallback in occluded/inconsistent regions.
// Like the other opt-in steps this is a pure function: not connected to the
// asset pipeline or the renderer, no GPU, no threads.
//
// Spec (the crosscheck reference reimplements this text independently):
//   * Frames must share dimensions (1..8192) and channels (RGB/RGBA), with
//     exactly width*height*channels bytes each. `position` t is the time of
//     the generated frame in [0, 1]: t=0 returns frame A exactly and t=1
//     returns frame B exactly (both modes). Alpha is a plain channel (no
//     premultiplication here — frames are display-referred).
//   * Luma for motion and consistency: (77*r + 151*g + 28*b) / 256.
//   * Motion estimation: frames are tiled into blockSize x blockSize blocks
//     (the block containing (x, y) is (x / blockSize, y / blockSize); edge
//     blocks are clipped to the frame). For every block, all integer motion
//     vectors (dx, dy) in [-searchRadius, +searchRadius]^2 are scored by
//     SAD of luma between A's block and B's block shifted by (dx, dy), with
//     clamp-to-edge fetching. The winner is the smallest SAD; ties break by
//     smallest |dx| + |dy|, then smallest dy, then smallest dx.
//   * Warp: for output pixel (x, y) with its block's motion (dx, dy), sample
//     A at (x - t*dx, y - t*dy) and B at (x + (1-t)*dx, y + (1-t)*dy) with
//     bilinear interpolation (sample coordinates clamped to the frame first,
//     then floor/lerp exactly like enlargeImageBilinear).
//   * Consistency fallback: let a, b be the warped colour samples and
//     luma(x) = (77*r + 151*g + 28*b) / 256; if |luma(a) - luma(b)| is more
//     than occlusionThreshold (255 disables the check), the output pixel is
//     the plain lerp of the raw pixels instead (robust in occlusions).
//   * Blend: (1-t) * a + t * b per channel, rounded half-up and clamped to
//     0..255.
//
// Aliasing (out == frameA or frameB) is supported; on any failure `out` is
// left unchanged and `error` explains why. Output must fit maxOutputBytes.
struct FrameGenOptions {
  enum class Mode {
    Lerp,
    MotionCompensated,
  };
  Mode mode = Mode::MotionCompensated;
  f32 position = 0.5f;              // 0..1
  i32 blockSize = 8;                // 4..32
  i32 searchRadius = 8;             // 0..64
  u8 occlusionThreshold = 30;       // luma units 0..255; 255 disables
};

bool generateFrame(const Image& frameA, const Image& frameB,
                   const FrameGenOptions& options, usize maxOutputBytes,
                   Image& out, std::string& error);

}  // namespace kimia
