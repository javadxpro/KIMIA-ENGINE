#include <kimia/ColorPipeline.h>
#include <kimia/EdgeSmooth.h>
#include <kimia/JobSystem.h>
#include <kimia/SoftwareCulling.h>
#include <kimia/SoftwareQuality.h>
#include <kimia_test.h>

#include <cmath>
#include <string>
#include <vector>

namespace {
kimia::MeshData diagonalTriangle() {
  kimia::MeshData mesh;
  mesh.positions = {{-0.8, -0.8, 0.0}, {0.8, -0.8, 0.0}, {-0.8, 0.8, 0.0}};
  mesh.normals = {{0.0, 0.0, 1.0}, {0.0, 0.0, 1.0}, {0.0, 0.0, 1.0}};
  mesh.indices = {0U, 1U, 2U};
  return mesh;
}
kimia::RenderScene triangleScene(const kimia::MeshData& mesh) {
  kimia::RenderScene scene;
  scene.cameraPosition = {0.0, 0.0, 3.0};
  scene.view = kimia::Mat4::lookAt(scene.cameraPosition, {0.0, 0.0, 0.0}, {0.0, 1.0, 0.0});
  scene.projection = kimia::Mat4::perspective(1.5707963267948966, 1.0, 0.1, 100.0);
  scene.objects.push_back({&mesh, kimia::Mat4{}, {1.0, 1.0, 1.0}, 0.5});
  return scene;
}
}  // namespace

KIMIA_TEST(software_ssaa_resolves_real_render_in_display_linear) {
  const auto mesh = diagonalTriangle();
  const auto scene = triangleScene(mesh);
  const kimia::Vec3 black{0.0, 0.0, 0.0};
  kimia::Image high, result;
  std::string error;
  KIMIA_REQUIRE(kimia::renderSoftware(scene, 64, 64, black, high));
  KIMIA_REQUIRE(kimia::renderSoftwareSupersampled2x(scene, 32, 32, black, 32U * 32U * 47U, result, error));
  KIMIA_REQUIRE(error.empty());
  KIMIA_REQUIRE(result.width == 32 && result.height == 32 && result.channels == 3);
  bool sawMixed = false;
  for (kimia::i32 y = 0; y < 32; ++y) {
    for (kimia::i32 x = 0; x < 32; ++x) {
      for (kimia::i32 c = 0; c < 3; ++c) {
        const auto a = high.at(2 * x, 2 * y)[c];
        const auto b = high.at(2 * x + 1, 2 * y)[c];
        const auto d = high.at(2 * x, 2 * y + 1)[c];
        const auto e = high.at(2 * x + 1, 2 * y + 1)[c];
        const auto decode = [](kimia::u8 v) { return kimia::srgbDecode(static_cast<kimia::f64>(v) / 255.0); };
        const auto expected = static_cast<kimia::i32>(std::lround(kimia::srgbEncode(
            (decode(a) + decode(b) + decode(d) + decode(e)) / 4.0) * 255.0));
        KIMIA_REQUIRE(result.at(x, y)[c] == expected);
        if (c == 0 && (a != b || a != d || a != e)) {
          sawMixed = true;
          KIMIA_REQUIRE(result.at(x, y)[c] > 0);
        }
      }
    }
  }
  KIMIA_REQUIRE(sawMixed);
}

KIMIA_TEST(software_ssaa_flat_background_is_preserved) {
  kimia::RenderScene scene;
  kimia::Image native, result;
  std::string error = "old";
  const kimia::Vec3 color{0.5, 0.25, 0.1};
  KIMIA_REQUIRE(kimia::renderSoftware(scene, 5, 3, color, native));
  KIMIA_REQUIRE(kimia::renderSoftwareSupersampled2x(scene, 5, 3, color, 5U * 3U * 47U, result, error));
  KIMIA_REQUIRE(result.pixels == native.pixels);
  KIMIA_REQUIRE(error.empty());
}

