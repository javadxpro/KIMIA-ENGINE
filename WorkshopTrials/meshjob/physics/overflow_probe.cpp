// Reproduction of a known unchecked overflow in the zero-angle sphere sweep.
#include <kimia/TriangleCollision.h>
#include <iostream>
int main(){
  kimia::TriangleCollisionMesh mesh;
  if(!mesh.build({{{0,0,0},{1,0,0},{0,1,0}}}))return 2;
  kimia::SphereTriangleHit hit{7.0,{8,9,10},{1,0,0}};
  auto status=mesh.sweepSphereRotating({}, {}, 0.0, {0.25,0.25,1e155}, 0.1, {0,0,-2e155}, {}, hit);
  std::cout<<"status="<<static_cast<int>(status)<<" (Invalid=0 Miss=1 Hit=2 Indeterminate=3); analytical path crosses triangle; hit.time="<<hit.time<<"\n";
  return 0;
}
