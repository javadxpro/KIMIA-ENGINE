#include <kimia/TriangleCollision.h>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <limits>
int main(){
  kimia::TriangleCollisionMesh mesh;
  if(!mesh.build({{{0,0,0},{1,0,0},{0,1,0}}})) return 2;
  for(double d: {1e-200, std::numeric_limits<double>::denorm_min()}) {
    kimia::MeshSphereContact hit;
    auto s=mesh.closestSphereContactAtPose({}, {-d,0,-d}, 1e-12,0,hit);
    std::cout<<std::setprecision(17)<<"offset="<<d<<" status="<<int(s)<<" normal="
             <<hit.normal.x<<","<<hit.normal.y<<","<<hit.normal.z<<" length="
             <<std::hypot(hit.normal.x,hit.normal.y,hit.normal.z)<<"\n";
  }
}
