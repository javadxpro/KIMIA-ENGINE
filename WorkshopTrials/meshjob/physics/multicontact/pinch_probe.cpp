#include <kimia/MeshBallGroundSimulation.h>
#include <iostream>
int main(){kimia::TriangleCollisionMesh mesh;if(!mesh.build({{{0,-1,-1},{0,1,-1},{0,1,1}},{{0,-1,-1},{0,1,1},{0,-1,1}}}))return 2;
for(unsigned passes : {1U,4U})for(double overlap : {0.0,0.00005,0.0002,0.001,0.01}){
 kimia::RigidContactBody body,ball;body.position={0,2,0};body.inverseMass=1;body.inverseInertia={1,1,1};ball.position={.1,2,0};ball.inverseMass=1;ball.inverseInertia={1,1,1};
 kimia::MeshBallGroundSettings cfg;cfg.ground.gravity={};cfg.ground.substeps=1;cfg.supportPasses=passes;kimia::MeshKinematicObstacle wall;wall.center={.7-overlap,2,0};wall.halfExtents={.5,.5,.5};cfg.obstacles.push_back(wall);
 kimia::MeshBallGroundReport report; report.meshSupports=919;
 auto status=kimia::advanceMeshBallGround(mesh,body,ball,.1,1.0/120,cfg,report);
 kimia::MeshSphereContact c;auto s=mesh.closestSphereContactAtPose({body.position,body.orientation},ball.position,.1,.1,c);
 std::cout<<"passes="<<passes<<" overlap="<<overlap<<" status="<<int(status)<<" meshX="<<body.position.x<<" ballX="<<ball.position.x<<" gap="<<(s==kimia::MeshSweepStatus::Hit?c.signedGap:999)<<" reportPen="<<report.maxPenetration<<"\n";
}}