KIMIA_TEST(software_ssaa_rejects_invalid_sizes_and_budget_without_modifying_output) {
  kimia::RenderScene scene;
  kimia::Image output;
  output.width = 1;
  output.height = 1;
  output.channels = 3;
  output.pixels = {1, 2, 3};
  const auto pixels = output.pixels;
  std::string error;
  KIMIA_REQUIRE(!kimia::renderSoftwareSupersampled2x(scene, 0, 10, {}, 10000, output, error));
  KIMIA_REQUIRE(!error.empty() && output.width == 1 && output.pixels == pixels);
  KIMIA_REQUIRE(!kimia::renderSoftwareSupersampled2x(scene, 4097, 1, {}, 1000000, output, error));
  KIMIA_REQUIRE(!kimia::renderSoftwareSupersampled2x(scene, 2, 2, {}, 187, output, error));
  KIMIA_REQUIRE(!error.empty() && output.width == 1 && output.pixels == pixels);
}

KIMIA_TEST(software_ssaa_handles_transparency_and_has_no_temporal_history) {
  const auto mesh = diagonalTriangle();
  auto scene = triangleScene(mesh);
  const kimia::Vec3 clear{0.1, 0.2, 0.3};
  kimia::Image opaque, translucent, moved, repeated;
  std::string error;
  constexpr kimia::usize budget = 32U * 32U * 47U;
  KIMIA_REQUIRE(kimia::renderSoftwareSupersampled2x(scene, 32, 32, clear, budget, opaque, error));
  scene.objects[0].alpha = 0.4;
  KIMIA_REQUIRE(kimia::renderSoftwareSupersampled2x(scene, 32, 32, clear, budget, translucent, error));
  KIMIA_REQUIRE(translucent.pixels != opaque.pixels);
  scene.objects[0].model = kimia::Mat4::translation({0.4, 0.0, 0.0});
  KIMIA_REQUIRE(kimia::renderSoftwareSupersampled2x(scene, 32, 32, clear, budget, moved, error));
  KIMIA_REQUIRE(moved.pixels != translucent.pixels);
  scene.objects[0].model = kimia::Mat4{};
  KIMIA_REQUIRE(kimia::renderSoftwareSupersampled2x(scene, 32, 32, clear, budget, repeated, error));
  KIMIA_REQUIRE(repeated.pixels == translucent.pixels);
}

KIMIA_TEST(software_quality_selects_requested_native_and_ssaa) {
  const auto mesh = diagonalTriangle();
  const auto scene = triangleScene(mesh);
  const kimia::Vec3 clear{0.0, 0.0, 0.0};
  kimia::SoftwareQualityRequest request;
  request.maxPixelBufferBytes = 32U * 32U * 47U;
  kimia::SoftwareQualityStatus status;
  kimia::Image actual, reference;
  KIMIA_REQUIRE(kimia::renderSoftwareWithQuality(scene, 32, 32, clear, request, actual, status));
  KIMIA_REQUIRE(status.requested == kimia::SoftwareAAMode::Native && status.active == kimia::SoftwareAAMode::Native);
  KIMIA_REQUIRE(!status.usedFallback && status.reason.empty());
  KIMIA_REQUIRE(kimia::renderSoftware(scene, 32, 32, clear, reference));
  KIMIA_REQUIRE(reference.pixels == actual.pixels);
  request.mode = kimia::SoftwareAAMode::Supersample2x;
  KIMIA_REQUIRE(kimia::renderSoftwareWithQuality(scene, 32, 32, clear, request, actual, status));
  KIMIA_REQUIRE(status.requested == request.mode && status.active == request.mode);
  KIMIA_REQUIRE(!status.usedFallback && status.reason.empty());
  std::string error;
  KIMIA_REQUIRE(kimia::renderSoftwareSupersampled2x(scene, 32, 32, clear, request.maxPixelBufferBytes,
                                                     reference, error));
  KIMIA_REQUIRE(reference.pixels == actual.pixels);
}

KIMIA_TEST(software_quality_fallback_is_visible_and_matches_native) {
  const auto mesh = diagonalTriangle();
  const auto scene = triangleScene(mesh);
  const kimia::Vec3 clear{0.0, 0.0, 0.0};
  kimia::SoftwareQualityRequest request;
  request.mode = kimia::SoftwareAAMode::Supersample2x;
  request.maxPixelBufferBytes = 32U * 32U * (3U + sizeof(kimia::f64));
  kimia::SoftwareQualityStatus status;
  kimia::Image actual, reference;
  KIMIA_REQUIRE(kimia::renderSoftwareWithQuality(scene, 32, 32, clear, request, actual, status));
  KIMIA_REQUIRE(status.requested == request.mode && status.active == kimia::SoftwareAAMode::Native);
  KIMIA_REQUIRE(status.usedFallback && !status.reason.empty());
  KIMIA_REQUIRE(kimia::renderSoftware(scene, 32, 32, clear, reference));
  KIMIA_REQUIRE(reference.pixels == actual.pixels);
}

