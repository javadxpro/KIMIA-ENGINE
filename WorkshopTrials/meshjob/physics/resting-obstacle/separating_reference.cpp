#include <kimia/MeshBallGroundSimulation.h>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <random>
int main(){
 kimia::TriangleCollisionMesh mesh;if(!mesh.build({{{0,-.5,-.5},{0,.5,-.5},{0,0,.5}}}))return 2;
 std::mt19937_64 rng(49719); std::uniform_real_distribution<double> uv(-10,10), away(0,10), gap(.000002,.00008);
 unsigned invalid=0,unresolved=0,mismatch=0;double maxerr=0;
 for(int i=0;i<2000;++i){
  kimia::RigidContactBody m,b;m.position={5,2,0};m.inverseMass=1;m.inverseInertia={1,1,1};
  const double d=gap(rng),boxX=uv(rng)*.5,boxY=uv(rng), rel=(i%5==0?0:away(rng));
  b.position={.1+d,2,0};b.linearVelocity={boxX+rel,uv(rng),0};b.inverseMass=1;b.inverseInertia={1,1,1};
  const auto expected=b.position+b.linearVelocity*(1./120.); const auto velocity=b.linearVelocity;
  kimia::MeshBallGroundSettings s;s.ground.gravity={};s.ground.substeps=1;s.ballFriction=0;
  s.obstacles.push_back({{-.5,2,0},{.5,1,1},0,0,true,{boxX,boxY,0}});
  kimia::MeshBallGroundReport out;const auto status=kimia::advanceMeshBallGround(mesh,m,b,.1,1./120,s,out);
  if(status==kimia::MeshBallGroundStatus::Invalid){++invalid;continue;}
  if(status==kimia::MeshBallGroundStatus::Unresolved){++unresolved;continue;}
  const double err=std::hypot(b.position.x-expected.x,b.position.y-expected.y,b.position.z-expected.z);
  maxerr=std::max(maxerr,err);
  if(err>1e-10 || std::hypot(b.linearVelocity.x-velocity.x,b.linearVelocity.y-velocity.y,b.linearVelocity.z-velocity.z)>1e-10 || out.ballObstacleImpacts!=0)++mismatch;
 }
 std::cout<<std::setprecision(9)<<"seed=49719 cases=2000 invalid="<<invalid<<" unresolved="<<unresolved<<" mismatches="<<mismatch<<" max_position_error="<<maxerr<<"\n";
 return invalid||unresolved||mismatch?1:0;
}
