#include <kimia/MeshLod.h>
#include <kimia/Renderer.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

namespace {
kimia::MeshData makeTerrain(unsigned int size) {
  // Non-planar synthetic terrain: bumpy height field with analytic normals
  // and UVs, so clustering is tested on real geometry, not just a flat grid.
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
      mesh.uvs.push_back({0.5 + 0.5 * u, 0.5 + 0.5 * v});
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

void print(const char* label, std::vector<double>& times) {
  std::sort(times.begin(), times.end());
  std::printf("%s median=%.3f ms max=%.3f ms n=%zu\n", label, (times[5] + times[6]) / 2.0,
              times.back(), times.size());
}
}

int main() {
  const auto source = makeTerrain(129U);
  for (double cellSize : {0.025, 0.05, 0.1}) {
    kimia::MeshData lod;
    std::vector<double> times;
    for (int sample = -2; sample < 12; ++sample) {
      kimia::MeshData candidate;
      const auto begin = std::chrono::steady_clock::now();
      const auto status = kimia::generateVertexClusterLod(source, cellSize, candidate);
      const auto end = std::chrono::steady_clock::now();
      if (status != kimia::MeshLodStatus::Generated) return 1;
      if (sample >= 0) times.push_back(std::chrono::duration<double, std::milli>(end - begin).count());
      lod = std::move(candidate);
    }
    std::printf("cell=%.3f source=%zu vertices %zu triangles -> lod=%zu vertices %zu triangles\n",
                cellSize, source.positions.size(), source.indices.size() / 3U,
                lod.positions.size(), lod.indices.size() / 3U);
    print("generation", times);

    kimia::RenderScene scene;
    scene.cameraPosition = {0.0, -2.2, 1.8};
    scene.view = kimia::Mat4::lookAt(scene.cameraPosition, {0.0, 0.0, 0.0}, {0.0, 1.0, 0.0});
    scene.projection = kimia::Mat4::perspective(1.2, 1.0, 0.1, 100.0);
    scene.ambient = 0.1;
    scene.pointLights.push_back({{-0.7, -0.7, 1.4}, {5.0, 3.0, 2.0}, 3.0});
    scene.objects.push_back({&source, {}, {0.3, 0.5, 0.7}, 0.5});
    kimia::Image original, reduced;
    if (!kimia::renderSoftware(scene, 160, 160, {}, original)) return 2;
    scene.objects[0].mesh = &lod;
    if (!kimia::renderSoftware(scene, 160, 160, {}, reduced)) return 3;
    double squared = 0.0;
    int maxDifference = 0;
    std::size_t differingPixels = 0;
    for (std::size_t pixel = 0; pixel < original.pixels.size(); pixel += 3U) {
      bool different = false;
      for (std::size_t c = 0; c < 3U; ++c) {
        const int delta = static_cast<int>(original.pixels[pixel + c]) -
                          static_cast<int>(reduced.pixels[pixel + c]);
        squared += static_cast<double>(delta * delta);
        maxDifference = std::max(maxDifference, std::abs(delta));
        different = different || delta != 0;
      }
      if (different) ++differingPixels;
    }
    std::printf("  point-light difference: differing pixels=%zu/%zu mean squared encoded-byte "
                "error=%.3f max channel delta=%d/255\n",
                differingPixels, original.pixels.size() / 3U,
                squared / static_cast<double>(original.pixels.size()), maxDifference);
    if (differingPixels > 0U) {
      std::printf("  (images not written; quantitative comparison only)\n");
    }
    scene.objects.clear();
  }

  // Multi-level set from the same terrain: generation cost and level table.
  {
    kimia::MeshLodSetOptions options;
    options.baseCellSize = 0.025;
    options.cellSizeFactor = 2.0;
    options.maxAdditionalLevels = 3;
    kimia::MeshLodSet set;
    std::vector<double> times;
    for (int sample = -2; sample < 12; ++sample) {
      kimia::MeshLodSet candidate;
      const auto begin = std::chrono::steady_clock::now();
      const auto status = kimia::generateMeshLodSet(source, options, candidate);
      const auto end = std::chrono::steady_clock::now();
      if (status != kimia::MeshLodSetStatus::Generated) return 5;
      if (sample >= 0) times.push_back(std::chrono::duration<double, std::milli>(end - begin).count());
      set = std::move(candidate);
    }
    std::sort(times.begin(), times.end());
    std::printf("lod set (%zu levels) generation median=%.3f ms max=%.3f ms\n", set.levels.size(),
                (times[5] + times[6]) / 2.0, times.back());
    for (std::size_t k = 0; k < set.levels.size(); ++k) {
      const auto& level = set.levels[k];
      std::printf("  level %zu cell=%.3f bound=%.4f vertices=%zu triangles=%zu\n", k, level.cellSize,
                  level.positionErrorBound, level.mesh.positions.size(),
                  level.mesh.indices.size() / 3U);
    }
    for (double distance : {2.0, 5.0, 10.0, 25.0}) {
      const std::size_t chosen = kimia::selectMeshLodByDistance(set, distance, 0.01);
      std::printf("  distance %.1f slope 0.01 -> level %zu (bound %.4f, %zu triangles)\n", distance,
                  chosen, set.levels[chosen].positionErrorBound,
                  set.levels[chosen].mesh.indices.size() / 3U);
    }
  }
  return 0;
}
