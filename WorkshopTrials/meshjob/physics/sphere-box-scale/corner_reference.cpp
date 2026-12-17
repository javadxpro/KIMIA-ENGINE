#include <kimia/BoxCollision.h>
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <random>
int main(){
 std::mt19937_64 gen(834017); std::uniform_real_distribution<double> e(-14,-8), ratio(.2,3.0);
 int failures=0;double maxErr=0,maxPenErr=0;
 for(int i=0;i<8000;++i){
  const double dx=std::pow(10.0,e(gen)),dy=std::pow(10.0,e(gen));
  const double sx=(i&1)?1.0:-1.0,sy=(i&2)?1.0:-1.0;
  const double x=sx*(1.0+dx),y=sy*(1.0+dy),rx=std::abs(x)-1.0,ry=std::abs(y)-1.0;
  const double distance=std::hypot(rx,ry),radius=distance*ratio(gen);
  kimia::SphereAabbHit h;auto status=kimia::sweepSphereAabb({x,y,0},radius,{}, {},{1,1,1},{},h);
  if(distance>radius+std::min(1e-7,radius*1e-6)*(1+1e-6)){if(status!=kimia::MeshSweepStatus::Miss) ++failures;continue;}
  const double nerr=std::hypot(h.normal.x-sx*rx/distance,h.normal.y-sy*ry/distance,h.normal.z);
  const double perr=std::abs(h.penetration-std::max(0.0,radius-distance));
  maxErr=std::max(maxErr,nerr); maxPenErr=std::max(maxPenErr,perr);
  if(status!=kimia::MeshSweepStatus::Hit || h.time!=0 || !std::isfinite(nerr) || nerr>1e-12 || perr>1e-20 || h.penetration<0) ++failures;
 }
 std::cout<<std::setprecision(8)<<"seed=834017 tests=8000 failures="<<failures<<" max_normal_error="<<maxErr<<" max_penetration_error="<<maxPenErr<<"\n";
 return failures?1:0;
}
