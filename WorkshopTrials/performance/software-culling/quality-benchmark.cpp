// Quality-pipeline integration benchmark: the same 256-object scene as
// jobs/culling-benchmark, routed through renderSoftwareWithQuality with
// culling Off / SideCulling / ParallelSideCulling. Images must stay identical.
#include <kimia/JobSystem.h>
#include <kimia/SoftwareQuality.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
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
  kimia::JobSystem pool(4, 16);
  kimia::Image reference;
  {
    kimia::SoftwareQualityRequest request;
    request.mode = kimia::SoftwareAAMode::Native;
    request.maxPixelBufferBytes = 64U * 64U * 47U;
    kimia::SoftwareQualityStatus status;
    if (!kimia::renderSoftwareWithQuality(scene, 64, 64, {}, request, reference, status)) return 1;
  }
  for (int mode = 0; mode < 3; ++mode) {
    std::vector<double> times;
    kimia::SoftwareQualityStatus status;
    for (int sample = -2; sample < 12; ++sample) {
      kimia::SoftwareQualityRequest request;
      request.mode = kimia::SoftwareAAMode::Native;
      request.maxPixelBufferBytes = 64U * 64U * 47U;
      if (mode == 1) request.culling = kimia::SoftwareCullingMode::SideCulling;
      if (mode == 2) {
        request.culling = kimia::SoftwareCullingMode::ParallelSideCulling;
        request.jobs = &pool;
      }
      kimia::Image frame;
      const auto begin = std::chrono::steady_clock::now();
      const bool ok = kimia::renderSoftwareWithQuality(scene, 64, 64, {}, request, frame, status);
      const auto end = std::chrono::steady_clock::now();
      if (!ok || frame.pixels != reference.pixels) return 2;
      if (sample >= 0) times.push_back(std::chrono::duration<double, std::milli>(end - begin).count());
    }
    std::sort(times.begin(), times.end());
    std::printf("quality %s culled=%zu identical=yes median=%.3f ms max=%.3f ms\n",
                mode == 0 ? "off" : (mode == 1 ? "side" : "parallel"), status.culledObjects,
                (times[5] + times[6]) / 2.0, times.back());
  }
}
