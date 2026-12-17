#include <kimia/MeshImpactStep.h>
#include <cstdio>
using namespace kimia;
int main(){
 TriangleCollisionMesh mesh; if(!mesh.build({{{-0.1,-1,-1},{-0.1,1,-1},{-0.1,0,1}},{{0,-1,-1},{0,1,-1},{0,0,1}}}))return 2;
 RigidContactBody a,b; b.inverseMass=1; b.linearVelocity={-1,0,0}; MeshAabbHit first,deep;
 auto s=mesh.sweepAabbAtPose({},b.position,{.1,.1,.1},b.linearVelocity,{},first);
 auto d=mesh.deepestAabbContactAtPose({},b.position,{.1,.1,.1},deep);
 MeshImpactStepResult result;result.consumedSeconds=123; auto r=advanceMeshAabbImpact(mesh,a,b,{.1,.1,.1},1,0,0,result);
 std::printf("first=%d depth=%g normal=%g deep=%d depth=%g step=%d vx=%g consumed=%g\n",int(s),first.penetration,first.normal.x,int(d),deep.penetration,int(r),b.linearVelocity.x,result.consumedSeconds);
}
