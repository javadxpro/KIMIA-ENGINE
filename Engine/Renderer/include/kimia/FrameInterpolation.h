// KIMIA Engine — Frame Interpolation (تولید فریم در جریان ارائه)
//
// Stateful temporal helper for the software capture/presentation flow: feeds
// consecutive captured frames to FrameGeneration (motion-compensated by
// default) and synthesizes in-between frames, so a stream captured at a low
// rate can be presented at a higher one — the software analogue of
// driver-level frame generation. Purely CPU; not connected to any display,
// device or renderer. Wraps generateFrame: the same specs, limits and
// rounding apply (see kimia/FrameGeneration.h).
#pragma once

#include <kimia/FrameGeneration.h>
#include <kimia/Image.h>
#include <kimia/Types.h>

#include <string>
#include <vector>

namespace kimia {

class FrameInterpolator final {
 public:
  struct Config {
    FrameGenOptions::Mode mode = FrameGenOptions::Mode::MotionCompensated;
    i32 blockSize = 8;        // 4..32
    i32 searchRadius = 8;     // 0..64
    u8 occlusionThreshold = 30;
    // Per-output budget; 0 means "the input frame's byte size".
    usize maxOutputBytes = 0;
  };

  FrameInterpolator();
  explicit FrameInterpolator(const Config& config);

  // Drops the stored previous frame.
  void reset();
  bool hasPrevious() const { return havePrevious_; }

  // Feeds `next`. The first call stores the frame and emits nothing. Later
  // calls append `inBetweens` synthesized frames at positions
  // k / (inBetweens + 1) between the stored frame and `next` (so k = 1 with
  // inBetweens = 1 is the half-way frame), then store `next`. Frames must
  // share dimensions and channels. Transactional: on failure `out` is not
  // appended to and the stored previous frame is unchanged.
  bool advance(const Image& next, u32 inBetweens, std::vector<Image>& out,
               std::string& error);

  // One-shot interpolation between two frames at `position` (0..1).
  bool interpolate(const Image& a, const Image& b, f32 position, Image& out,
                   std::string& error);

 private:
  Config config_;
  Image previous_;
  bool havePrevious_ = false;
};

}  // namespace kimia
