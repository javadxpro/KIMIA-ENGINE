#include <kimia/MeshImpactStep.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
using namespace kimia;
int main(){
 TriangleCollisionMesh mesh; if(!mesh.build({{{0,-1,-1},{0,1,-1},{0,0,1}}})) return 2;
 std::mt19937_64 rng(918327);std::uniform_real_distribution<double> logsize(-9,-2),unit(0,1);
 int fail=0, impacts=0, unresolved=0;
 for(int i=0;i<12000;i++){
  double h=std::pow(10.0,logsize(rng)); double ratio=i%2==0 ? unit(rng)*0.8e-6 : (1.2e-6+unit(rng)*(0.5-1.2e-6));
  double depth=h*ratio; RigidContactBody a,b; b.position.x=-h+depth;b.linearVelocity.x=1;b.inverseMass=1;
  MeshImpactStepResult result;result.consumedSeconds=42; auto status=advanceMeshAabbImpact(mesh,a,b,{h,2*h,3*h},1,0,0,result);
  auto expected=i%2==0 ? MeshImpactStepStatus::Impact : MeshImpactStepStatus::UnresolvedContact;
  if(status==MeshImpactStepStatus::Impact)impacts++;if(status==MeshImpactStepStatus::UnresolvedContact)unresolved++;
  if(status!=expected || (expected==MeshImpactStepStatus::UnresolvedContact && (b.position.x != -h+depth || b.linearVelocity.x!=1 || result.consumedSeconds!=42))){
   if(fail<5)std::printf("failure i=%d half=%.17g ratio=%.17g status=%d\n",i,h,ratio,int(status)); fail++;
  }
 }
 std::printf("seed=918327 cases=12000 impacts=%d unresolved=%d failures=%d\n",impacts,unresolved,fail);return fail?1:0;
}
