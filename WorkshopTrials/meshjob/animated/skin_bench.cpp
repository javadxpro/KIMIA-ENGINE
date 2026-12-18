// skinMesh CPU timing vs vertex/influence counts (part 3 report).
#include <kimia/Mesh.h>
#include <kimia/Skeleton.h>
#include <chrono>
#include <cstdio>
using namespace kimia;
static double bench(const SkinnedMesh& mesh, const std::vector<Mat4>& mats, int reps) {
  MeshData out;
  auto t0 = std::chrono::steady_clock::now();
  for (int r = 0; r < reps; ++r) skinMesh(mesh, mats, out);
  auto t1 = std::chrono::steady_clock::now();
  return std::chrono::duration<f64, std::milli>(t1 - t0).count() / reps;
}
int main() {
  for (usize verts : {usize(10000), usize(100000)}) {
    SkinnedMesh mesh;
    mesh.skeleton.bones.resize(32);
    mesh.bindMesh.positions.resize(verts);
    mesh.bindMesh.normals.resize(verts);
    mesh.skins.resize(verts);
    unsigned int state = 9U;
    const auto random = [&state]() { state = state * 1664525U + 1013904223U; return static_cast<f64>(state >> 8U) / 16777216.0; };
    for (usize v = 0; v < verts; ++v) {
      mesh.bindMesh.positions[v] = Vec3{random(), random(), random()};
      mesh.bindMesh.normals[v] = Vec3{0, 1, 0};
      const usize influences = 1 + (v % 4);  // 1..4 influences
      f64 total = 0.0;
      for (usize i = 0; i < influences; ++i) {
        mesh.skins[v].bones[i] = static_cast<u32>((v + i) % 32);
        mesh.skins[v].weights[i] = 1.0 + random();
        total += mesh.skins[v].weights[i];
      }
      for (usize i = 0; i < influences; ++i) mesh.skins[v].weights[i] /= total;
    }
    std::vector<Mat4> mats(32);
    for (usize i = 0; i < 32; ++i) {
      mats[i] = Mat4::translation(Vec3{random(), random(), random()});
    }
    std::printf("%zu verts, 32 bones, 1-4 influences: %.3f ms/frame\n", verts, bench(mesh, mats, 50));
  }
  return 0;
}
