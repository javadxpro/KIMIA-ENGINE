#include <kimia/TriangleCollision.h>
#include <iostream>
#include <iomanip>
int main() {
  kimia::TriangleCollisionMesh mesh;
  if (!mesh.build({{{-1.0,-1.0,0.0},{1.0,-1.0,0.0},{0.0,1.0,0.0}}})) return 2;
  std::cout << std::setprecision(17);
  for (double z : {-2e-12, -1e-12, -5e-13, -1e-20, 0.0, 1e-20, 5e-13, 1e-12, 2e-12}) {
    kimia::MeshSphereContact c;
    auto status = mesh.closestSphereContactAtPose({}, {0,0,z}, 3e-12, 0, c);
    std::cout << "z=" << z << " status=" << int(status) << " normal_z=" << c.normal.z
              << " gap=" << c.signedGap << "\n";
  }
}
