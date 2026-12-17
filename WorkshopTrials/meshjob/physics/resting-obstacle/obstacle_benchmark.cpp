#include <kimia/MeshBallGroundSimulation.h>
#include <chrono>
#include <iostream>
int main(){
 kimia::TriangleCollisionMesh mesh;if(!mesh.build({{{0,-.5,-.5},{0,.5,-.5},{0,0,.5}}}))return 2;
 for(int n : {0,1,8,32,128}){
  kimia::RigidContactBody m,b;m.position={5,2,0};m.inverseMass=1;m.inverseInertia={1,1,1};
  b.position={0,2,0};b.inverseMass=1;b.inverseInertia={1,1,1};
  kimia::MeshBallGroundSettings s;s.ground.gravity={};s.ground.substeps=1;s.supportPasses=2;
  for(int i=0;i<n;i++)s.obstacles.push_back({{-10.0-i*2.0,2,0},{.5,.5,.5},0,0,true});
  int advanced=0;const auto t=std::chrono::steady_clock::now();
  for(int i=0;i<400;i++){kimia::MeshBallGroundReport r;
   if(kimia::advanceMeshBallGround(mesh,m,b,.1,1./120,s,r)!=kimia::MeshBallGroundStatus::Advanced)break;
   advanced++;
  }
  auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count();
  std::cout<<"obstacles="<<n<<" steps="<<advanced<<" elapsed_ms="<<elapsed<<"\n";
  if(advanced!=400)return 1;
 }
}
