#include <kimia/BoxCollision.h>
#include <cmath>
#include <iomanip>
#include <iostream>
int main() {
  std::cout << std::setprecision(17);
  for(double radius : {1e-13, 1e-12, 1e-7}) {
    kimia::SphereAabbHit h;
    const double p=1.0+5e-13;
    auto s=kimia::sweepSphereAabb({p,p,0},radius,{}, {},{1,1,1},{},h);
    std::cout<<"r="<<radius<<" gap="<<std::hypot(p-1,p-1)<<" status="<<int(s)
             <<" normal="<<h.normal.x<<","<<h.normal.y<<","<<h.normal.z
             <<" penetration="<<h.penetration<<" point="<<h.point.x<<","<<h.point.y<<"\n";
  }
}
