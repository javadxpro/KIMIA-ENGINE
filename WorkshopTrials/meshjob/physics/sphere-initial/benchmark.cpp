#include <kimia/MeshImpactStep.h>
#include <chrono>
#include <cstdio>
#include <vector>
using namespace kimia;
int main(){
 std::vector<CollisionTriangle> triangles{{{0,-1,-1},{0,1,-1},{0,0,1}}};
 for(int i=1;i<10000;i++){double x=10.+i;triangles.push_back({{x,-1,-1},{x,1,-1},{x,0,1}});}
 TriangleCollisionMesh mesh;if(!mesh.build(triangles))return 2;
 for(int mode=0;mode<2;mode++){
  int impacts=0;double total=0;auto t=std::chrono::steady_clock::now();
  for(int i=0;i<10000;i++){RigidContactBody a,b;b.position.x=mode?-2.:-.1;b.linearVelocity.x=mode?4.:1.;b.inverseMass=1;MeshImpactStepResult result;auto s=advanceMeshSphereImpact(mesh,a,b,.1,1.,0,0,result);impacts+=s==MeshImpactStepStatus::Impact;total+=result.consumedSeconds;}
  std::printf("mode=%s triangles=10000 calls=10000 ms=%.3f impact=%d sum_time=%.9g\n",mode?"future":"initial",std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count(),impacts,total);
 }
}
