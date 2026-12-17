#include <kimia/Visibility.h>
#include <kimia/Renderer.h>
#include <kimia_test.h>

#include <cmath>
#include <limits>

namespace {
using kimia::ClipDepthRange;
using kimia::LocalBounds;
using kimia::Mat4;
using kimia::Vec3;
using kimia::VisibilityResult;

VisibilityResult test(const LocalBounds& b, ClipDepthRange depth = ClipDepthRange::MinusOneToOne) {
  return kimia::testClipFrustum(b, Mat4{}, depth);
}
}  // namespace

KIMIA_TEST(visibility_bounds_are_current_and_fail_open_on_invalid_vertices) {
  kimia::MeshData mesh;
  LocalBounds box{{5.0, 5.0, 5.0}, {6.0, 6.0, 6.0}};
  KIMIA_REQUIRE(!kimia::calculateLocalBounds(mesh, box));
  KIMIA_REQUIRE(box.min.x == 5.0 && box.max.x == 6.0);
  mesh.positions = {{-1.0, 2.0, 3.0}, {2.0, -3.0, 4.0}, {0.0, 0.0, -5.0}};
  KIMIA_REQUIRE(kimia::calculateLocalBounds(mesh, box));
  KIMIA_REQUIRE(box.min.x == -1.0 && box.min.y == -3.0 && box.min.z == -5.0);
  KIMIA_REQUIRE(box.max.x == 2.0 && box.max.y == 2.0 && box.max.z == 4.0);
  mesh.positions[0].x = -9.0;
  KIMIA_REQUIRE(kimia::calculateLocalBounds(mesh, box) && box.min.x == -9.0);
  mesh.positions[1].y = std::numeric_limits<kimia::f64>::quiet_NaN();
  KIMIA_REQUIRE(!kimia::calculateLocalBounds(mesh, box) && box.min.x == -9.0);
}

KIMIA_TEST(visibility_identity_tests_all_clip_planes_and_boundaries) {
  KIMIA_REQUIRE(test({{-0.5, -0.5, -0.5}, {0.5, 0.5, 0.5}}) == VisibilityResult::MaybeVisible);
  KIMIA_REQUIRE(test({{-3.0, 0.0, 0.0}, {-2.0, 0.5, 0.5}}) == VisibilityResult::Outside);
  KIMIA_REQUIRE(test({{2.0, 0.0, 0.0}, {3.0, 0.5, 0.5}}) == VisibilityResult::Outside);
  KIMIA_REQUIRE(test({{0.0, -3.0, 0.0}, {0.5, -2.0, 0.5}}) == VisibilityResult::Outside);
  KIMIA_REQUIRE(test({{0.0, 2.0, 0.0}, {0.5, 3.0, 0.5}}) == VisibilityResult::Outside);
  KIMIA_REQUIRE(test({{0.0, 0.0, -3.0}, {0.5, 0.5, -2.0}}) == VisibilityResult::Outside);
  KIMIA_REQUIRE(test({{0.0, 0.0, 2.0}, {0.5, 0.5, 3.0}}) == VisibilityResult::Outside);
  KIMIA_REQUIRE(test({{1.0, 0.0, 0.0}, {2.0, 0.5, 0.5}}) == VisibilityResult::MaybeVisible);
  KIMIA_REQUIRE(test({{-2.0, -2.0, -2.0}, {2.0, 2.0, 2.0}}) == VisibilityResult::MaybeVisible);
  KIMIA_REQUIRE(test({{0.0, 0.0, -0.5}, {0.5, 0.5, -0.1}}, ClipDepthRange::ZeroToOne) == VisibilityResult::Outside);
  KIMIA_REQUIRE(test({{0.0, 0.0, -0.5}, {0.5, 0.5, -0.1}}) == VisibilityResult::MaybeVisible);
}

