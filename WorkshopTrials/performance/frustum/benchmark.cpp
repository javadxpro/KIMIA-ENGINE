// Synthetic CPU experiment; culling is applied explicitly to a copy of the
// software color scene, not to shadows or any production renderer.
#include <kimia/Renderer.h>
#include <kimia/Visibility.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <vector>

int main() {
  kimia::MeshData mesh;
  mesh.positions = {{-0.8, -0.8, 0.0}, {0.8, -0.8, 0.0}, {-0.8, 0.8, 0.0}};
  mesh.normals = {{0.0, 0.0, 1.0}, {0.0, 0.0, 1.0}, {0.0, 0.0, 1.0}};
  for (int i = 0; i < 200; ++i) mesh.indices.insert(mesh.indices.end(), {0U, 1U, 2U});
  kimia::RenderScene scene;
  scene.cameraPosition = {0.0, 0.0, 3.0};
  scene.view = kimia::Mat4::lookAt(scene.cameraPosition, {0.0, 0.0, 0.0}, {0.0, 1.0, 0.0});
  scene.projection = kimia::Mat4::perspective(1.2, 1.0, 0.1, 100.0);
  scene.objects.push_back({&mesh, kimia::Mat4{}, {1.0, 0.3, 0.2}, 0.5});
  for (int i = 0; i < 100; ++i) {
    scene.objects.push_back({&mesh, kimia::Mat4::translation({30.0 + static_cast<double>(i), 0.0, 0.0}),
                             {0.4, 0.7, 1.0}, 0.5});
  }
  kimia::Image reference;
  if (!kimia::renderSoftware(scene, 160, 160, {}, reference)) return 1;
  for (const bool filtered : {false, true}) {
    std::vector<double> samples;
    kimia::usize kept = 0;
    for (int i = -2; i < 8; ++i) {
      const auto begin = std::chrono::steady_clock::now();
      kimia::RenderScene candidate = scene;
      if (filtered) {
        candidate.objects.clear();
        for (const auto& object : scene.objects) {
          kimia::LocalBounds bounds;
          const bool valid = kimia::calculateLocalBounds(*object.mesh, bounds);
          const auto result = valid ? kimia::testClipFrustum(bounds, scene.projection * scene.view * object.model,
                                                             kimia::ClipDepthRange::MinusOneToOne)
                                    : kimia::VisibilityResult::Invalid;
          if (result != kimia::VisibilityResult::Outside) candidate.objects.push_back(object);
        }
      }
      kept = candidate.objects.size();
      kimia::Image image;
      if (!kimia::renderSoftware(candidate, 160, 160, {}, image) || image.pixels != reference.pixels) return 1;
      const auto end = std::chrono::steady_clock::now();
      if (i >= 0) samples.push_back(std::chrono::duration<double, std::milli>(end - begin).count());
    }
    std::sort(samples.begin(), samples.end());
    std::printf("%s: kept=%zu/%zu median=%.3f ms max=%.3f ms samples=%zu, identical=yes\n",
                filtered ? "query+render" : "native render", kept, scene.objects.size(),
                samples[samples.size() / 2U], samples.back(), samples.size());
  }
}
