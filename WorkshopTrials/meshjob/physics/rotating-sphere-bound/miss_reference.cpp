#include <kimia/TriangleCollision.h>
#include <cmath>
#include <cstdio>
#include <random>
using namespace kimia;
int main(){TriangleCollisionMesh mesh;if(!mesh.build({{{0,-50,-50},{0,50,-50},{0,0,50}}}))return 2;
 std::mt19937_64 rng(678231);std::uniform_real_distribution<double> u(-1,1),v(0,1);int hit=0,miss=0,ind=0,invalid=0;
 for(int i=0;i<10000;i++){
  double angle=.3*u(rng),r=.001+.499*v(rng);if(std::abs(angle)<.001)angle=.001;
  Vec3 start{5.,.5*u(rng),2*u(rng)},delta{.5*u(rng),.5*u(rng),.5*u(rng)};
  SphereTriangleHit h;h.time=42;auto s=mesh.sweepSphereRotating({}, {0,0,1},angle,start,r,delta,{},h);
  // Throughout [0,1], signed plane distance > 4.5*cos(.3)-sin(.3) > 3.9,
  // whereas radius < 0.5. Hence there is no possible triangle contact.
  if(s==MeshSweepStatus::Hit)hit++;else if(s==MeshSweepStatus::Miss)miss++;else if(s==MeshSweepStatus::Indeterminate)ind++;else invalid++;
  if(s!=MeshSweepStatus::Hit&&h.time!=42)return 3;
 }
 std::printf("seed=678231 cases=10000 hit=%d miss=%d indeterminate=%d invalid=%d\n",hit,miss,ind,invalid);return hit||invalid?1:0;}
