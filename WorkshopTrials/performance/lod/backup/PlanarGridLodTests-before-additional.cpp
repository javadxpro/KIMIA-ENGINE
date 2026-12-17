#include <kimia/PlanarGridLod.h>
#include <kimia/Renderer.h>
#include <kimia_test.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace {
using kimia::MeshData;
using kimia::PlanarGridLodStatus;
using kimia::u32;
using kimia::usize;

MeshData grid(usize width, usize height, int plane = 0, bool reverse = false) {
  MeshData mesh;
  mesh.name = "grid";
  mesh.materialName = "surface";
  for (usize y = 0; y < height; ++y) {
    for (usize x = 0; x < width; ++x) {
      const double u = -1.0 + 2.0 * static_cast<double>(x) / static_cast<double>(width - 1U);
      const double v = -1.0 + 2.0 * static_cast<double>(y) / static_cast<double>(height - 1U);
      if (plane == 0) mesh.positions.push_back({u, v, 0.0});
      else if (plane == 1) mesh.positions.push_back({u, 0.0, v});
      else mesh.positions.push_back({0.0, u, v});
      mesh.normals.push_back({0.0, 0.0, 1.0});
    }
  }
  auto tri = [&](u32 a, u32 b, u32 c) {
    if (reverse) std::swap(b, c);
    mesh.indices.insert(mesh.indices.end(), {a, b, c});
  };
  for (usize y = 0; y + 1U < height; ++y) {
    for (usize x = 0; x + 1U < width; ++x) {
      const auto a = static_cast<u32>(y * width + x);
      const auto b = a + 1U;
      const auto c = static_cast<u32>((y + 1U) * width + x);
      const auto d = c + 1U;
      if ((x + y) % 2U == 0U) { tri(a, b, d); tri(a, d, c); }
      else { tri(a, b, c); tri(b, d, c); }
    }
  }
  return mesh;
}

void requireUnchanged(const MeshData& output) {
  KIMIA_REQUIRE(output.name == "sentinel" && output.positions.size() == 1U && output.positions[0].x == 42.0);
}
}

KIMIA_TEST(planar_grid_lod_detects_axes_windings_and_constant_uvs) {
  for (int plane = 0; plane < 3; ++plane) {
    for (bool reverse : {false, true}) {
      auto source = grid(4, 7, plane, reverse);
      source.uvs.assign(source.positions.size(), {0.25, 0.75});
      const auto originalIndices = source.indices;
      MeshData output;
      KIMIA_REQUIRE(kimia::generatePlanarGridLod(source, output) == PlanarGridLodStatus::Generated);
      KIMIA_REQUIRE(source.indices == originalIndices && source.positions.size() == 28U);
      KIMIA_REQUIRE(output.positions.size() == 4U && output.normals.size() == 4U && output.uvs.size() == 4U);
      KIMIA_REQUIRE(output.indices.size() == 6U && output.name == "grid" && output.materialName == "surface");
      KIMIA_REQUIRE(output.indices[1] == (reverse ? 3U : 1U));
      KIMIA_REQUIRE(output.positions[0].x == source.positions[0].x &&
                    output.positions[3].z == source.positions.back().z);
    }
  }
}

KIMIA_TEST(planar_grid_lod_accepts_nonuniform_and_descending_coordinates) {
  auto source = grid(5, 4);
  const double xs[] = {5.0, 4.0, 1.0, -7.0, -8.0};
  const double ys[] = {9.0, 0.0, -0.5, -30.0};
  for (usize y = 0; y < 4U; ++y) for (usize x = 0; x < 5U; ++x) source.positions[y * 5U + x] = {xs[x], ys[y], 0.0};
  MeshData output;
  KIMIA_REQUIRE(kimia::generatePlanarGridLod(source, output) == PlanarGridLodStatus::Generated);
  KIMIA_REQUIRE(output.positions[0].x == 5.0 && output.positions[3].x == -8.0 && output.positions[3].y == -30.0);
}

