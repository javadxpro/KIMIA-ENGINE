#include <kimia/JobSystem.h>
#include <kimia/SoftwareCulling.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

int main() {
  kimia::MeshData mesh;
  for (int i = 0; i < 10000; ++i) {
    const double x = i % 3 == 0 ? -0.8 : 0.8;
    const double y = i % 3 == 2 ? 0.8 : -0.8;
    mesh.positions.push_back({x, y, 0.0});
    mesh.normals.push_back({0.0, 0.0, 1.0});
  }
  for (int i = 0; i < 100; ++i) mesh.indices.insert(mesh.indices.end(), {0U, 1U, 2U});
  kimia::RenderScene scene;
  scene.cameraPosition = {0.0, 0.0, 3.0};
  scene.view = kimia::Mat4::lookAt(scene.cameraPosition, {0.0, 0.0, 0.0}, {0.0, 1.0, 0.0});
  scene.projection = kimia::Mat4::perspective(1.2, 1.0, 0.1, 100.0);
  for (int i = 0; i < 256; ++i) {
    const double x = i == 0 ? 0.0 : static_cast<double>(i) + 30.0;
    scene.objects.push_back({&mesh, kimia::Mat4::translation({x, 0.0, 0.0}), {1.0, 0.3, 0.2}, 0.5});
  }
  kimia::Image reference;
  if (!kimia::renderSoftware(scene, 64, 64, {}, reference)) return 1;
  kimia::JobSystem pool(4, 16);
  for (int mode : {0, 1, 2}) {
    std::vector<double> times;
    kimia::SoftwareCullingStats stats;
    for (int sample = -2; sample < 12; ++sample) {
      kimia::Image frame;
      std::string error;
      const auto begin = std::chrono::steady_clock::now();
      bool ok = false;
      if (mode == 0) ok = kimia::renderSoftware(scene, 64, 64, {}, frame);
      if (mode == 1) ok = kimia::renderSoftwareWithSideCulling(scene, 64, 64, {}, frame, stats, error);
      if (mode == 2) ok = kimia::renderSoftwareWithParallelSideCulling(scene, 64, 64, {}, pool, frame, stats, error);
      const auto end = std::chrono::steady_clock::now();
      if (!ok || frame.pixels != reference.pixels) return 2;
      if (sample >= 0) times.push_back(std::chrono::duration<double, std::milli>(end - begin).count());
    }
    std::sort(times.begin(), times.end());
    std::printf("%s rejected=%zu median=%.3f ms max=%.3f ms n=%zu identical=yes\n",
                mode == 0 ? "native" : (mode == 1 ? "serial culling" : "parallel culling"),
                stats.rejectedObjects, (times[5] + times[6]) / 2.0, times.back(), times.size());
  }
}
