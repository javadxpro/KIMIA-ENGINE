// validateMeshData / dedupe timing on a representative mesh (part 2 report).
#include <kimia/Mesh.h>
#include <chrono>
#include <cstdio>
using namespace kimia;
int main() {
  MeshData mesh = makeSphere(220, 450);  // ~100k vertices
  std::printf("mesh: %zu verts %zu tris\n", mesh.positions.size(), mesh.indices.size() / 3);
  std::string error;
  MeshValidationReport report;
  MeshValidationOptions options;
  options.allowDegenerateTriangles = true;
  auto t0 = std::chrono::steady_clock::now();
  const bool ok = validateMeshData(mesh, error, options, &report);
  auto t1 = std::chrono::steady_clock::now();
  std::printf("validateMeshData: %s, %.2f ms (degenerate=%zu unused=%zu)\n",
              ok ? "ok" : error.c_str(),
              std::chrono::duration<f64, std::milli>(t1 - t0).count(),
              report.degenerateTriangles, report.unusedVertices);

  MeshData a = mesh;
  t0 = std::chrono::steady_clock::now();
  dedupeVerticesExact(a);
  t1 = std::chrono::steady_clock::now();
  std::printf("dedupeVerticesExact: %.2f ms -> %zu verts\n",
              std::chrono::duration<f64, std::milli>(t1 - t0).count(), a.positions.size());

  MeshData b = mesh;
  t0 = std::chrono::steady_clock::now();
  dedupeVertices(b);
  t1 = std::chrono::steady_clock::now();
  std::printf("dedupeVertices (legacy 1e-6): %.2f ms -> %zu verts\n",
              std::chrono::duration<f64, std::milli>(t1 - t0).count(), b.positions.size());

  MeshData c = mesh;
  f64 maxDisp = 0.0;
  t0 = std::chrono::steady_clock::now();
  dedupeVerticesApprox(c, 1e-6, &maxDisp);
  t1 = std::chrono::steady_clock::now();
  std::printf("dedupeVerticesApprox(1e-6): %.2f ms -> %zu verts, maxDisplacement=%.3e\n",
              std::chrono::duration<f64, std::milli>(t1 - t0).count(), c.positions.size(), maxDisp);
  return 0;
}
