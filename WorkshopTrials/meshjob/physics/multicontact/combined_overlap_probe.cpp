#include <kimia/MeshBallGroundSimulation.h>
#include <iostream>
int main(){kimia::TriangleCollisionMesh mesh;if(!mesh.build({{{0,-1,-1},{0,1,-1},{0,1,1}},{{0,-1,-1},{0,1,1},{0,-1,1}}}))return 2;
 for(double r : {0.1,1e-6,1e-7,1e-8,1e-11}) {kimia::RigidContactBody m,b;m.position={0,2,0};m.inverseMass=1;m.inverseInertia={1,1,1};b.inverseMass=1;b.inverseInertia={1,1,1};b.position={r*.1,2,0};b.linearVelocity={-1,0,0};kimia::MeshBallGroundReport result;result.meshSupports=42;kimia::MeshBallGroundSettings cfg;cfg.ground.gravity={};cfg.ground.substeps=1;
 auto status=kimia::advanceMeshBallGround(mesh,m,b,r,1.0/120,cfg,result);
 std::cout<<"radius="<<r<<" initial_depth="<<.9*r<<" status="<<int(status)<<" ball_velocity_x="<<b.linearVelocity.x<<" ball.x="<<b.position.x<<" meshSupports="<<result.meshSupports<<"\n";
 }
}
