#include <kimia/TriangleCollision.h>
#include <kimia/MathUtils.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
using namespace kimia;
int main(){TriangleCollisionMesh mesh;if(!mesh.build({{{0,-3,-3},{0,3,-3},{0,0,3}}}))return 2;
 std::mt19937_64 rng(426301);std::uniform_real_distribution<double> u(0,1);int hit=0,miss=0,ind=0,invalid=0,violations=0;double maxerror=0,maxgap=0;
 for(int k=0;k<4000;k++){double radius=std::pow(10.,-4+u(rng)*3.7);double angle=kPi/2;SphereTriangleHit h;h.time=42;
 auto s=mesh.sweepSphereRotating({}, {0,0,1},angle,{1,0,0},radius,{},{},h);double truth=std::acos(radius)/angle;
 if(s==MeshSweepStatus::Hit){hit++;double gap=std::abs(std::cos(h.time*angle))-radius;double err=truth-h.time;maxerror=std::max(maxerror,std::abs(err));maxgap=std::max(maxgap,gap);if(err < -1e-9 || gap>std::min(1e-7,radius*1e-6)*1.00001+1e-14){if(violations<3)std::printf("bad r=%.9g time=%.9g err=%.9g gap=%.9g\n",radius,h.time,err,gap);violations++;}}
 else if(s==MeshSweepStatus::Miss)miss++;else if(s==MeshSweepStatus::Indeterminate)ind++;else invalid++;
 }
 std::printf("seed=426301 cases=4000 hit=%d miss=%d indeterminate=%d invalid=%d violations=%d max_time_error=%.12g max_gap_m=%.12g\n",hit,miss,ind,invalid,violations,maxerror,maxgap);return miss||invalid||violations?1:0;}
