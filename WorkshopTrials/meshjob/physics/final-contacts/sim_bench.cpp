#include <kimia/MeshBallGroundSimulation.h>
#include <chrono>
#include <iostream>
int main(){using namespace kimia;for(int n:{10,100,1000,10000}){
 std::vector<CollisionTriangle> t;t.reserve(n);for(int i=0;i<n;++i){double z=i*.01;t.push_back({{0,-.1,z},{0,.1,z},{0,0,z+.1}});}
 TriangleCollisionMesh mesh;if(!mesh.build(t))return 2;RigidContactBody m,b;m.position={0,3,0};m.inverseMass=1;m.inverseInertia={1,1,1};b.position={-20,3,0};b.inverseMass=1;b.inverseInertia={1,1,1};
 MeshDynamicBox box;box.body.position={20,3,0};box.body.inverseMass=1;box.halfExtents={.2,.2,.2};
 MeshBallGroundSettings s;s.ground.gravity={};s.ground.substeps=1;s.supportPasses=1;
 auto start=std::chrono::steady_clock::now();int passed=0;
 for(int k=0;k<10;++k){MeshBallGroundReport report;if(advanceMeshBallGround(mesh,m,b,.1,1./120,s,report,&box)!=MeshBallGroundStatus::Advanced)break;++passed;}
 auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
 std::cout<<"triangles="<<n<<" steps="<<passed<<" elapsed_ms="<<ms<<"\n";if(passed!=10)return 1;
}}
