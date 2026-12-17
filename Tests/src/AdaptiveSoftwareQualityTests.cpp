#include <kimia/AdaptiveSoftwareQuality.h>
#include <kimia_test.h>

#include <limits>

namespace {
using kimia::AdaptiveSoftwareQuality;
using kimia::SoftwareAAMode;
using kimia::SoftwareQualityStatus;
constexpr kimia::usize kBudget = 16U * 1024U * 1024U;
SoftwareQualityStatus status(SoftwareAAMode mode) {
  SoftwareQualityStatus result;
  result.requested = result.active = mode;
  return result;
}
void fastFrame(AdaptiveSoftwareQuality& policy) {
  const auto mode = policy.requestForFrame(64, 64, kBudget);
  policy.observe(1.0, true, status(mode));
}
void promote(AdaptiveSoftwareQuality& policy) {
  for (int i = 0; i < 120; ++i) fastFrame(policy);
}
}

KIMIA_TEST(adaptive_software_quality_promotes_only_after_sustained_headroom) {
  AdaptiveSoftwareQuality policy(20.0);
  for (int i = 0; i < 119; ++i) {
    KIMIA_REQUIRE(policy.requestForFrame(64, 64, kBudget) == SoftwareAAMode::Native);
    policy.observe(1.0, true, status(SoftwareAAMode::Native));
  }
  KIMIA_REQUIRE(policy.requestForFrame(64, 64, kBudget) == SoftwareAAMode::Native);
  policy.observe(1.0, true, status(SoftwareAAMode::Native));
  KIMIA_REQUIRE(policy.requestForFrame(64, 64, kBudget) == SoftwareAAMode::Supersample2x);
  policy.observe(8.0, true, status(SoftwareAAMode::Supersample2x));
  KIMIA_REQUIRE(policy.requestForFrame(64, 64, kBudget) == SoftwareAAMode::Supersample2x);
}

KIMIA_TEST(adaptive_software_quality_degrades_and_enforces_cooldown) {
  AdaptiveSoftwareQuality policy(20.0);
  promote(policy);
  for (int i = 0; i < 3; ++i) {
    KIMIA_REQUIRE(policy.requestForFrame(64, 64, kBudget) == SoftwareAAMode::Supersample2x);
    policy.observe(17.0, true, status(SoftwareAAMode::Supersample2x));
  }
  KIMIA_REQUIRE(policy.requestForFrame(64, 64, kBudget) == SoftwareAAMode::Native);
  for (int i = 0; i < 120; ++i) fastFrame(policy);
  for (int i = 0; i < 119; ++i) fastFrame(policy);
  KIMIA_REQUIRE(policy.requestForFrame(64, 64, kBudget) == SoftwareAAMode::Native);
  fastFrame(policy);
  KIMIA_REQUIRE(policy.requestForFrame(64, 64, kBudget) == SoftwareAAMode::Supersample2x);
  policy.observe(41.0, true, status(SoftwareAAMode::Supersample2x));
  KIMIA_REQUIRE(policy.requestForFrame(64, 64, kBudget) == SoftwareAAMode::Native);
  for (int i = 0; i < 240 + 119; ++i) fastFrame(policy);
  KIMIA_REQUIRE(policy.requestForFrame(64, 64, kBudget) == SoftwareAAMode::Native);
  fastFrame(policy);
  KIMIA_REQUIRE(policy.requestForFrame(64, 64, kBudget) == SoftwareAAMode::Supersample2x);
}

KIMIA_TEST(adaptive_software_quality_stable_period_resets_backoff) {
  AdaptiveSoftwareQuality policy(20.0);
  promote(policy);
  policy.observe(41.0, true, status(SoftwareAAMode::Supersample2x));
  for (int i = 0; i < 240; ++i) fastFrame(policy);
  KIMIA_REQUIRE(policy.requestForFrame(64, 64, kBudget) == SoftwareAAMode::Supersample2x);
  for (int i = 0; i < 600; ++i) {
    const auto mode = policy.requestForFrame(64, 64, kBudget);
    policy.observe(4.0, true, status(mode));
  }
  policy.observe(41.0, true, status(SoftwareAAMode::Supersample2x));
  for (int i = 0; i < 239; ++i) fastFrame(policy);
  KIMIA_REQUIRE(policy.requestForFrame(64, 64, kBudget) == SoftwareAAMode::Native);
  fastFrame(policy);
  KIMIA_REQUIRE(policy.requestForFrame(64, 64, kBudget) == SoftwareAAMode::Supersample2x);
}

