// Analytical control: closest point to the path is the origin; minimum
// separation is sqrt(0.8^2+0.8^2) * radius, strictly greater than radius.
#include <kimia/TriangleCollision.h>
#include <iostream>
int main() {
  const double r = 1e-11;
  const kimia::CollisionTriangle tri{{0,0,0},{1,0,0},{0,1,0}};
  kimia::TriangleCollisionMesh mesh;
  if (!mesh.build({tri})) return 2;
  kimia::SphereTriangleHit hit;
  bool result = mesh.sweepSphere({-0.8*r,-0.8*r,1e-5},r,{0,0,-2e-5},{},hit);
  std::cout << "radius=" << r << " closest_distance_over_radius=" << std::sqrt(1.28)
            << " collision=" << result << " t=" << hit.time << '\n';
  return result ? 1 : 0;
}