KIMIA_TEST(software_quality_failure_is_transactional_and_clears_stale_status) {
  kimia::RenderScene scene;
  kimia::Image out;
  out.width = 1;
  out.height = 1;
  out.channels = 3;
  out.pixels = {1, 2, 3};
  const auto pixels = out.pixels;
  kimia::SoftwareQualityRequest request;
  request.mode = kimia::SoftwareAAMode::Supersample2x;
  request.maxPixelBufferBytes = 2U * 2U * (3U + sizeof(kimia::f64));
  request.allowNativeFallback = false;
  kimia::SoftwareQualityStatus status;
  status.active = kimia::SoftwareAAMode::Native;
  status.usedFallback = true;
  KIMIA_REQUIRE(!kimia::renderSoftwareWithQuality(scene, 2, 2, {}, request, out, status));
  KIMIA_REQUIRE(out.width == 1 && out.pixels == pixels);
  KIMIA_REQUIRE(status.active == kimia::SoftwareAAMode::None && !status.usedFallback && !status.reason.empty());
  request.allowNativeFallback = true;
  request.maxPixelBufferBytes = 0;
  KIMIA_REQUIRE(!kimia::renderSoftwareWithQuality(scene, 2, 2, {}, request, out, status));
  KIMIA_REQUIRE(status.active == kimia::SoftwareAAMode::None && !status.usedFallback);
  KIMIA_REQUIRE(status.reason.find("native fallback failed") != std::string::npos && out.pixels == pixels);
  request.mode = static_cast<kimia::SoftwareAAMode>(999);
  KIMIA_REQUIRE(!kimia::renderSoftwareWithQuality(scene, 2, 2, {}, request, out, status));
  KIMIA_REQUIRE(status.active == kimia::SoftwareAAMode::None && !status.usedFallback && out.pixels == pixels);
  request.mode = kimia::SoftwareAAMode::Native;
  request.maxPixelBufferBytes = 1024;
  KIMIA_REQUIRE(!kimia::renderSoftwareWithQuality(scene, -1, 2, {}, request, out, status));
  KIMIA_REQUIRE(status.active == kimia::SoftwareAAMode::None && !status.reason.empty() && out.pixels == pixels);
}

KIMIA_TEST(software_quality_ssaa_reduces_triangle_error_against_8x_reference) {
  const auto mesh = diagonalTriangle();
  const auto scene = triangleScene(mesh);
  const kimia::Vec3 clear{0.0, 0.0, 0.0};
  kimia::Image high, native, ssaa;
  kimia::SoftwareQualityStatus status;
  kimia::SoftwareQualityRequest request;
  request.maxPixelBufferBytes = 32U * 32U * 47U;
  KIMIA_REQUIRE(kimia::renderSoftware(scene, 256, 256, clear, high));
  KIMIA_REQUIRE(kimia::renderSoftwareWithQuality(scene, 32, 32, clear, request, native, status));
  request.mode = kimia::SoftwareAAMode::Supersample2x;
  KIMIA_REQUIRE(kimia::renderSoftwareWithQuality(scene, 32, 32, clear, request, ssaa, status));
  kimia::f64 nativeError = 0.0;
  kimia::f64 ssaaError = 0.0;
  for (kimia::i32 y = 0; y < 32; ++y) {
    for (kimia::i32 x = 0; x < 32; ++x) {
      for (kimia::i32 c = 0; c < 3; ++c) {
        kimia::f64 reference = 0.0;
        for (kimia::i32 dy = 0; dy < 8; ++dy) {
          for (kimia::i32 dx = 0; dx < 8; ++dx) {
            reference += kimia::srgbDecode(static_cast<kimia::f64>(high.at(8 * x + dx, 8 * y + dy)[c]) / 255.0);
          }
        }
        reference /= 64.0;
        const kimia::f64 a = kimia::srgbDecode(static_cast<kimia::f64>(native.at(x, y)[c]) / 255.0) - reference;
        const kimia::f64 b = kimia::srgbDecode(static_cast<kimia::f64>(ssaa.at(x, y)[c]) / 255.0) - reference;
        nativeError += a * a;
        ssaaError += b * b;
      }
    }
  }
  constexpr kimia::f64 channels = 32.0 * 32.0 * 3.0;
  std::printf("triangle display-linear MSE: native=%.9f ssaa2x=%.9f (8x reference)\n",
              nativeError / channels, ssaaError / channels);
  KIMIA_REQUIRE(nativeError > 0.0 && ssaaError < nativeError);
}

