#include <kimia/SoftwareCulling.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

int main() {
  kimia::MeshData mesh;
  mesh.positions = {{-0.8, -0.8, 0.0}, {0.8, -0.8, 0.0}, {-0.8, 0.8, 0.0}};
  mesh.normals = {{0.0, 0.0, 1.0}, {0.0, 0.0, 1.0}, {0.0, 0.0, 1.0}};
  for (int i = 0; i < 200; ++i) mesh.indices.insert(mesh.indices.end(), {0U, 1U, 2U});
  for (bool offscreen : {false, true}) {
    kimia::RenderScene scene;
    scene.cameraPosition = {0.0, 0.0, 3.0};
    scene.view = kimia::Mat4::lookAt(scene.cameraPosition, {0.0, 0.0, 0.0}, {0.0, 1.0, 0.0});
    scene.projection = kimia::Mat4::perspective(1.2, 1.0, 0.1, 100.0);
    for (int i = 0; i < 101; ++i) {
      const double x = offscreen && i > 0 ? 30.0 + static_cast<double>(i) : 0.0;
      scene.objects.push_back({&mesh, kimia::Mat4::translation({x, 0.0, 0.0}), {1.0, 0.3, 0.2}, 0.5});
    }
    kimia::Image reference;
    if (!kimia::renderSoftware(scene, 160, 160, {}, reference)) return 1;
    for (bool culling : {false, true}) {
      std::vector<double> samples;
      kimia::SoftwareCullingStats stats;
      for (int i = -2; i < 8; ++i) {
        kimia::Image frame;
        std::string error;
        const auto begin = std::chrono::steady_clock::now();
        const bool ok = culling ? kimia::renderSoftwareWithSideCulling(scene, 160, 160, {}, frame, stats, error)
                                : kimia::renderSoftware(scene, 160, 160, {}, frame);
        const auto end = std::chrono::steady_clock::now();
        if (!ok || frame.pixels != reference.pixels) return 1;
        if (i >= 0) samples.push_back(std::chrono::duration<double, std::milli>(end - begin).count());
      }
      std::sort(samples.begin(), samples.end());
      std::printf("%s %s: rejected=%zu/101 median=%.3f ms max=%.3f ms n=%zu identical=yes\n",
                  offscreen ? "100 offscreen" : "all visible", culling ? "culling" : "native",
                  stats.rejectedObjects, (samples[3] + samples[4]) / 2.0, samples.back(), samples.size());
    }
  }
}
