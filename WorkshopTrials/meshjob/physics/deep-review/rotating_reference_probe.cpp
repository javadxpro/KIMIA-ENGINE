#include <kimia/TriangleCollision.h>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <random>
int main(){
 kimia::TriangleCollisionMesh mesh;
 if(!mesh.build({{{-1,-1,0},{1,-1,0},{0,1,0}}}))return 2;
 std::mt19937_64 gen(10631); std::uniform_real_distribution<double> exponent(-250,-8);
 int fail=0; double maxErr=0;
 for(int i=0;i<6000;i++){
  const double distance=std::pow(10.0,exponent(gen)); const double sign=(i&1)?1.0:-1.0;
  const double vel=(i&2)?1.0:-1.0; kimia::SphereTriangleHit hit;
  const auto s=mesh.sweepSphereRotating({}, {0,0,1},0.01,{0,0,sign*distance},1e-155,{0,0,vel*0.01},{},hit);
  const double error=std::hypot(hit.normal.x,hit.normal.y,hit.normal.z-sign); maxErr=std::max(maxErr,error);
  if(s!=kimia::MeshSweepStatus::Hit || hit.time!=0 || !std::isfinite(error) || error>1e-12)++fail;
 }
 std::cout<<"seed=10631 tests=6000 failures="<<fail<<" max_normal_error="<<maxErr<<"\n";
 return fail?1:0;
}
