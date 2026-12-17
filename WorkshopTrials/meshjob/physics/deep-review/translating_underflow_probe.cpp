#include <kimia/TriangleCollision.h>
#include <iomanip>
#include <iostream>
int main(){
  const kimia::CollisionTriangle tri{{-1,-1,0},{1,-1,0},{0,1,0}};
  std::cout<<std::setprecision(17);
  for (double z : {-2e-200,-0.5e-200,0.5e-200,2e-200}) {
    kimia::SphereTriangleHit hit; hit.time=42;
    const bool status=kimia::sweepSphereTriangle({0,0,z},1e-200,{},tri,{},hit);
    std::cout<<"z="<<z<<" radius=1e-200 hit="<<status<<" time="<<hit.time<<" normal_z="<<hit.normal.z<<"\n";
  }
}