KIMIA_TEST(planar_grid_lod_rejects_varying_attributes_and_nonplanar_grid) {
  auto source = grid(4, 4);
  MeshData out;
  out.name = "sentinel";
  out.positions.push_back({42.0, 0.0, 0.0});
  source.normals[5].x = 0.1;
  KIMIA_REQUIRE(kimia::generatePlanarGridLod(source, out) == PlanarGridLodStatus::NotApplicable);
  requireUnchanged(out);
  source.normals[5].x = 0.0;
  source.uvs.assign(source.positions.size(), {0.5, 0.5});
  source.uvs[5].x = 0.6;
  KIMIA_REQUIRE(kimia::generatePlanarGridLod(source, out) == PlanarGridLodStatus::NotApplicable);
  requireUnchanged(out);
  source.uvs[5].x = 0.5;
  source.positions[6].z = 1e-14;
  KIMIA_REQUIRE(kimia::generatePlanarGridLod(source, out) == PlanarGridLodStatus::NotApplicable);
  requireUnchanged(out);
  source.positions[6].z = 0.0;
  source.positions[6].x += 0.01;
  KIMIA_REQUIRE(kimia::generatePlanarGridLod(source, out) == PlanarGridLodStatus::NotApplicable);
  requireUnchanged(out);
}

KIMIA_TEST(planar_grid_lod_rejects_topology_winding_and_invalid_indices) {
  auto source = grid(4, 4);
  MeshData out;
  out.name = "sentinel";
  out.positions.push_back({42.0, 0.0, 0.0});
  std::swap(source.indices[1], source.indices[2]);
  KIMIA_REQUIRE(kimia::generatePlanarGridLod(source, out) == PlanarGridLodStatus::NotApplicable);
  source = grid(4, 4);
  for (usize i = 0; i < 3; ++i) source.indices[3U + i] = source.indices[i];
  KIMIA_REQUIRE(kimia::generatePlanarGridLod(source, out) == PlanarGridLodStatus::NotApplicable);
  source = grid(4, 4);
  source.indices[0] = static_cast<u32>(source.positions.size());
  KIMIA_REQUIRE(kimia::generatePlanarGridLod(source, out) == PlanarGridLodStatus::InvalidInput);
  source = grid(4, 4);
  source.indices.resize(source.indices.size() - 3U);
  KIMIA_REQUIRE(kimia::generatePlanarGridLod(source, out) == PlanarGridLodStatus::NotApplicable);
  requireUnchanged(out);
}

KIMIA_TEST(planar_grid_lod_invalid_budget_alias_and_nonfinite) {
  auto source = grid(4, 4);
  MeshData out;
  out.name = "sentinel";
  out.positions.push_back({42.0, 0.0, 0.0});
  KIMIA_REQUIRE(kimia::generatePlanarGridLod(source, out, 15U) == PlanarGridLodStatus::BudgetExceeded);
  KIMIA_REQUIRE(kimia::generatePlanarGridLod(source, source) == PlanarGridLodStatus::InvalidInput);
  source.positions[7].x = std::numeric_limits<double>::quiet_NaN();
  KIMIA_REQUIRE(kimia::generatePlanarGridLod(source, out) == PlanarGridLodStatus::InvalidInput);
  requireUnchanged(out);
  source = grid(4, 4);
  source.normals.pop_back();
  KIMIA_REQUIRE(kimia::generatePlanarGridLod(source, out) == PlanarGridLodStatus::InvalidInput);
  requireUnchanged(out);
}

KIMIA_TEST(planar_grid_lod_ambient_software_image_comparison) {
  auto source = grid(17, 17);
  MeshData lod;
  KIMIA_REQUIRE(kimia::generatePlanarGridLod(source, lod) == PlanarGridLodStatus::Generated);
  kimia::RenderScene scene;
  scene.cameraPosition = {0.0, 0.0, 3.0};
  scene.view = kimia::Mat4::lookAt(scene.cameraPosition, {0.0, 0.0, 0.0}, {0.0, 1.0, 0.0});
  scene.projection = kimia::Mat4::perspective(1.2, 1.0, 0.1, 100.0);
  scene.lightColor = {0.0, 0.0, 0.0};
  scene.ambient = 1.0;
  scene.objects.push_back({&source, {}, {0.3, 0.5, 0.7}, 0.5});
  kimia::Image reference, result;
  KIMIA_REQUIRE(kimia::renderSoftware(scene, 128, 128, {}, reference));
  scene.objects[0].mesh = &lod;
  KIMIA_REQUIRE(kimia::renderSoftware(scene, 128, 128, {}, result));
  KIMIA_REQUIRE(reference.pixels == result.pixels);
}
