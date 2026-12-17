#pragma once

#include <kimia/Image.h>
#include <kimia/Types.h>

#include <string>

namespace kimia {

// Opt-in CPU quality enhancer: contrast-adaptive sharpening (CAS-style) that
// boosts the perceived quality of an already-rendered or already-cooked
// image without changing its size. It is the "افزایندهٔ کیفیت" stage of the
// Kimia image technologies (before frame generation / edge softening) and,
// like the rest of the opt-in pipeline steps, it is a pure function: not
// connected to the asset pipeline or the renderer, no GPU, no threads.
//
// Algorithm (documented spec; the crosscheck reference implements the same
// spec independently and the sharpness curve is anchored to AMD's FidelityFX
// CAS `CasSetup`):
//   * Input is u8 RGB (3 channels) or RGBA (4 channels), dimensions
//     1..8192, pixels exactly width*height*channels bytes. RGBA alpha is
//     copied through untouched.
//   * Values are processed as f64 in the stored (perceptually-encoded) 0..1
//     byte space — the space CAS is designed for. No colour conversion.
//   * Per pixel, with clamp-to-edge 3x3 neighbourhood (b/d/e/f/h are the
//     cross and centre; corners are not used by this variant):
//         mn = min(b, d, e, f, h)        mx = max(b, d, e, f, h)
//         amp = sqrt(saturate(min(mn, 1 - mx) / mx))    (amp = 0 if mx == 0)
//         w   = amp(green) * peak        peak = -1 / (8 - 3 * sharpness)
//         out = saturate(((b + d + f + h) * w + e) / (1 + 4 * w))
//     The shared weight comes from the green channel (the default FidelityFX
//     CAS variant). Flat regions are preserved exactly, and the min/max clamp
//     keeps overshoot inside the local range (no ringing beyond it).
//   * Output bytes are round-to-nearest (half up) of out * 255.
//
// `sharpness` is 0..1 (0 = mild / lower ringing, 1 = strongest), the same
// tuning knob FidelityFX CAS documents; out-of-range is an error, not a
// silent clamp. Aliasing (out == input) is supported and the operation is
// transactional: on any failure `out` is left unchanged.
enum class QualityEnhanceStatus {
  Success,
  InvalidInput,
  BudgetExceeded,
};

struct QualityEnhanceOptions {
  f32 sharpness = 0.5f;
};

QualityEnhanceStatus enhanceQuality(const Image& input,
                                    const QualityEnhanceOptions& options,
                                    usize maxOutputBytes, Image& out,
                                    std::string& error);

// The sharpness -> peak mapping (the value the filter's weight is multiplied
// by), exposed so tests and crosscheck tools can verify it against the
// FidelityFX CAS `CasSetup` constant. Returns 0 for out-of-range sharpness.
f64 qualityEnhancePeak(f32 sharpness);

}  // namespace kimia
