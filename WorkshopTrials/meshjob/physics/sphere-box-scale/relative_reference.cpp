#include <kimia/BoxCollision.h>
#include <cmath>
#include <cstdio>
#include <random>
using namespace kimia;
int main(){std::mt19937_64 rng(665113);std::uniform_real_distribution<double> u(-1,1),q(0,1),e(-8,1);int bad=0,hit=0,miss=0,ind=0;double maxTime=0,maxPoint=0,maxNormal=0;
 for(int i=0;i<30000;i++){
  double scale=std::pow(10.,e(rng));Vec3 center{u(rng)*4*scale,u(rng)*4*scale,u(rng)*4*scale},delta{u(rng)*6*scale,u(rng)*6*scale,u(rng)*6*scale};Vec3 half{(.2+q(rng))*scale,(.2+q(rng))*scale,(.2+q(rng))*scale};double radius=(.1+q(rng))*scale;
  Vec3 offset{u(rng)*scale,u(rng)*scale,u(rng)*scale},boxMotion{u(rng)*scale,u(rng)*scale,u(rng)*scale};SphereAabbHit a,b;a.time=b.time=42;
  auto sa=sweepSphereAabb(center,radius,delta,{},half,{},a),sb=sweepSphereAabb(center+offset,radius,delta+boxMotion,offset,half,boxMotion,b);
  bool failure=sa!=sb;if(sa==MeshSweepStatus::Hit){hit++;double dt=std::abs(a.time-b.time);Vec3 dp=b.point-a.point-offset-boxMotion*b.time,dn=b.normal-a.normal;double pt=std::hypot(dp.x,dp.y,dp.z)/scale,n=std::hypot(dn.x,dn.y,dn.z);maxTime=std::max(maxTime,dt);maxPoint=std::max(maxPoint,pt);maxNormal=std::max(maxNormal,n);failure|=dt>1e-8||pt>1e-7||n>1e-7;}
  else if(sa==MeshSweepStatus::Miss)miss++;else if(sa==MeshSweepStatus::Indeterminate)ind++;else failure=true;
  if(failure){if(bad<4)std::printf("failure i=%d status=%d/%d t=%.17g/%.17g\n",i,int(sa),int(sb),a.time,b.time);bad++;}
 }
 std::printf("seed=665113 cases=30000 hit=%d miss=%d indeterminate=%d failures=%d max_time=%.9g max_point_over_scale=%.9g max_normal=%.9g\n",hit,miss,ind,bad,maxTime,maxPoint,maxNormal);return bad?1:0;}
