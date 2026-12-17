#include <kimia/MeshImpactStep.h>
#include <algorithm>
#include <cstdio>
#include <random>
#include <vector>
using namespace kimia;
int main(){
 std::mt19937_64 rng(489211);std::uniform_real_distribution<double> pick(-.009,.009);
 int fail=0,unresolved=0;
 for(int i=0;i<6000;i++){
  const double x=pick(rng);std::vector<CollisionTriangle> tri{{{-0.01,-1,-1},{-0.01,1,-1},{-0.01,0,1}},{{x,-1,-1},{x,1,-1},{x,0,1}}};
  if(i%2)std::reverse(tri.begin(),tri.end());TriangleCollisionMesh mesh;if(!mesh.build(tri))return 2;
  RigidContactBody a,b;if(i%4>=2)a.angularVelocity.x=0.1;b.inverseMass=1;b.linearVelocity.x=-1;
  MeshImpactStepResult result;result.consumedSeconds=42;
  auto s=advanceMeshAabbImpact(mesh,a,b,{.01,.01,.01},1,0,0,result);
  if(s==MeshImpactStepStatus::UnresolvedContact)unresolved++;
  if(s!=MeshImpactStepStatus::UnresolvedContact||b.position.x!=0||b.linearVelocity.x!=-1||result.consumedSeconds!=42){if(fail<5)std::printf("failure %d x=%g status=%d\n",i,x,int(s));fail++;}
 }
 std::printf("seed=489211 cases=6000 unresolved=%d failures=%d\n",unresolved,fail);return fail?1:0;
}
