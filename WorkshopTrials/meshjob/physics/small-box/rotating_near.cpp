#include <kimia/MeshImpactStep.h>
#include <cstdio>
using namespace kimia;
int main(){TriangleCollisionMesh m;if(!m.build({{{0,-1,-1},{0,1,-1},{0,0,1}}}))return 2;RigidContactBody a,b;a.angularVelocity.x=.1;b.position.x=-.10000005;b.linearVelocity.x=1;b.inverseMass=1;MeshAabbHit deep;auto d=m.deepestAabbContactAtPose({},b.position,{.1,.1,.1},deep);MeshImpactStepResult r;auto s=advanceMeshAabbImpact(m,a,b,{.1,.1,.1},1,0,0,r);std::printf("gap=%.9g exact=%d step=%d time=%.9g vx=%.9g\n",.10000005-.1,int(d),int(s),r.consumedSeconds,b.linearVelocity.x);return d==MeshSweepStatus::Miss&&s==MeshImpactStepStatus::Impact&&r.consumedSeconds==0?0:1;}