KIMIA_TEST(visibility_perspective_crossings_transforms_and_invalid_inputs) {
  const Mat4 projection = Mat4::perspective(1.2, 1.0, 0.1, 10.0);
  const LocalBounds box{{-0.2, -0.2, -0.2}, {0.2, 0.2, 0.2}};
  KIMIA_REQUIRE(kimia::testClipFrustum(box, projection * Mat4::translation({0.0, 0.0, -2.0}),
                                     ClipDepthRange::MinusOneToOne) == VisibilityResult::MaybeVisible);
  KIMIA_REQUIRE(kimia::testClipFrustum(box, projection * Mat4::translation({30.0, 0.0, -2.0}) *
                                         Mat4::rotationZ(0.7) * Mat4::scaling({-2.0, 1.0, 1.0}),
                                     ClipDepthRange::MinusOneToOne) == VisibilityResult::Outside);
  KIMIA_REQUIRE(kimia::testClipFrustum({{-1.0, -1.0, -1.0}, {1.0, 1.0, 1.0}}, projection,
                                     ClipDepthRange::MinusOneToOne) == VisibilityResult::MaybeVisible);
  KIMIA_REQUIRE(test({{1.0, 0.0, 0.0}, {-1.0, 1.0, 1.0}}) == VisibilityResult::Invalid);
  Mat4 invalid;
  invalid.at(0, 0) = std::numeric_limits<kimia::f64>::infinity();
  KIMIA_REQUIRE(kimia::testClipFrustum(box, invalid, ClipDepthRange::MinusOneToOne) == VisibilityResult::Invalid);
  KIMIA_REQUIRE(kimia::testClipFrustum(box, Mat4{}, static_cast<ClipDepthRange>(99)) == VisibilityResult::Invalid);
}

KIMIA_TEST(visibility_outside_boxes_never_contain_sampled_visible_points) {
  unsigned int seed = 0x12345678U;
  auto random = [&seed]() {
    seed = seed * 1664525U + 1013904223U;
    return static_cast<kimia::f64>(seed % 10001U) / 1000.0 - 5.0;
  };
  const Mat4 projection = Mat4::perspective(1.1, 1.4, 0.2, 15.0);
  for (int n = 0; n < 1500; ++n) {
    const Vec3 center{random(), random(), random()};
    const Vec3 extent{std::abs(random()) * 0.3, std::abs(random()) * 0.3, std::abs(random()) * 0.3};
    const LocalBounds box{center - extent, center + extent};
    const auto result = kimia::testClipFrustum(box, projection, ClipDepthRange::MinusOneToOne);
    KIMIA_REQUIRE(result != VisibilityResult::Invalid);
    if (result != VisibilityResult::Outside) continue;
    for (int i = 0; i < 20; ++i) {
      const Vec3 p{box.min.x + (box.max.x - box.min.x) * (random() + 5.0) / 10.0,
                   box.min.y + (box.max.y - box.min.y) * (random() + 5.0) / 10.0,
                   box.min.z + (box.max.z - box.min.z) * (random() + 5.0) / 10.0};
      const auto c = projection * kimia::Vec4{p.x, p.y, p.z, 1.0};
      const bool inside = c.x >= -c.w && c.x <= c.w && c.y >= -c.w && c.y <= c.w && c.z >= -c.w && c.z <= c.w;
      KIMIA_REQUIRE(!inside);
    }
  }
}

KIMIA_TEST(visibility_filtering_obviously_offscreen_software_objects_preserves_image) {
  kimia::MeshData mesh;
  mesh.positions = {{-0.8, -0.8, 0.0}, {0.8, -0.8, 0.0}, {-0.8, 0.8, 0.0}};
  mesh.normals = {{0.0, 0.0, 1.0}, {0.0, 0.0, 1.0}, {0.0, 0.0, 1.0}};
  mesh.indices = {0U, 1U, 2U};
  kimia::RenderScene scene;
  scene.cameraPosition = {0.0, 0.0, 3.0};
  scene.view = Mat4::lookAt(scene.cameraPosition, {0.0, 0.0, 0.0}, {0.0, 1.0, 0.0});
  scene.projection = Mat4::perspective(1.2, 1.0, 0.1, 100.0);
  scene.objects.push_back({&mesh, Mat4{}, {1.0, 0.0, 0.0}, 0.5});
  scene.objects.push_back({&mesh, Mat4::translation({30.0, 0.0, 0.0}), {0.0, 1.0, 0.0}, 0.5});
  scene.objects.push_back({&mesh, Mat4::translation({-30.0, 0.0, 0.0}), {0.0, 0.0, 1.0}, 0.5});
  scene.objects.back().alpha = 0.5;
  kimia::RenderScene filtered = scene;
  filtered.objects.clear();
  LocalBounds box;
  KIMIA_REQUIRE(kimia::calculateLocalBounds(mesh, box));
  for (const auto& obj : scene.objects) {
    const auto result = kimia::testClipFrustum(box, scene.projection * scene.view * obj.model,
                                              ClipDepthRange::MinusOneToOne);
    if (result != VisibilityResult::Outside) filtered.objects.push_back(obj);
  }
  KIMIA_REQUIRE(filtered.objects.size() == 1U);
  kimia::Image before, after;
  KIMIA_REQUIRE(kimia::renderSoftware(scene, 64, 64, {}, before));
  KIMIA_REQUIRE(kimia::renderSoftware(filtered, 64, 64, {}, after));
  KIMIA_REQUIRE(before.pixels == after.pixels);
}
