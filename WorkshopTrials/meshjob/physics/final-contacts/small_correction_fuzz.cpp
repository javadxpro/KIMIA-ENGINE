#include <kimia/MeshBallGroundSimulation.h>
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <random>
int main(){
 using namespace kimia;TriangleCollisionMesh mesh;if(!mesh.build({{{0,-1,-1},{0,1,-1},{0,1,1}},{{0,-1,-1},{0,1,1},{0,-1,1}}}))return 2;
 std::mt19937_64 rng(673241);std::uniform_real_distribution<double> dx(-.004,.004), mass(-3,3), vel(-.1,.1);unsigned advanced=0,unresolved=0,invalid=0,violations=0;
 std::cout<<std::setprecision(15);
 for(int i=0;i<40000;++i){
  RigidContactBody m,b;m.position={0,3,0};m.inverseMass=std::pow(10.,mass(rng));m.inverseInertia={1,1,1};
  MeshDynamicBox box;box.body.position={.5+dx(rng),3,0};box.body.inverseMass=std::pow(10.,mass(rng));box.halfExtents={.5,.5,.5};
  b.position={1.1+dx(rng),3,0};b.inverseMass=std::pow(10.,mass(rng));b.inverseInertia={1,1,1};
  MeshBallGroundSettings s;s.ground.gravity={};s.ground.substeps=1;s.ground.maxCorrection=(i%2==0 ? 0.00001 : 0.000001);s.supportPasses=(i%3==0?1:i%3==1?4:16);
  const double side=(i&1)?1.:-1.;s.obstacles.push_back({{side*1.1+dx(rng),3,0},{.5,.5,.5},0,0,false});
  if(i%4==0){m.linearVelocity.x=vel(rng);b.linearVelocity.x=vel(rng);box.body.linearVelocity.x=vel(rng);}
  const auto mi=m, bi=b,xi=box.body; MeshBallGroundReport r; r.meshSupports=99;
  auto status=advanceMeshBallGround(mesh,m,b,.1,1./120,s,r,&box);
  if(status==MeshBallGroundStatus::Invalid){invalid++;continue;} if(status==MeshBallGroundStatus::Unresolved){unresolved++;continue;} advanced++;
  double maxdepth=0;const char* pair="none"; auto record=[&](double p,const char*n){if(p>maxdepth){maxdepth=p;pair=n;}};
  MeshAabbHit mh; auto ms=mesh.sweepAabbAtPose({m.position,m.orientation},box.body.position,box.halfExtents,{}, {},mh); if(ms==MeshSweepStatus::Hit)record(mh.penetration,"meshbox");
  MeshSphereContact mc; auto mcs=mesh.closestSphereContactAtPose({m.position,m.orientation},b.position,.1,0,mc);if(mcs==MeshSweepStatus::Hit)record(-mc.signedGap,"meshball");
  SphereAabbHit sh;auto ss=sweepSphereAabb(b.position,.1,{},box.body.position,box.halfExtents,{},sh);if(ss==MeshSweepStatus::Hit)record(sh.penetration,"ballbox");
  AabbAabbHit ah;auto as=sweepAabbAabb(box.body.position,box.halfExtents,{},s.obstacles[0].center,s.obstacles[0].halfExtents,{},ah);if(as==MeshSweepStatus::Hit)record(ah.penetration,"boxobstacle");
  MeshAabbHit oh;auto os=mesh.sweepAabbAtPose({m.position,m.orientation},s.obstacles[0].center,s.obstacles[0].halfExtents,{}, {},oh);if(os==MeshSweepStatus::Hit)record(oh.penetration,"meshobstacle");
  if(maxdepth>s.ground.maxCorrection+1e-9){violations++;if(violations<=10)std::cout<<"case="<<i<<" pair="<<pair<<" depth="<<maxdepth<<" allowed="<<s.ground.maxCorrection<<" passes="<<s.supportPasses<<" mi="<<mi.inverseMass<<" bi="<<bi.inverseMass<<" xi="<<xi.inverseMass<<" positions="<<mi.position.x<<","<<bi.position.x<<","<<xi.position.x<<","<<s.obstacles[0].center.x<<" velocities="<<mi.linearVelocity.x<<","<<bi.linearVelocity.x<<","<<xi.linearVelocity.x<<" final="<<m.position.x<<","<<b.position.x<<","<<box.body.position.x<<"\n";}
 }
 std::cout<<"seed=673241 cases=40000 advanced="<<advanced<<" unresolved="<<unresolved<<" invalid="<<invalid<<" violations_gt_maxCorrection="<<violations<<"\n";
}
