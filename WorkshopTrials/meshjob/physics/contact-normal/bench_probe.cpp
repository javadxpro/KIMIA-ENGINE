#include <kimia/TriangleCollision.h>
#include <chrono>
#include <iostream>
int main() {
  kimia::TriangleCollisionMesh mesh;
  if(!mesh.build({{{-1,-1,0},{1,-1,0},{0,1,0}}})) return 2;
  double checksum=0;
  const auto start=std::chrono::steady_clock::now();
  for(int i=0;i<300000;++i) {
    kimia::MeshSphereContact c;
    const double z=(i%2==0?0.02:-0.02);
    if(mesh.closestSphereContactAtPose({}, {0,0,z},0.1,0,c)!=kimia::MeshSweepStatus::Hit) return 1;
    checksum+=c.signedGap+c.normal.z*0.01;
  }
  const auto end=std::chrono::steady_clock::now();
  std::cout<<"calls=300000 elapsed_ms="<<std::chrono::duration<double,std::milli>(end-start).count()<<" checksum="<<checksum<<"\n";
}
