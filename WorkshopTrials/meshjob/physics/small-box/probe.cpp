#include <kimia/MeshImpactStep.h>
#include <cstdio>
using namespace kimia;
int main(){
 TriangleCollisionMesh mesh;
 if(!mesh.build({{{0,-1,-1},{0,1,-1},{0,0,1}}})) return 2;
 for(double h : {1e-2,1e-5,1e-8}) {
  RigidContactBody a,b; b.position={-0.5*h,0,0}; b.linearVelocity={1,0,0}; b.inverseMass=1;
  MeshAabbHit hit; auto sweep=mesh.sweepAabbAtPose({},b.position,{h,h,h},{},{},hit);
  MeshImpactStepResult r;r.consumedSeconds=123;
  auto status=advanceMeshAabbImpact(mesh,a,b,{h,h,h},1.0,0,0,r);
  std::printf("half=%.9g penetration=%.9g sweep=%d step=%d box_vx=%.9g consumed=%.9g\n",h,hit.penetration,int(sweep),int(status),b.linearVelocity.x,r.consumedSeconds);
 }
}
