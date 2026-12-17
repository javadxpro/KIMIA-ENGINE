#include <kimia/TriangleCollision.h>
#include <chrono>
#include <iomanip>
#include <iostream>
int main(){using namespace kimia;for(int n:{100,1000,10000}){
 std::vector<CollisionTriangle> tris;tris.reserve(n);for(int i=0;i<n;++i){double x=2.0+i*.01;tris.push_back({{x,-1,-1},{x,1,-1},{x,0,1}});}
 TriangleCollisionMesh mesh;if(!mesh.build(tris))return 2;MeshAabbHit hit;int missed=0;auto start=std::chrono::steady_clock::now();
 for(int k=0;k<20;++k)if(mesh.deepestAabbContactAtPose({}, {},{.5,.5,.5},hit)==MeshSweepStatus::Miss)++missed;
 auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
 std::cout<<"triangles="<<n<<" queries=20 miss="<<missed<<" elapsed_ms="<<std::setprecision(6)<<elapsed<<"\n";if(missed!=20)return 1;
}}
