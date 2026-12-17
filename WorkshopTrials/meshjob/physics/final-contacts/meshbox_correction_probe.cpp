#include <kimia/MeshBallGroundSimulation.h>
#include <iomanip>
#include <iostream>
int main(){using namespace kimia;TriangleCollisionMesh mesh;if(!mesh.build({{{0,-1,-1},{0,1,-1},{0,1,1}},{{0,-1,-1},{0,1,1},{0,-1,1}}}))return 2;
 for(double limit : {0.000001,0.00001,0.0001,0.05})for(unsigned passes:{1U,4U}){
 RigidContactBody m,b;m.position={0,3,0};m.inverseMass=0.012922301710159;m.inverseInertia={1,1,1};m.linearVelocity.x=0.0943971698500509;
 b.position={1.10382019160308,3,0};b.inverseMass=0.0261331466069077;b.inverseInertia={1,1,1};b.linearVelocity.x=-0.0511536384294201;
 MeshDynamicBox box;box.body.position={0.499993319437385,3,0};box.body.inverseMass=5.25050362274715;box.body.linearVelocity.x=0.0389019027795062;box.halfExtents={.5,.5,.5};
 MeshBallGroundSettings s;s.ground.gravity={};s.ground.substeps=1;s.supportPasses=passes;s.ground.maxCorrection=limit;s.obstacles.push_back({{-1.09721660155837,3,0},{.5,.5,.5},0,0,false});
 MeshBallGroundReport r;r.meshSupports=42;auto st=advanceMeshBallGround(mesh,m,b,.1,1./120,s,r,&box);
 MeshAabbHit hit;auto hs=mesh.sweepAabbAtPose({m.position,m.orientation},box.body.position,box.halfExtents,{}, {},hit);
 std::cout<<std::setprecision(16)<<"limit="<<limit<<" passes="<<passes<<" status="<<int(st)<<" depth="<<(hs==MeshSweepStatus::Hit?hit.penetration:0)<<" meshx="<<m.position.x<<" boxx="<<box.body.position.x<<" report="<<r.meshSupports<<"\n";
 }}
