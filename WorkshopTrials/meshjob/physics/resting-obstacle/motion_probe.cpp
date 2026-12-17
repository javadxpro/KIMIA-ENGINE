#include <kimia/MeshBallGroundSimulation.h>
#include <iostream>
#include <iomanip>
int main(){
 kimia::TriangleCollisionMesh mesh; if(!mesh.build({{{0,-.5,-.5},{0,.5,-.5},{0,0,.5}}}))return 2;
 for(int scenario=0;scenario<4;scenario++){
  kimia::RigidContactBody m,b;m.position={5,2,0};m.inverseMass=1;m.inverseInertia={1,1,1};
  b.position={.100001,2,0};b.inverseMass=1;b.inverseInertia={1,1,1};
  kimia::MeshBallGroundSettings s;s.ground.gravity={};s.ground.substeps=1;s.ballFriction=0;s.ballRestitution=1;
  s.obstacles.push_back({{-.5,2,0},{.5,.5,.5},1,0,true});
  if(scenario==0){b.linearVelocity.x=240;s.obstacles.push_back({{.8,2,0},{.2,.5,.5},1,0,true});}
  if(scenario==1){s.ballRestitution=0;s.obstacles.push_back({{.41,2,0},{.2,.5,.5},0,0,true,{-10,0,0}});}
  if(scenario==2){b.linearVelocity.y=60;}
  if(scenario==3){b.linearVelocity.x=-120;}
  kimia::MeshBallGroundReport r; r.meshSupports=42;
  auto st=kimia::advanceMeshBallGround(mesh,m,b,.1,1./120,s,r);
  std::cout<<std::setprecision(12)<<"case="<<(scenario==0?"repeat_bounces":scenario==1?"moving_squeeze":scenario==2?"tangential_slide":"approach_wall")
    <<" status="<<int(st)<<" pos="<<b.position.x<<","<<b.position.y<<" v="<<b.linearVelocity.x<<","<<b.linearVelocity.y
    <<" impacts="<<r.ballObstacleImpacts<<" report="<<r.meshSupports<<" maxPen="<<r.maxPenetration<<"\n";
 }
}
