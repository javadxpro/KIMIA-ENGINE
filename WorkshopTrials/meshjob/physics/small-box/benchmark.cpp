#include <kimia/MeshImpactStep.h>
#include <chrono>
#include <cstdio>
#include <vector>
using namespace kimia;
int main(){
 std::vector<CollisionTriangle> tris;tris.push_back({{0,-1,-1},{0,1,-1},{0,0,1}});
 for(int i=1;i<1000;i++){double x=10+i;tris.push_back({{x,-1,-1},{x,1,-1},{x,0,1}});}
 TriangleCollisionMesh mesh;if(!mesh.build(tris))return 2;
 for(int mode=0;mode<2;mode++){
  auto start=std::chrono::steady_clock::now();int impact=0;double total=0;
  for(int i=0;i<300;i++) {RigidContactBody a,b;b.position.x=mode ? -2.0 : -0.1;b.linearVelocity.x=1;b.inverseMass=1;MeshImpactStepResult result;auto s=advanceMeshAabbImpact(mesh,a,b,{.1,.1,.1},3,0,0,result);impact+=s==MeshImpactStepStatus::Impact;total+=result.consumedSeconds;}
  auto end=std::chrono::steady_clock::now();std::printf("mode=%s triangles=1000 calls=300 ms=%.3f impact=%d sum_time=%.6f\n",mode?"future":"initial",std::chrono::duration<double,std::milli>(end-start).count(),impact,total);
 }
}
