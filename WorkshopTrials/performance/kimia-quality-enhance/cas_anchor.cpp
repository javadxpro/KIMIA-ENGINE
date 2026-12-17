// CasSetup anchor: pulls the real AMD FidelityFX CAS headers (MIT, see
// LICENSE.txt in the reference checkout) and exposes the sharpness->peak
// constant so the crosscheck tool can verify kimia::qualityEnhancePeak
// against the shipping formula. Compiled with -w: third-party headers are
// not ours to keep warning-clean.
#include <cstdint>
#include <cstring>
#include <math.h>      // ffx_a.h expects C math in the global namespace
#include <stdlib.h>

#define A_CPU 1
#include "ffx_a.h"
#include "ffx_cas.h"

extern "C" int casAnchorPeak(float sharpness, double* peakOut) {
  varAU4(const0);
  varAU4(const1);
  CasSetup(const0, const1, sharpness, 1920.0f, 1080.0f, 1920.0f, 1080.0f);
  float sharp = 0.0f;
  std::memcpy(&sharp, &const1[0], sizeof(sharp));
  *peakOut = static_cast<double>(sharp);
  return 1;
}
