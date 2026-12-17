#include <kimia/MeshBallGroundSimulation.h>
#include <iomanip>
#include <iostream>
int main(){
  kimia::TriangleCollisionMesh mesh;
  if(!mesh.build({{{0,-0.5,-0.5},{0,0.5,-0.5},{0,0,0.5}}})) return 2;
  std::cout<<std::setprecision(12);
  for(unsigned passes : {1U,4U,16U}) for(double overlap : {0.0, 0.00005,0.0002,0.001,0.005}) {
    kimia::RigidContactBody m,b;
    m.position={5,2,0}; m.inverseMass=1; m.inverseInertia={1,1,1};
    b.position={0,2,0}; b.inverseMass=1; b.inverseInertia={1,1,1};
    kimia::MeshBallGroundSettings s; s.ground.gravity={}; s.ground.substeps=1; s.supportPasses=passes;
    s.obstacles.push_back({{-0.6+overlap,2,0},{0.5,0.5,0.5},0,0,true});
    s.obstacles.push_back({{0.6-overlap,2,0},{0.5,0.5,0.5},0,0,true});
    kimia::MeshBallGroundReport r; r.meshSupports=42;
    auto st=kimia::advanceMeshBallGround(mesh,m,b,0.1,1.0/120,s,r);
    double left=(-0.1+overlap)+0.1-b.position.x;
    double right=b.position.x+0.1-(0.1-overlap);
    std::cout<<"passes="<<passes<<" overlap="<<overlap<<" status="<<int(st)<<" x="<<b.position.x
             <<" leftDepth="<<left<<" rightDepth="<<right<<" report="<<r.maxPenetration<<"\n";
  }
}
