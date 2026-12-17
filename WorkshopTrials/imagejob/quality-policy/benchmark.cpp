// Isolated experimental CPU benchmark: no file I/O, UI, JPEG or GPU work.
#include <kimia/SoftwareQuality.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <vector>

int main() {
  kimia::MeshData mesh;
  mesh.positions = {{-1.4, -0.8, 0.0}, {1.4, -0.8, 0.0}, {-1.4, 0.8, 0.0}};
  mesh.normals = {{0.0, 0.0, 1.0}, {0.0, 0.0, 1.0}, {0.0, 0.0, 1.0}};
  mesh.indices = {0U, 1U, 2U};
  kimia::RenderScene scene;
  scene.cameraPosition = {0.0, 0.0, 3.0};
  scene.view = kimia::Mat4::lookAt(scene.cameraPosition, {0.0, 0.0, 0.0}, {0.0, 1.0, 0.0});
  scene.projection = kimia::Mat4::perspective(1.5707963267948966, 16.0 / 9.0, 0.1, 100.0);
  scene.objects.push_back({&mesh, kimia::Mat4{}, {0.8, 0.6, 0.3}, 0.5});
  for (const auto width : {320, 640}) {
    const auto height = width * 9 / 16;
    for (const auto mode : {kimia::SoftwareAAMode::Native, kimia::SoftwareAAMode::Supersample2x}) {
      kimia::SoftwareQualityRequest request;
      request.mode = mode;
      request.allowNativeFallback = false;
      request.maxPixelBufferBytes = 256U * 1024U * 1024U;
      kimia::SoftwareQualityStatus status;
      kimia::Image image;
      std::vector<double> samples;
      unsigned long long checksum = 0;
      for (int i = -3; i < 15; ++i) {
        const auto begin = std::chrono::steady_clock::now();
        if (!kimia::renderSoftwareWithQuality(scene, width, height, {0.05, 0.05, 0.06}, request, image, status)) {
          std::fprintf(stderr, "render failed: %s\n", status.reason.c_str());
          return 1;
        }
        const auto end = std::chrono::steady_clock::now();
        checksum += image.pixels[image.pixels.size() / 2U];
        if (i >= 0) samples.push_back(std::chrono::duration<double, std::milli>(end - begin).count());
      }
      std::sort(samples.begin(), samples.end());
      std::printf("%dx%d %s: median=%.3f ms, max=%.3f ms, samples=%zu, checksum=%llu\n", width, height,
                  mode == kimia::SoftwareAAMode::Native ? "native" : "ssaa2x", samples[samples.size() / 2U],
                  samples.back(), samples.size(), checksum);
    }
  }
}
