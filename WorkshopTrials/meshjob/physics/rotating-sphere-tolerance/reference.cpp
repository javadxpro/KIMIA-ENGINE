#include <kimia/TriangleCollision.h>
#include <cmath>
#include <cstdio>
#include <random>
using namespace kimia;
int main(){TriangleCollisionMesh mesh;if(!mesh.build({{{-2,-2,0},{2,-2,0},{0,2,0}}}))return 2;
 std::mt19937_64 rng(676412);std::uniform_real_distribution<double> u(0,1);int h[2]={},m[2]={},i[2]={},bad=0,inv=0;double maxearly=0;
 for(int k=0;k<6000;k++){int mode=k%2;double r=std::pow(10.,-9.+u(rng)*8.);double gap=r*(2.+u(rng)*3.);double z=r+gap;double dz=mode? -gap*1.5:0.;double angle=(k%4<2?0.001:0.1);SphereTriangleHit hit;hit.time=42;
  auto s=mesh.sweepSphereRotating({}, {0,0,1},angle,{0,0,z},r,{0,0,dz},{},hit);double truth=mode?gap/(-dz):2.;
  if(s==MeshSweepStatus::Hit){h[mode]++;double d=std::abs(z+dz*hit.time);double early=d-r;maxearly=std::max(maxearly,early/r);if(hit.time<0 || hit.time>truth+1e-8){if(bad<3)std::printf("bad hit k=%d time=%g truth=%g\n",k,hit.time,truth);bad++;}}
  else if(s==MeshSweepStatus::Miss){m[mode]++;if(mode){if(bad<3)std::printf("false miss k=%d r=%g\n",k,r);bad++;}if(hit.time!=42)bad++;}
  else if(s==MeshSweepStatus::Indeterminate){i[mode]++;if(hit.time!=42)bad++;}else inv++;
 }
 std::printf("seed=676412 cases=6000 static hit=%d miss=%d indeterminate=%d approaching hit=%d miss=%d indeterminate=%d invalid=%d failures=%d max_early_over_radius=%.9g\n",h[0],m[0],i[0],h[1],m[1],i[1],inv,bad,maxearly);return bad||inv?1:0;}