KIMIA_TEST(software_quality_preserves_all_constant_srgb_bytes) {
  kimia::RenderScene scene;
  kimia::SoftwareQualityRequest request;
  request.mode = kimia::SoftwareAAMode::Supersample2x;
  request.maxPixelBufferBytes = 47;
  kimia::SoftwareQualityStatus status;
  for (int value = 0; value <= 255; ++value) {
    const kimia::f64 linear = kimia::srgbDecode(static_cast<kimia::f64>(value) / 255.0);
    kimia::Image image;
    KIMIA_REQUIRE(kimia::renderSoftwareWithQuality(scene, 1, 1, {linear, linear, linear}, request, image, status));
    KIMIA_REQUIRE(image.pixels.size() == 3U);
    KIMIA_REQUIRE(image.pixels[0] == value && image.pixels[1] == value && image.pixels[2] == value);
  }
}

// --- optional side culling composed with the quality pipeline ---

namespace {
kimia::RenderScene mixedScene(const kimia::MeshData& mesh) {
  kimia::RenderScene scene = triangleScene(mesh);
  scene.objects.push_back({&mesh, kimia::Mat4::translation({40.0, 0.0, 0.0}), {0.0, 1.0, 0.0}, 0.5});
  scene.objects.push_back({&mesh, kimia::Mat4::translation({-40.0, 0.0, 0.0}), {0.0, 0.0, 1.0}, 0.5});
  return scene;
}
}

KIMIA_TEST(software_quality_culling_matches_unculled_paths) {
  const auto mesh = diagonalTriangle();
  const auto scene = mixedScene(mesh);
  const kimia::Vec3 black{0.0, 0.0, 0.0};
  kimia::JobSystem pool(2U, 16U);
  kimia::Image off, side, parallel;
  kimia::SoftwareQualityStatus offStatus, sideStatus, parallelStatus;
  kimia::SoftwareQualityRequest request;
  request.maxPixelBufferBytes = 64U * 64U * 47U;
  request.mode = kimia::SoftwareAAMode::Native;
  KIMIA_REQUIRE(kimia::renderSoftwareWithQuality(scene, 64, 64, black, request, off, offStatus));
  KIMIA_REQUIRE(offStatus.activeCulling == kimia::SoftwareCullingMode::Off && offStatus.culledObjects == 0U);
  request.culling = kimia::SoftwareCullingMode::SideCulling;
  KIMIA_REQUIRE(kimia::renderSoftwareWithQuality(scene, 64, 64, black, request, side, sideStatus));
  KIMIA_REQUIRE(sideStatus.activeCulling == kimia::SoftwareCullingMode::SideCulling);
  KIMIA_REQUIRE(sideStatus.culledObjects == 2U && sideStatus.uncertainObjects == 0U);
  request.culling = kimia::SoftwareCullingMode::ParallelSideCulling;
  request.jobs = &pool;
  KIMIA_REQUIRE(kimia::renderSoftwareWithQuality(scene, 64, 64, black, request, parallel, parallelStatus));
  KIMIA_REQUIRE(parallelStatus.activeCulling == kimia::SoftwareCullingMode::ParallelSideCulling);
  KIMIA_REQUIRE(parallelStatus.culledObjects == 2U);
  KIMIA_REQUIRE(off.pixels == side.pixels && off.pixels == parallel.pixels);

  request.mode = kimia::SoftwareAAMode::Supersample2x;
  kimia::Image ssaaOff, ssaaSide;
  kimia::SoftwareQualityStatus ssaaOffStatus, ssaaSideStatus;
  request.culling = kimia::SoftwareCullingMode::Off;
  request.jobs = nullptr;
  KIMIA_REQUIRE(kimia::renderSoftwareWithQuality(scene, 64, 64, black, request, ssaaOff, ssaaOffStatus));
  request.culling = kimia::SoftwareCullingMode::SideCulling;
  KIMIA_REQUIRE(kimia::renderSoftwareWithQuality(scene, 64, 64, black, request, ssaaSide, ssaaSideStatus));
  KIMIA_REQUIRE(ssaaOffStatus.active == kimia::SoftwareAAMode::Supersample2x &&
                ssaaSideStatus.active == kimia::SoftwareAAMode::Supersample2x);
  KIMIA_REQUIRE(ssaaOff.pixels == ssaaSide.pixels);
}

