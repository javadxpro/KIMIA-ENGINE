#include <kimia/ColorPipeline.h>
#include <kimia/SoftwareQuality.h>
#include <kimia_test.h>

#include <cmath>
#include <string>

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
