// Integration benchmark for MeshLodCache: many copies of one dense terrain at
// varying camera distances, rendered through the quality path with the cache
// off (all source meshes) and on (per-object distance selection). Images
// intentionally differ; the measured bound contract is checked per selection.
#include <kimia/MeshLod.h>
#include <kimia/SoftwareQuality.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

namespace {
kimia::MeshData makeTerrain(unsigned int size) {
  kimia::MeshData mesh;
  auto height = [](double x, double y) {
    return 0.12 * std::sin(4.0 * x) * std::cos(3.0 * y) + 0.05 * std::sin(9.0 * x + 2.0 * y);
  };
  for (unsigned int y = 0; y < size; ++y) {
    for (unsigned int x = 0; x < size; ++x) {
      const double u = -1.0 + 2.0 * static_cast<double>(x) / static_cast<double>(size - 1U);
      const double v = -1.0 + 2.0 * static_cast<double>(y) / static_cast<double>(size - 1U);
      const double dzdx = 0.48 * std::cos(4.0 * u) * std::cos(3.0 * v) + 0.45 * std::cos(9.0 * u + 2.0 * v);
      const double dzdy = -0.36 * std::sin(4.0 * u) * std::sin(3.0 * v) + 0.10 * std::cos(9.0 * u + 2.0 * v);
      const double inv = 1.0 / std::sqrt(dzdx * dzdx + dzdy * dzdy + 1.0);
      mesh.positions.push_back({u, v, height(u, v)});
      mesh.normals.push_back({-dzdx * inv, -dzdy * inv, inv});
    }
  }
  for (unsigned int y = 0; y + 1U < size; ++y) {
    for (unsigned int x = 0; x + 1U < size; ++x) {
      const unsigned int a = y * size + x, b = a + 1U, c = a + size, d = c + 1U;
      mesh.indices.insert(mesh.indices.end(), {a, b, d, a, d, c});
    }
  }
  return mesh;
}
}

int main() {
  const auto terrain = makeTerrain(65U);  // 8192 triangles per object
  kimia::RenderScene scene;
  scene.cameraPosition = {0.0, 0.0, 0.0};
  scene.view = kimia::Mat4::lookAt(scene.cameraPosition, {0.0, 0.0, -1.0}, {0.0, 1.0, 0.0});
  scene.projection = kimia::Mat4::perspective(1.2, 1.0, 0.1, 100.0);
  scene.ambient = 0.2;
  scene.pointLights.push_back({{0.0, 0.0, 0.5}, {4.0, 3.0, 2.0}, 6.0});
  for (int i = 0; i < 24; ++i) {
    const double z = -4.0 - 1.2 * static_cast<double>(i);  // distances 4..31.6
    scene.objects.push_back(
        {&terrain, kimia::Mat4::translation({-3.0 + 2.0 * (i % 4), -1.5 + 1.0 * ((i / 4) % 3), z}),
         {0.3, 0.5, 0.7}, 0.5});
  }

  kimia::Image reference;
  kimia::SoftwareQualityRequest request;
  request.mode = kimia::SoftwareAAMode::Native;
  request.maxPixelBufferBytes = 160U * 160U * 47U;
  kimia::SoftwareQualityStatus status;
  if (!kimia::renderSoftwareWithQuality(scene, 160, 160, {}, request, reference, status)) return 1;

  kimia::MeshLodCacheOptions options;
  options.baseCellSize = 0.06;
  options.cellSizeFactor = 2.0;
  options.maxAdditionalLevels = 3;
  options.errorSlope = 0.01;
  kimia::MeshLodCache cache(options);
  kimia::RenderScene lodScene;
  double maxAllowedViolation = -1.0;
  for (auto& object : scene.objects) {
    const double dx = object.model.at(3, 0) - scene.cameraPosition.x;
    const double dy = object.model.at(3, 1) - scene.cameraPosition.y;
    const double dz = object.model.at(3, 2) - scene.cameraPosition.z;
    const double distance = std::sqrt(dx * dx + dy * dy + dz * dz);
    const auto selection = cache.select(*object.mesh, distance);
    if (selection.usedLevel) {
      maxAllowedViolation =
          std::max(maxAllowedViolation, selection.positionErrorBound - options.errorSlope * distance);
    }
  }
  if (maxAllowedViolation > 1e-12) return 2;  // bound contract must hold

  for (int mode = 0; mode < 2; ++mode) {
    std::vector<double> times;
    for (int sample = -2; sample < 12; ++sample) {
      kimia::RenderScene frameScene = scene;
      if (mode == 1) {
        for (auto& object : frameScene.objects) {
          const double dx = object.model.at(3, 0) - scene.cameraPosition.x;
          const double dy = object.model.at(3, 1) - scene.cameraPosition.y;
          const double dz = object.model.at(3, 2) - scene.cameraPosition.z;
          object.mesh = cache.select(*object.mesh, std::sqrt(dx * dx + dy * dy + dz * dz)).mesh;
        }
      }
      kimia::Image frame;
      const auto begin = std::chrono::steady_clock::now();
      const bool ok = kimia::renderSoftwareWithQuality(frameScene, 160, 160, {}, request, frame, status);
      const auto end = std::chrono::steady_clock::now();
      if (!ok) return 3;
      if (sample >= 0) times.push_back(std::chrono::duration<double, std::milli>(end - begin).count());
      if (mode == 1 && sample == -1) {
        double squared = 0.0;
        int maxDelta = 0;
        std::size_t differing = 0;
        for (std::size_t p = 0; p < reference.pixels.size(); p += 3U) {
          bool different = false;
          for (std::size_t c = 0; c < 3U; ++c) {
            const int delta = static_cast<int>(reference.pixels[p + c]) - static_cast<int>(frame.pixels[p + c]);
            squared += static_cast<double>(delta * delta);
            maxDelta = std::max(maxDelta, std::abs(delta));
            different = different || delta != 0;
          }
          if (different) ++differing;
        }
        std::printf("lod-on difference: differing pixels=%zu/%zu mean squared encoded-byte error=%.3f "
                    "max channel delta=%d/255\n",
                    differing, reference.pixels.size() / 3U,
                    squared / static_cast<double>(reference.pixels.size()), maxDelta);
      }
    }
    std::sort(times.begin(), times.end());
    std::printf("%s median=%.3f ms max=%.3f ms\n", mode == 0 ? "lod off" : "lod on ",
                (times[5] + times[6]) / 2.0, times.back());
  }
  const auto& stats = cache.stats();
  std::printf("cache: sets=%zu failed=%zu calls=%zu level-sel=%zu selected-triangles=%zu source-triangles=%zu\n",
              stats.setsBuilt, stats.failedMeshes, stats.selectionCalls, stats.levelSelections,
              stats.selectedTriangles, stats.sourceTriangles);
  return 0;
}
