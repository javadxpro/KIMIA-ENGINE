#include <kimia/PlanarGridLod.h>
#include <kimia/Renderer.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

namespace {
kimia::MeshData makeGrid(unsigned int size) {
  kimia::MeshData mesh;
  for (unsigned int y = 0; y < size; ++y) {
    for (unsigned int x = 0; x < size; ++x) {
      mesh.positions.push_back({-1.0 + 2.0 * static_cast<double>(x) / static_cast<double>(size - 1U),
                                -1.0 + 2.0 * static_cast<double>(y) / static_cast<double>(size - 1U), 0.0});
      mesh.normals.push_back({0.0, 0.0, 1.0});
    }
  }
  for (unsigned int y = 0; y + 1U < size; ++y) for (unsigned int x = 0; x + 1U < size; ++x) {
    const unsigned int a = y * size + x, b = a + 1U, c = a + size, d = c + 1U;
    mesh.indices.insert(mesh.indices.end(), {a, b, d, a, d, c});
  }
  return mesh;
}
void print(const char* label, std::vector<double>& times) {
  std::sort(times.begin(), times.end());
  std::printf("%s median=%.3f ms max=%.3f ms n=%zu\n", label, (times[5] + times[6]) / 2.0, times.back(), times.size());
}
}

int main() {
  const auto source = makeGrid(65U);
  kimia::MeshData lod;
  std::vector<double> times;
  for (int sample = -2; sample < 12; ++sample) {
    kimia::MeshData candidate;
    const auto begin = std::chrono::steady_clock::now();
    const auto status = kimia::generatePlanarGridLod(source, candidate);
    const auto end = std::chrono::steady_clock::now();
    if (status != kimia::PlanarGridLodStatus::Generated) return 1;
    if (sample >= 0) times.push_back(std::chrono::duration<double, std::milli>(end - begin).count());
    lod = std::move(candidate);
  }
  std::printf("source=%zu vertices %zu triangles; lod=%zu vertices %zu triangles\n",
              source.positions.size(), source.indices.size() / 3U, lod.positions.size(), lod.indices.size() / 3U);
  print("one-time generation", times);
  kimia::RenderScene scene;
  scene.cameraPosition = {0.0, 0.0, 3.0};
  scene.view = kimia::Mat4::lookAt(scene.cameraPosition, {0.0, 0.0, 0.0}, {0.0, 1.0, 0.0});
  scene.projection = kimia::Mat4::perspective(1.2, 1.0, 0.1, 100.0);
  scene.lightColor = {0.0, 0.0, 0.0};
  scene.ambient = 1.0;
  scene.objects.push_back({&source, {}, {0.3, 0.5, 0.7}, 0.5});
  kimia::Image reference;
  if (!kimia::renderSoftware(scene, 160, 160, {}, reference)) return 2;
  for (bool simplified : {false, true}) {
    times.clear();
    scene.objects[0].mesh = simplified ? &lod : &source;
    for (int sample = -2; sample < 12; ++sample) {
      kimia::Image image;
      const auto begin = std::chrono::steady_clock::now();
      const bool ok = kimia::renderSoftware(scene, 160, 160, {}, image);
      const auto end = std::chrono::steady_clock::now();
      if (!ok || image.pixels != reference.pixels) return 3;
      if (sample >= 0) times.push_back(std::chrono::duration<double, std::milli>(end - begin).count());
    }
    print(simplified ? "lod render (ambient only)" : "source render (ambient only)", times);
  }
  scene.lightColor = {0.0, 0.0, 0.0};
  scene.ambient = 0.1;
  scene.pointLights.push_back({{-0.7, -0.7, 0.6}, {5.0, 3.0, 2.0}, 3.0});
  kimia::Image original, reduced;
  scene.objects[0].mesh = &source;
  if (!kimia::renderSoftware(scene, 160, 160, {}, original)) return 4;
  scene.objects[0].mesh = &lod;
  if (!kimia::renderSoftware(scene, 160, 160, {}, reduced)) return 5;
  double squared = 0.0;
  int maxDifference = 0;
  std::size_t differingPixels = 0;
  for (std::size_t pixel = 0; pixel < original.pixels.size(); pixel += 3U) {
    bool different = false;
    for (std::size_t c = 0; c < 3U; ++c) {
      const int delta = static_cast<int>(original.pixels[pixel + c]) - static_cast<int>(reduced.pixels[pixel + c]);
      squared += static_cast<double>(delta * delta);
      maxDifference = std::max(maxDifference, std::abs(delta));
      different = different || delta != 0;
    }
    if (different) ++differingPixels;
  }
  std::printf("point-light difference: differing pixels=%zu/%zu mean squared encoded-byte error=%.3f max channel delta=%d/255\n",
              differingPixels, original.pixels.size() / 3U, squared / static_cast<double>(original.pixels.size()), maxDifference);
}
