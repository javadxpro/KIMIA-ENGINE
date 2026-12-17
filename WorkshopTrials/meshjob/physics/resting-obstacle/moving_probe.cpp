#include <kimia/MeshBallGroundSimulation.h>
#include <iostream>
int main(){kimia::TriangleCollisionMesh mesh;if(!mesh.build({{{0,-.5,-.5},{0,.5,-.5},{0,0,.5}}}))return 2;
 for(int pinched=0;pinched<2;pinched++){kimia::RigidContactBody m,b;m.position={5,2,0};m.inverseMass=1;m.inverseInertia={1,1,1};b.position={.100001,2,0};b.inverseMass=1;b.inverseInertia={1,1,1};
 kimia::MeshBallGroundSettings s;s.ground.gravity={};s.ground.substeps=1;s.ballFriction=0;s.ballRestitution=0;
 s.obstacles.push_back({{-.5,2,0},{.5,.5,.5},0,0,true,{2,0,0}});
 if(pinched)s.obstacles.push_back({{.400001,2,0},{.2,.5,.5},0,0,true});
 kimia::MeshBallGroundReport r;r.meshSupports=42; auto st=kimia::advanceMeshBallGround(mesh,m,b,.1,1./120,s,r);
 std::cout<<"pinched="<<pinched<<" status="<<int(st)<<" x="<<b.position.x<<" vx="<<b.linearVelocity.x<<" impacts="<<r.ballObstacleImpacts<<" report="<<r.meshSupports<<"\n";}}
