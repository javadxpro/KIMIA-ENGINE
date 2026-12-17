#include <kimia/TriangleCollision.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <random>
#include <vector>
using namespace kimia;
int main(){std::mt19937_64 rng(771521);std::uniform_real_distribution<double> u(-2,2),e(-6,-.5);int bad=0,hits=0,misses=0,ind=0;
 for(int k=0;k<1500;k++){
  std::vector<CollisionTriangle> tris;for(int j=0;j<9;j++){Vec3 p{u(rng),u(rng),u(rng)},a{u(rng),u(rng),u(rng)},b{u(rng),u(rng),u(rng)};tris.push_back({p,p+a,p+b});}
  TriangleCollisionMesh all;if(!all.build(tris))return 2;
  TriangleMeshPose pose{{u(rng),u(rng),u(rng)},Quat::fromAxisAngle({1,2,3},u(rng))};Vec3 axis{1,2,3},start{u(rng),u(rng),u(rng)},delta{u(rng),u(rng),u(rng)},motion{u(rng),u(rng),u(rng)};double angle=u(rng),radius=std::pow(10.,e(rng));
  SphereTriangleHit expected,got;double best=std::numeric_limits<double>::infinity();bool uncertain=false;int found=0;
  // One-triangle BVHs provide an exhaustive reference without the combined BVH.
  // Any individual Indeterminate makes the combined result allowed to be
  // Indeterminate, but not a Miss; Hit is compared when none are uncertain.
  for(auto tri:tris){TriangleCollisionMesh one;if(!one.build({tri}))return 2;SphereTriangleHit h;auto s=one.sweepSphereRotating(pose,axis,angle,start,radius,delta,motion,h);
   if(s==MeshSweepStatus::Invalid)return 3;if(s==MeshSweepStatus::Indeterminate)uncertain=true;
   if(s==MeshSweepStatus::Hit&&h.time<best){best=h.time;expected=h;found++;}}
  got.time=42;auto status=all.sweepSphereRotating(pose,axis,angle,start,radius,delta,motion,got);
  if(status==MeshSweepStatus::Hit)hits++;else if(status==MeshSweepStatus::Miss)misses++;else if(status==MeshSweepStatus::Indeterminate)ind++;else return 4;
  bool fail=(status==MeshSweepStatus::Miss && (found||uncertain)) || (status==MeshSweepStatus::Hit && (!found || std::abs(got.time-best)>1e-12)) || (!uncertain && found && status!=MeshSweepStatus::Hit) || (status!=MeshSweepStatus::Hit && got.time!=42);
  if(fail){if(bad<5)std::printf("failure %d status=%d found=%d uncertain=%d best=%.9g actual=%.9g\n",k,int(status),found,int(uncertain),best,got.time);bad++;}
 }
 std::printf("seed=771521 scenes=1500 triangles=9 hit=%d miss=%d indeterminate=%d differences=%d\n",hits,misses,ind,bad);return bad?1:0;}
