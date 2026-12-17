#include <kimia/MeshImpactStep.h>
#include <cstdio>
using namespace kimia;
int main(){TriangleCollisionMesh mesh;if(!mesh.build({{{0,-1,-1},{0,1,-1},{0,0,1}}}))return 2;for(double radius:{.1,1e-6,1e-8,1e-10}){for(int mode=0;mode<2;mode++){double gap=2*radius;RigidContactBody a,b;a.angularVelocity.x=.1;b.inverseMass=1;b.position.x=-radius-gap;b.linearVelocity.x=mode?radius:0;SphereTriangleHit hit;hit.time=42;auto s=mesh.sweepSphereRotating({}, {1,0,0},.1,b.position,radius,b.linearVelocity,{},hit);MeshImpactStepResult r;r.consumedSeconds=42;auto q=advanceMeshSphereImpact(mesh,a,b,radius,1,0,0,r);std::printf("radius=%.2g gap/r=2 velocity=%s sweep=%d time=%.9g step=%d consumed=%.9g vx=%.9g\n",radius,mode?"approach":"still",int(s),hit.time,int(q),r.consumedSeconds,b.linearVelocity.x);}}}
