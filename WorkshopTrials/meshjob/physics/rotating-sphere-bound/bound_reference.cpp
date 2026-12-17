#include <kimia/TriangleCollision.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
using namespace kimia;
int main(){std::mt19937_64 rng(799511);std::uniform_real_distribution<double> u(-1,1),scale(-8,8),unit(0,1);int bad=0;double maxratio=0;
 for(int i=0;i<200000;i++){
  double factor=std::pow(10.,scale(rng)),angle=3*u(rng),t=unit(rng);
  Vec3 start{u(rng)*factor,u(rng)*factor,u(rng)*factor},motion{u(rng)*factor,u(rng)*factor,u(rng)*factor},axis{u(rng),u(rng),u(rng)};
  double axisLength=std::hypot(axis.x,axis.y,axis.z);if(axisLength<1e-9){i--;continue;}axis=axis/axisLength;
  Vec3 p=start+motion*t,end=start+motion,derivative=motion-cross(axis,p)*angle;
  double speed=std::hypot(derivative.x,derivative.y,derivative.z);
  double bound=std::hypot(motion.x,motion.y,motion.z)+std::abs(angle)*std::max(std::hypot(start.x,start.y,start.z),std::hypot(end.x,end.y,end.z));
  if(!std::isfinite(bound)||speed>bound*(1+1e-12)){if(bad<3)std::printf("bad i=%d speed=%.17g bound=%.17g\n",i,speed,bound);bad++;}
  if(bound>0)maxratio=std::max(maxratio,speed/bound);
 }
 std::printf("seed=799511 samples=200000 violations=%d max_speed_over_bound=%.12g\n",bad,maxratio);return bad?1:0;}
