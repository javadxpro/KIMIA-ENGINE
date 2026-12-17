#include <kimia/SoftwareCulling.h>
#include <kimia/JobSystem.h>
#include <kimia/Visibility.h>
#include <kimia_test.h>

#include <cmath>
#include <limits>
#include <string>

namespace {
kimia::MeshData triangle() {
  kimia::MeshData mesh;
  mesh.positions = {{-0.8, -0.8, 0.0}, {0.8, -0.8, 0.0}, {-0.8, 0.8, 0.0}};
  mesh.normals = {{0.0, 0.0, 1.0}, {0.0, 0.0, 1.0}, {0.0, 0.0, 1.0}};
  mesh.indices = {0U, 1U, 2U};
  return mesh;
}
}

KIMIA_TEST(software_culling_skips_only_obviously_offscreen_objects) {
  const auto mesh = triangle();
  kimia::RenderScene scene;
  scene.cameraPosition = {0.0, 0.0, 3.0};
  scene.view = kimia::Mat4::lookAt(scene.cameraPosition, {0.0, 0.0, 0.0}, {0.0, 1.0, 0.0});
  scene.projection = kimia::Mat4::perspective(1.2, 1.0, 0.1, 100.0);
  scene.objects.push_back({&mesh, {}, {1.0, 0.0, 0.0}, 0.5});
  scene.objects.push_back({&mesh, kimia::Mat4::translation({40.0, 0.0, 0.0}), {0.0, 1.0, 0.0}, 0.5});
  scene.objects.push_back({&mesh, kimia::Mat4::translation({-40.0, 0.0, 0.0}), {0.0, 0.0, 1.0}, 0.5});
  scene.objects.back().alpha = 0.4;
  kimia::Image reference, actual;
  kimia::SoftwareCullingStats stats;
  std::string error;
  KIMIA_REQUIRE(kimia::renderSoftware(scene, 64, 64, {}, reference));
  KIMIA_REQUIRE(kimia::renderSoftwareWithSideCulling(scene, 64, 64, {}, actual, stats, error));
  KIMIA_REQUIRE(actual.pixels == reference.pixels && stats.totalObjects == 3U && stats.rejectedObjects == 2U);
  KIMIA_REQUIRE(stats.uncertainObjects == 0U && error.empty());
}

KIMIA_TEST(software_culling_handles_rotations_motion_and_transparency) {
  const auto mesh = triangle();
  kimia::RenderScene scene;
  scene.cameraPosition = {0.0, 0.0, 3.0};
  scene.view = kimia::Mat4::lookAt(scene.cameraPosition, {0.0, 0.0, 0.0}, {0.0, 1.0, 0.0});
  scene.projection = kimia::Mat4::perspective(1.3, 1.0, 0.1, 40.0);
  for (int frame = 0; frame < 60; ++frame) {
    scene.objects.clear();
    for (int i = 0; i < 9; ++i) {
      const double x = (static_cast<double>(i) - 4.0) * 1.7 + static_cast<double>(frame) * 0.09;
      const double z = 0.5 * std::sin(static_cast<double>(frame + i));
      const auto model = kimia::Mat4::translation({x, 0.15 * static_cast<double>(i - 4), z}) *
                         kimia::Mat4::rotationZ(static_cast<double>(i + frame) * 0.07) *
                         kimia::Mat4::scaling({i % 2 == 0 ? -1.0 : 1.0, 1.0, 1.0});
      scene.objects.push_back({&mesh, model, {0.2, 0.6, 0.9}, 0.5});
      scene.objects.back().alpha = i % 3 == 0 ? 0.4 : 1.0;
    }
    kimia::Image reference, actual;
    kimia::SoftwareCullingStats stats;
    std::string error;
    KIMIA_REQUIRE(kimia::renderSoftware(scene, 80, 80, {}, reference));
    KIMIA_REQUIRE(kimia::renderSoftwareWithSideCulling(scene, 80, 80, {}, actual, stats, error));
    KIMIA_REQUIRE(reference.pixels == actual.pixels && stats.totalObjects == 9U);
  }
}

KIMIA_TEST(software_culling_preserves_unknown_models_and_failure_output) {
  const auto mesh = triangle();
  kimia::RenderScene scene;
  scene.objects.push_back({nullptr, {}, {1.0, 1.0, 1.0}, 0.5});
  auto model = kimia::Mat4::translation({30.0, 0.0, 0.0});
  model.at(0, 3) = 0.1;
  scene.objects.push_back({&mesh, model, {1.0, 1.0, 1.0}, 0.5});
  kimia::Image out;
  out.width = 1;
  out.height = 1;
  out.channels = 3;
  out.pixels = {1, 2, 3};
  kimia::SoftwareCullingStats stats;
  std::string error;
  KIMIA_REQUIRE(!kimia::renderSoftwareWithSideCulling(scene, 0, 2, {}, out, stats, error));
  KIMIA_REQUIRE(out.width == 1 && out.pixels[0] == 1 && !error.empty());
  KIMIA_REQUIRE(kimia::renderSoftwareWithSideCulling(scene, 20, 20, {}, out, stats, error));
  KIMIA_REQUIRE(stats.uncertainObjects == 2U && stats.rejectedObjects == 0U && error.empty());
}

