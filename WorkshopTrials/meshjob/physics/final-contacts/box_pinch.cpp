#include <kimia/MeshBallGroundSimulation.h>
#include <iomanip>
#include <iostream>
int main(){
 kimia::TriangleCollisionMesh mesh; if(!mesh.build({{{0,-.5,-.5},{0,.5,-.5},{0,0,.5}}}))return 2;
 std::cout<<std::setprecision(12);
 for(unsigned passes:{1U,4U,16U})for(double overlap:{0.,0.00002,0.00005,0.0002,0.001,0.01}){
  kimia::RigidContactBody m,b;m.position={8,2,0};m.inverseMass=1;m.inverseInertia={1,1,1};b.position={-8,2,0};b.inverseMass=1;b.inverseInertia={1,1,1};
  kimia::MeshDynamicBox box;box.body.position={0,2,0};box.body.inverseMass=1;box.halfExtents={.5,.5,.5};
  kimia::MeshBallGroundSettings s;s.ground.gravity={};s.ground.substeps=1;s.supportPasses=passes;
  s.obstacles.push_back({{-1+overlap,2,0},{.5,.5,.5},0,0,false});s.obstacles.push_back({{1-overlap,2,0},{.5,.5,.5},0,0,false});
  kimia::MeshBallGroundReport r;r.meshSupports=42;auto st=kimia::advanceMeshBallGround(mesh,m,b,.1,1./120,s,r,&box);
  std::cout<<"passes="<<passes<<" overlap="<<overlap<<" status="<<int(st)<<" boxx="<<box.body.position.x<<" left="<<overlap-box.body.position.x<<" right="<<overlap+box.body.position.x<<" report="<<r.meshSupports<<"\n";
 }
}
