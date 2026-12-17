#include <kimia/MeshBallGroundSimulation.h>
#include <iostream>
int main(){kimia::TriangleCollisionMesh mesh;if(!mesh.build({{{0,-1,-1},{0,1,-1},{0,1,1}},{{0,-1,-1},{0,1,1},{0,-1,1}}}))return 2;
for(unsigned passes : {1U,4U})for(double overlap : {0.0,0.00005,0.0002,0.001,0.01}){
 kimia::RigidContactBody body,ball;body.position={10,10,0};body.inverseMass=1;body.inverseInertia={1,1,1};ball.position={0,2,0};ball.inverseMass=1;ball.inverseInertia={1,1,1};
 kimia::MeshDynamicBox box;box.body.position={.6,2,0};box.body.inverseMass=1;box.halfExtents={.5,.5,.5};
 kimia::MeshBallGroundSettings cfg;cfg.ground.gravity={};cfg.ground.substeps=1;cfg.supportPasses=passes;kimia::MeshKinematicObstacle wall;wall.center={1.6-overlap,2,0};wall.halfExtents={.5,.5,.5};wall.ballCollision=false;cfg.obstacles.push_back(wall);
 kimia::MeshBallGroundReport report; report.meshSupports=919;
 auto status=kimia::advanceMeshBallGround(mesh,body,ball,.1,1.0/120,cfg,report,&box);
 kimia::SphereAabbHit h;auto s=kimia::sweepSphereAabb(ball.position,.1,{},box.body.position,box.halfExtents,{},h);
 std::cout<<"passes="<<passes<<" overlap="<<overlap<<" status="<<int(status)<<" boxX="<<box.body.position.x<<" ballX="<<ball.position.x<<" depth="<<(s==kimia::MeshSweepStatus::Hit?h.penetration:0)<<" reportPen="<<report.maxPenetration<<"\n";
}}
