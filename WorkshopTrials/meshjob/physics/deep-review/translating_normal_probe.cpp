#include <kimia/TriangleCollision.h>
#include <iomanip>
#include <iostream>
int main(){
  const kimia::CollisionTriangle tri{{-1,-1,0},{1,-1,0},{0,1,0}};
  std::cout<<std::setprecision(17);
  for(double z : {-1e-170,0.0,1e-170}) for(double v: {-1.0,1.0}) {
    kimia::SphereTriangleHit h;
    const bool hit=kimia::sweepSphereTriangle({0,0,z},1e-160,{0,0,v},{tri},{},h);
    std::cout<<"z="<<z<<" v="<<v<<" hit="<<hit<<" time="<<h.time<<" normal_z="<<h.normal.z<<"\n";
  }
}