KIMIA_TEST(software_quality_culling_composes_with_ssaa_fallback) {
  const auto mesh = diagonalTriangle();
  const auto scene = mixedScene(mesh);
  const kimia::Vec3 black{0.0, 0.0, 0.0};
  kimia::SoftwareQualityRequest request;
  request.mode = kimia::SoftwareAAMode::Supersample2x;
  request.maxPixelBufferBytes = 64U * 64U * 20U;  // native fits, 2x does not
  request.culling = kimia::SoftwareCullingMode::SideCulling;
  kimia::Image fallback, direct;
  kimia::SoftwareQualityStatus status, directStatus;
  KIMIA_REQUIRE(kimia::renderSoftwareWithQuality(scene, 64, 64, black, request, fallback, status));
  KIMIA_REQUIRE(status.usedFallback && status.active == kimia::SoftwareAAMode::Native);
  KIMIA_REQUIRE(status.activeCulling == kimia::SoftwareCullingMode::SideCulling);
  KIMIA_REQUIRE(status.culledObjects == 2U && !status.reason.empty());
  request.mode = kimia::SoftwareAAMode::Native;
  KIMIA_REQUIRE(kimia::renderSoftwareWithQuality(scene, 64, 64, black, request, direct, directStatus));
  KIMIA_REQUIRE(fallback.pixels == direct.pixels);
}

KIMIA_TEST(software_quality_rejects_culling_misuse_transactionally) {
  const auto mesh = diagonalTriangle();
  const auto scene = mixedScene(mesh);
  const kimia::Vec3 black{0.0, 0.0, 0.0};
  kimia::Image out;
  out.width = 1;
  out.height = 1;
  out.channels = 3;
  out.pixels = {7U, 7U, 7U};
  kimia::SoftwareQualityStatus status;
  kimia::SoftwareQualityRequest request;
  request.maxPixelBufferBytes = 64U * 64U * 47U;
  request.culling = kimia::SoftwareCullingMode::ParallelSideCulling;
  KIMIA_REQUIRE(!kimia::renderSoftwareWithQuality(scene, 64, 64, black, request, out, status));
  KIMIA_REQUIRE(out.pixels == std::vector<kimia::u8>({7U, 7U, 7U}) && !status.reason.empty());
  request.culling = static_cast<kimia::SoftwareCullingMode>(99);
  KIMIA_REQUIRE(!kimia::renderSoftwareWithQuality(scene, 64, 64, black, request, out, status));
  KIMIA_REQUIRE(out.pixels == std::vector<kimia::u8>({7U, 7U, 7U}) && !status.reason.empty());
  request.culling = kimia::SoftwareCullingMode::SideCulling;
  KIMIA_REQUIRE(!kimia::renderSoftwareWithQuality(scene, 0, 64, black, request, out, status));
  KIMIA_REQUIRE(out.pixels == std::vector<kimia::u8>({7U, 7U, 7U}) && !status.reason.empty());
  KIMIA_REQUIRE(status.activeCulling == kimia::SoftwareCullingMode::Off);  // never reached culling
}

