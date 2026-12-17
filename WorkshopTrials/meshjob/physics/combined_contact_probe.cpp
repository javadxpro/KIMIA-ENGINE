#include <kimia/MeshBallGroundSimulation.h>
#include <iostream>
int main(){
 kimia::TriangleCollisionMesh mesh; if(!mesh.build({{{-1,0,-1},{1,0,-1},{1,0,1}},{{-1,0,-1},{1,0,1},{-1,0,1}}}))return 2;
 for(unsigned passes : {1U,4U}) for(double overlap : {0.00001,0.001,0.01,0.04}) {
  kimia::RigidContactBody body,ball;body.inverseMass=1;body.inverseInertia={1,1,1};ball.position={10,2,0};ball.inverseMass=1;ball.inverseInertia={1,1,1};
  kimia::MeshBallGroundSettings cfg;cfg.ground.gravity={};cfg.ground.substeps=1;cfg.supportPasses=passes;
  kimia::MeshKinematicObstacle obs;obs.center={0,0.5-overlap,0};obs.halfExtents={0.5,0.5,0.5};obs.ballCollision=false;cfg.obstacles.push_back(obs);
  kimia::MeshBallGroundReport report;report.meshSupports=999;
  auto st=kimia::advanceMeshBallGround(mesh,body,ball,0.1,1.0/120,cfg,report);
  std::vector<kimia::MeshPlaneContact> contacts;auto cs=mesh.planeContactManifold({body.position,body.orientation},{0,1,0},0,0,contacts);
  double minY=0; for(auto c:contacts)minY=std::min(minY,c.signedDistance);
  std::cout<<"passes="<<passes<<" overlap="<<overlap<<" status="<<int(st)<<" y="<<body.position.y<<" minY="<<minY<<" reportPen="<<report.maxPenetration<<" meshSupports="<<report.meshSupports<<" contact="<<int(cs)<<"\n";
 }
}