KIMIA_TEST(software_culling_recomputes_mutated_mesh_bounds) {
  auto mesh = triangle();
  for (auto& p : mesh.positions) p.x += 30.0;
  kimia::RenderScene scene;
  scene.objects.push_back({&mesh, {}, {1.0, 0.2, 0.1}, 0.5});
  scene.objects.back().dynamic = true;
  kimia::Image result, reference;
  kimia::SoftwareCullingStats stats;
  std::string error;
  KIMIA_REQUIRE(kimia::renderSoftwareWithSideCulling(scene, 48, 48, {}, result, stats, error));
  KIMIA_REQUIRE(stats.rejectedObjects == 1U);
  for (auto& p : mesh.positions) p.x -= 30.0;
  KIMIA_REQUIRE(kimia::renderSoftware(scene, 48, 48, {}, reference));
  KIMIA_REQUIRE(kimia::renderSoftwareWithSideCulling(scene, 48, 48, {}, result, stats, error));
  KIMIA_REQUIRE(stats.rejectedObjects == 0U && reference.pixels == result.pixels);
}

KIMIA_TEST(software_culling_parallel_matches_serial_and_worker_fallback) {
  auto mesh = triangle();
  kimia::RenderScene scene;
  scene.cameraPosition = {0.0, 0.0, 3.0};
  scene.view = kimia::Mat4::lookAt(scene.cameraPosition, {0.0, 0.0, 0.0}, {0.0, 1.0, 0.0});
  scene.projection = kimia::Mat4::perspective(1.2, 1.0, 0.1, 100.0);
  for (int i = 0; i < 50; ++i) {
    scene.objects.push_back({&mesh, kimia::Mat4::translation({static_cast<double>(i - 25), 0.0, 0.0}),
                             {0.2, 0.6, 0.9}, 0.5});
    scene.objects.back().alpha = i % 2 == 0 ? 0.5 : 1.0;
    scene.objects.back().dynamic = true;
  }
  scene.objects.push_back({nullptr, {}, {}, 0.5});
  kimia::JobSystem pool(4, 2);
  for (int frame = 0; frame < 8; ++frame) {
    for (auto& vertex : mesh.positions) vertex.x += 0.07;
    kimia::Image reference, result;
    kimia::SoftwareCullingStats a, b;
    std::string error;
    KIMIA_REQUIRE(kimia::renderSoftwareWithSideCulling(scene, 48, 48, {}, reference, a, error));
    KIMIA_REQUIRE(kimia::renderSoftwareWithParallelSideCulling(scene, 48, 48, {}, pool, result, b, error));
    KIMIA_REQUIRE(reference.pixels == result.pixels && a.totalObjects == b.totalObjects &&
                  a.rejectedObjects == b.rejectedObjects && a.uncertainObjects == b.uncertainObjects);
  }
  kimia::Image reference, result;
  kimia::SoftwareCullingStats a, b;
  std::string error;
  KIMIA_REQUIRE(kimia::renderSoftwareWithSideCulling(scene, 48, 48, {}, reference, a, error));
  bool success = false;
  std::future<void> task;
  KIMIA_REQUIRE(pool.trySubmit([&] {
    success = kimia::renderSoftwareWithParallelSideCulling(scene, 48, 48, {}, pool, result, b, error);
  }, task));
  task.get();
  KIMIA_REQUIRE(success && result.pixels == reference.pixels && a.rejectedObjects == b.rejectedObjects);
  KIMIA_REQUIRE(pool.shutdown());
  KIMIA_REQUIRE(kimia::renderSoftwareWithParallelSideCulling(scene, 48, 48, {}, pool, result, b, error));
  KIMIA_REQUIRE(result.pixels == reference.pixels && a.rejectedObjects == b.rejectedObjects);
}

KIMIA_TEST(software_culling_side_guard_eye_plane_and_invalid_inputs) {
  const kimia::LocalBounds nearEdge{{1.01, 0.0, 0.0}, {1.02, 0.1, 0.1}};
  KIMIA_REQUIRE(kimia::testClipSides(nearEdge, {}, 0.05, 0.05) == kimia::VisibilityResult::MaybeVisible);
  KIMIA_REQUIRE(kimia::testClipSides(nearEdge, {}, 0.0, 0.0) == kimia::VisibilityResult::Outside);
  const kimia::LocalBounds crossesEye{{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}};
  const auto projection = kimia::Mat4::perspective(1.0, 1.0, 0.1, 20.0);
  KIMIA_REQUIRE(kimia::testClipSides(crossesEye, projection, 0.0, 0.0) == kimia::VisibilityResult::MaybeVisible);
  KIMIA_REQUIRE(kimia::testClipSides(nearEdge, {}, std::numeric_limits<double>::quiet_NaN(), 0.0) ==
                kimia::VisibilityResult::Invalid);
}
