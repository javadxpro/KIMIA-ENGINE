#include <kimia/MeshBallSimulation.h>
#include <cstdio>
using namespace kimia;
int main(){TriangleCollisionMesh mesh;if(!mesh.build({{{-.1,-1,-1},{-.1,1,-1},{-.1,0,1}},{{0,-1,-1},{0,1,-1},{0,0,1}}}))return 2;RigidContactBody a,b; b.inverseMass=1;b.linearVelocity.x=-1;MeshBallSettings settings;settings.gravity={}; MeshBallStepReport report;report.impacts=42;auto status=advanceMeshBall(mesh,a,b,.1,1./120,settings,report);std::printf("status=%d vx=%.9g pos=%.9g impacts=%u\n",int(status),b.linearVelocity.x,b.position.x,report.impacts);}
