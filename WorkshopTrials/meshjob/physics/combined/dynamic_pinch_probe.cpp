#include <kimia/MeshBallGroundSimulation.h>
#include <iostream>
int main(){kimia::TriangleCollisionMesh mesh;if(!mesh.build({{{-1,0,-1},{1,0,-1},{0,0,1}}}))return 2;
for (unsigned pass : {1U,4U}) for(double overlap:{0.0,0.00005,0.0002,0.001}){
 kimia::RigidContactBody body,ball;body.position={10,10,0};body.inverseMass=1;body.inverseInertia={1,1,1};ball.position={10,5,0};ball.inverseMass=1;ball.inverseInertia={1,1,1};
 kimia::MeshBallGroundSettings cfg;cfg.ground.gravity={};cfg.ground.substeps=1;cfg.supportPasses=pass;kimia::MeshKinematicObstacle obs;obs.center={0,1.5-overlap,0};obs.halfExtents={.5,.5,.5};cfg.obstacles.push_back(obs);
 kimia::MeshDynamicBox dynamic;dynamic.body.position={0,.5,0};dynamic.body.inverseMass=1;dynamic.body.inverseInertia={};dynamic.halfExtents={.5,.5,.5};
 kimia::MeshBallGroundReport report;report.meshSupports=999;auto st=kimia::advanceMeshBallGround(mesh,body,ball,.1,1.0/120,cfg,report,&dynamic);
 std::cout<<"passes="<<pass<<" overlap="<<overlap<<" status="<<int(st)<<" y="<<dynamic.body.position.y<<" penetration="<<(.5-dynamic.body.position.y)<<" report.maxPen="<<report.maxPenetration<<"\n";
}}
