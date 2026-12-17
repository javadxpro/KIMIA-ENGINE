#include <kimia/MeshImpactStep.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>
using namespace kimia;
int main(){
 std::mt19937_64 rng(114932);std::uniform_real_distribution<double> logsize(-6,-0.4),offset(-.85,.85);
 int failures=0,unresolved=0;
 for(int i=0;i<10000;i++){
  const double r=std::pow(10.,logsize(rng)),x=offset(rng)*r;
  std::vector<CollisionTriangle> tri{{{-r,-2,-2},{-r,2,-2},{-r,0,2}},{{x,-2,-2},{x,2,-2},{x,0,2}}};
  if(i%2)std::reverse(tri.begin(),tri.end());TriangleCollisionMesh mesh;if(!mesh.build(tri))return 2;
  RigidContactBody a,b;if(i%4>=2)a.angularVelocity.x=.1;b.inverseMass=1;b.linearVelocity.x=-1;
  MeshImpactStepResult result;result.consumedSeconds=42;auto status=advanceMeshSphereImpact(mesh,a,b,r,1,0,0,result);
  if(status==MeshImpactStepStatus::UnresolvedContact)unresolved++;
  if(status!=MeshImpactStepStatus::UnresolvedContact || b.position.x!=0 || b.linearVelocity.x!=-1 || result.consumedSeconds!=42){
   if(failures<5)std::printf("failure i=%d r=%.17g x=%.17g status=%d\n",i,r,x,int(status));failures++;
  }
 }
 std::printf("seed=114932 cases=10000 unresolved=%d failures=%d\n",unresolved,failures);return failures?1:0;
}
