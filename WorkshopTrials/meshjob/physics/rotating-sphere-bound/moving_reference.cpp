#include <kimia/TriangleCollision.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
using namespace kimia;
int main(){TriangleCollisionMesh mesh;if(!mesh.build({{{0,-50,-50},{0,50,-50},{0,0,50}}}))return 2;
 std::mt19937_64 rng(339871);std::uniform_real_distribution<double> u(-1.,1.),v(0.,1.);int hits=0,miss=0,ind=0,invalid=0,bad=0;double early=0;
 for(int k=0;k<20000;k++){
  double angle=u(rng)*3.0;if(std::abs(angle)<.001)angle=.001;double t=.05+.9*v(rng),r=std::pow(10.,-4.+3.*v(rng));
  Vec3 delta{2*u(rng),2*u(rng),2*u(rng)},target{.5*r,2*u(rng),2*u(rng)};
  Quat rot=Quat::fromAxisAngle({0,0,1},angle*t);Vec3 start=rot.rotate(target)-delta*t;
  Quat poseQ=Quat::fromAxisAngle({1,2,3},3*u(rng));Vec3 offset{u(rng)*10,u(rng)*10,u(rng)*10},meshDelta{u(rng),u(rng),u(rng)};
  auto d=[&](double s){double x=start.x+delta.x*s,y=start.y+delta.y*s;return std::abs(std::cos(angle*s)*x+std::sin(angle*s)*y);};
  // If the starting point is outside, binary-search the first sampled
  // outside-to-inside transition in [0,t]; chosen t is analytically inside.
  double truth=0;if(d(0)>r){double lo=0,hi=t;for(int j=1;j<=512;j++){double at=t*j/512.;if(d(at)<=r){lo=t*(j-1)/512.;hi=at;break;}}
   for(int j=0;j<55;j++){double mid=(lo+hi)*.5;if(d(mid)>r)lo=mid;else hi=mid;}truth=hi;}
  TriangleMeshPose pose{offset,poseQ};Vec3 worldStart=offset+poseQ.rotate(start),worldAxis=poseQ.rotate({0,0,1}),sphereDelta=poseQ.rotate(delta)+meshDelta;
  SphereTriangleHit h;h.time=42;auto s=mesh.sweepSphereRotating(pose,worldAxis,angle,worldStart,r,sphereDelta,meshDelta,h);
  if(s==MeshSweepStatus::Hit){hits++;double gap=d(h.time)-r;early=std::max(early,gap);if(h.time>truth+1e-7||gap>std::min(1e-7,r*1e-6)*1.001+1e-12){if(bad<5)std::printf("late/bad k=%d t=%.12g truth=%.12g gap=%.12g r=%.9g\n",k,h.time,truth,gap,r);bad++;}}
  else if(s==MeshSweepStatus::Miss){miss++;if(bad<5)std::printf("false miss k=%d r=%g t=%g\n",k,r,t);bad++;}
  else if(s==MeshSweepStatus::Indeterminate){ind++;if(h.time!=42)bad++;}else invalid++;
 }
 std::printf("seed=339871 cases=20000 hit=%d miss=%d indeterminate=%d invalid=%d violations=%d max_positive_gap_m=%.12g\n",hits,miss,ind,invalid,bad,early);return bad||invalid?1:0;}
