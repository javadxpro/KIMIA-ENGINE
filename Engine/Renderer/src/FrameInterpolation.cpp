#include "kimia/FrameInterpolation.h"

#include <utility>

namespace kimia {

FrameInterpolator::FrameInterpolator() = default;

FrameInterpolator::FrameInterpolator(const Config& config) : config_(config) {}

void FrameInterpolator::reset() {
  previous_ = Image{};
  havePrevious_ = false;
}

bool FrameInterpolator::interpolate(const Image& a, const Image& b,
                                    f32 position, Image& out,
                                    std::string& error) {
  FrameGenOptions options;
  options.mode = config_.mode;
  options.position = position;
  options.blockSize = config_.blockSize;
  options.searchRadius = config_.searchRadius;
  options.occlusionThreshold = config_.occlusionThreshold;
  const usize budget = config_.maxOutputBytes != 0
                           ? config_.maxOutputBytes
                           : a.pixels.size();
  return generateFrame(a, b, options, budget, out, error);
}

bool FrameInterpolator::advance(const Image& next, u32 inBetweens,
                                std::vector<Image>& out, std::string& error) {
  if (!havePrevious_) {
    previous_ = next;
    havePrevious_ = true;
    error.clear();
    return true;
  }
  if (inBetweens == 0U) {
    previous_ = next;
    error.clear();
    return true;
  }
  std::vector<Image> generated;
  generated.reserve(inBetweens);
  for (u32 k = 1; k <= inBetweens; ++k) {
    const f32 position =
        static_cast<f32>(static_cast<f64>(k) / static_cast<f64>(inBetweens + 1U));
    Image frame;
    if (!interpolate(previous_, next, position, frame, error)) {
      return false;
    }
    generated.push_back(std::move(frame));
  }
  for (Image& frame : generated) {
    out.push_back(std::move(frame));
  }
  previous_ = next;
  error.clear();
  return true;
}

}  // namespace kimia