KIMIA_TEST(software_quality_culling_filter_leaves_source_intact) {
  const auto mesh = diagonalTriangle();
  auto scene = mixedScene(mesh);
  const auto before = scene.objects.size();
  kimia::RenderScene visible;
  kimia::SoftwareCullingStats stats;
  std::string error;
  KIMIA_REQUIRE(kimia::filterSoftwareSceneSideCulling(scene, 64, 64, visible, stats, error));
  KIMIA_REQUIRE(error.empty() && scene.objects.size() == before);
  KIMIA_REQUIRE(visible.objects.size() == 1U && visible.objects[0].mesh == &mesh);
  KIMIA_REQUIRE(stats.totalObjects == 3U && stats.rejectedObjects == 2U);
  kimia::JobSystem pool(2U, 16U);
  kimia::RenderScene parallelVisible;
  kimia::SoftwareCullingStats parallelStats;
  KIMIA_REQUIRE(kimia::filterSoftwareSceneSideCulling(scene, 64, 64, pool, parallelVisible, parallelStats, error));
  KIMIA_REQUIRE(parallelVisible.objects.size() == 1U && parallelStats.rejectedObjects == 2U);
}

KIMIA_TEST(software_quality_edge_smooth_post_pass_matches_module) {
  // Wiring proof: the requested post-pass must be exactly EdgeSmooth applied
  // to the resolved frame, byte for byte.
  const auto mesh = diagonalTriangle();
  const auto scene = triangleScene(mesh);
  const kimia::Vec3 black{0.0, 0.0, 0.0};
  kimia::SoftwareQualityRequest request;
  request.maxPixelBufferBytes = 48U * 48U * 47U;
  kimia::Image baseline, smoothed;
  kimia::SoftwareQualityStatus status;
  KIMIA_REQUIRE(kimia::renderSoftwareWithQuality(scene, 48, 48, black, request, baseline, status));
  KIMIA_REQUIRE(!status.edgeSmoothApplied);
  kimia::EdgeSmoothOptions smooth;
  smooth.strength = 0.75f;
  smooth.lumaThreshold = 16;
  kimia::Image expected;
  std::string error;
  KIMIA_REQUIRE(kimia::smoothEdges(baseline, smooth, 1U << 28, expected, error));
  KIMIA_REQUIRE(expected.pixels != baseline.pixels);  // the scene has real edges
  request.edgeSmoothStrength = 0.75f;
  request.edgeSmoothThreshold = 16;
  KIMIA_REQUIRE(kimia::renderSoftwareWithQuality(scene, 48, 48, black, request, smoothed, status));
  KIMIA_REQUIRE(status.edgeSmoothApplied);
  KIMIA_REQUIRE(smoothed.pixels == expected.pixels);
}

KIMIA_TEST(software_quality_edge_smooth_zero_is_byte_identical) {
  const auto mesh = diagonalTriangle();
  const auto scene = triangleScene(mesh);
  const kimia::Vec3 black{0.0, 0.0, 0.0};
  kimia::SoftwareQualityRequest plain;
  plain.maxPixelBufferBytes = 32U * 32U * 47U;
  kimia::SoftwareQualityRequest zero;
  zero.edgeSmoothStrength = 0.0f;
  zero.maxPixelBufferBytes = 32U * 32U * 47U;
  kimia::Image a, b;
  kimia::SoftwareQualityStatus status;
  KIMIA_REQUIRE(kimia::renderSoftwareWithQuality(scene, 32, 32, black, plain, a, status));
  KIMIA_REQUIRE(kimia::renderSoftwareWithQuality(scene, 32, 32, black, zero, b, status));
  KIMIA_REQUIRE(a.pixels == b.pixels);
  KIMIA_REQUIRE(!status.edgeSmoothApplied);
}

KIMIA_TEST(software_quality_edge_smooth_validation_is_transactional) {
  const auto mesh = diagonalTriangle();
  const auto scene = triangleScene(mesh);
  kimia::SoftwareQualityRequest request;
  request.edgeSmoothStrength = 1.01f;
  request.maxPixelBufferBytes = 8U * 8U * 47U;
  kimia::Image out;
  out.width = 1;
  out.height = 1;
  out.channels = 3;
  out.pixels = {7U, 7U, 7U};
  const auto sentinel = out.pixels;
  kimia::SoftwareQualityStatus status;
  KIMIA_REQUIRE(!kimia::renderSoftwareWithQuality(scene, 8, 8, {}, request, out, status));
  KIMIA_REQUIRE(out.pixels == sentinel && !status.reason.empty());
  request.edgeSmoothStrength = -0.01f;
  KIMIA_REQUIRE(!kimia::renderSoftwareWithQuality(scene, 8, 8, {}, request, out, status));
  KIMIA_REQUIRE(out.pixels == sentinel && !status.reason.empty());
}