KIMIA_TEST(adaptive_software_quality_uses_consecutive_samples) {
  AdaptiveSoftwareQuality policy(20.0);
  for (int i = 0; i < 119; ++i) fastFrame(policy);
  KIMIA_REQUIRE(policy.requestForFrame(64, 64, kBudget) == SoftwareAAMode::Native);
  policy.observe(3.0, true, status(SoftwareAAMode::Native));
  fastFrame(policy);
  KIMIA_REQUIRE(policy.requestForFrame(64, 64, kBudget) == SoftwareAAMode::Native);
  promote(policy);
  KIMIA_REQUIRE(policy.requestForFrame(64, 64, kBudget) == SoftwareAAMode::Supersample2x);
  policy.observe(17.0, true, status(SoftwareAAMode::Supersample2x));
  KIMIA_REQUIRE(policy.requestForFrame(64, 64, kBudget) == SoftwareAAMode::Supersample2x);
  policy.observe(10.0, true, status(SoftwareAAMode::Supersample2x));
  KIMIA_REQUIRE(policy.requestForFrame(64, 64, kBudget) == SoftwareAAMode::Supersample2x);
  policy.observe(17.0, true, status(SoftwareAAMode::Supersample2x));
  KIMIA_REQUIRE(policy.requestForFrame(64, 64, kBudget) == SoftwareAAMode::Supersample2x);
}

KIMIA_TEST(adaptive_software_quality_fails_safe_on_fallback_and_invalid_times) {
  AdaptiveSoftwareQuality policy(20.0);
  promote(policy);
  auto fallback = status(SoftwareAAMode::Supersample2x);
  fallback.active = SoftwareAAMode::Native;
  fallback.usedFallback = true;
  policy.observe(1.0, true, fallback);
  KIMIA_REQUIRE(policy.requestForFrame(64, 64, kBudget) == SoftwareAAMode::Native);
  for (int i = 0; i < 240; ++i) fastFrame(policy);
  KIMIA_REQUIRE(policy.requestForFrame(64, 64, kBudget) == SoftwareAAMode::Supersample2x);
  policy.observe(std::numeric_limits<double>::quiet_NaN(), true, status(SoftwareAAMode::Supersample2x));
  KIMIA_REQUIRE(policy.requestForFrame(64, 64, kBudget) == SoftwareAAMode::Native);
  policy.observe(1.0, false, status(SoftwareAAMode::Native));
  KIMIA_REQUIRE(policy.requestForFrame(64, 64, kBudget) == SoftwareAAMode::Native);
}

KIMIA_TEST(adaptive_software_quality_respects_budget_size_and_reset) {
  AdaptiveSoftwareQuality policy(20.0);
  promote(policy);
  KIMIA_REQUIRE(policy.requestForFrame(64, 64, kBudget) == SoftwareAAMode::Supersample2x);
  KIMIA_REQUIRE(policy.requestForFrame(64, 64, 64U * 64U * 47U - 1U) == SoftwareAAMode::Native);
  for (int i = 0; i < 200; ++i) {
    const auto mode = policy.requestForFrame(64, 64, 64U * 64U * 47U - 1U);
    policy.observe(0.0, true, status(mode));
  }
  KIMIA_REQUIRE(policy.requestForFrame(64, 64, kBudget) == SoftwareAAMode::Native);
  promote(policy);
  KIMIA_REQUIRE(policy.requestForFrame(65, 64, kBudget) == SoftwareAAMode::Native);
  KIMIA_REQUIRE(policy.requestForFrame(4097, 1, kBudget) == SoftwareAAMode::Native);
  KIMIA_REQUIRE(policy.requestForFrame(0, 64, kBudget) == SoftwareAAMode::Native);
  policy.reset();
  KIMIA_REQUIRE(policy.requestForFrame(64, 64, kBudget) == SoftwareAAMode::Native);
  AdaptiveSoftwareQuality invalid(std::numeric_limits<double>::infinity());
  promote(invalid);
  KIMIA_REQUIRE(invalid.requestForFrame(64, 64, kBudget) == SoftwareAAMode::Native);
}

KIMIA_TEST(adaptive_software_quality_controls_real_software_render) {
  AdaptiveSoftwareQuality policy(20.0);
  kimia::RenderScene scene;
  kimia::SoftwareQualityRequest request;
  request.maxPixelBufferBytes = kBudget;
  kimia::Image image;
  kimia::SoftwareQualityStatus renderStatus;
  for (int frame = 0; frame < 121; ++frame) {
    request.mode = policy.requestForFrame(64, 64, kBudget);
    const bool ok = kimia::renderSoftwareWithQuality(scene, 64, 64, {}, request, image, renderStatus);
    KIMIA_REQUIRE(ok && renderStatus.active == request.mode && image.width == 64 && image.height == 64);
    policy.observe(1.0, ok, renderStatus);  // synthetic observation, not a speed measurement
  }
  KIMIA_REQUIRE(renderStatus.active == SoftwareAAMode::Supersample2x);
}
