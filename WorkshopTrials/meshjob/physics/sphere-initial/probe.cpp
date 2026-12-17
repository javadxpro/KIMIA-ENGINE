#include <kimia/MeshImpactStep.h>
#include <cstdio>
using namespace kimia;
int main(){TriangleCollisionMesh mesh;if(!mesh.build({{{-.1,-1,-1},{-.1,1,-1},{-.1,0,1}},{{0,-1,-1},{0,1,-1},{0,0,1}}}))return 2;
 for(double angular:{0.,.1}){RigidContactBody a,b; a.angularVelocity.x=angular; b.inverseMass=1;b.linearVelocity.x=-1;SphereTriangleHit first;MeshSphereContact closest;
 auto s=mesh.sweepSphereRotating({}, {1,0,0},angular,{},.1,b.linearVelocity,{},first);auto c=mesh.closestSphereContactAtPose({}, {},.1,0,closest); MeshImpactStepResult result;result.consumedSeconds=42;auto r=advanceMeshSphereImpact(mesh,a,b,.1,1,0,0,result);
 std::printf("angle=%g sweep=%d first_dist=%.9g closest=%d signed_gap=%.9g step=%d velocity=%.9g consumed=%.9g\n",angular,int(s),std::hypot(first.point.x,first.point.y,first.point.z),int(c),closest.signedGap,int(r),b.linearVelocity.x,result.consumedSeconds);
 }}
