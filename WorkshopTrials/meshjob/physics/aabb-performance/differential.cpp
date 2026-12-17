#include <kimia/TriangleCollision.h>
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <limits>
#include <random>
using namespace kimia;
MeshSweepStatus reference(const std::vector<CollisionTriangle>& triangles,const TriangleMeshPose& pose,
                          const Vec3& center,const Vec3& half,MeshAabbHit& hit) {
 const auto q=pose.rotation;const f64 len=std::hypot(std::hypot(q.x,q.y),std::hypot(q.z,q.w));
 if(triangles.empty()||!isFinite(pose.position)||!isFinite(center)||!isFinite(half)||
    half.x<=0||half.y<=0||half.z<=0||!isFinite(q)||!std::isfinite(len)||len<1e-12)return MeshSweepStatus::Invalid;
 const Quat rotation{q.x/len,q.y/len,q.z/len,q.w/len};MeshAabbHit best;bool found=false;
 for(const auto& t:triangles){CollisionTriangle world{pose.position+rotation.rotate(t.a),pose.position+rotation.rotate(t.b),pose.position+rotation.rotate(t.c)};
  MeshAabbHit candidate;const auto s=sweepAabbTriangle(center,half,{},world,{},candidate);
  if(s==MeshSweepStatus::Invalid||s==MeshSweepStatus::Indeterminate)return s;
  if(s==MeshSweepStatus::Hit&&(!found||candidate.penetration>best.penetration)){best=candidate;found=true;}
 }
 if(!found)return MeshSweepStatus::Miss;hit=best;return MeshSweepStatus::Hit;
}
bool equal(const MeshAabbHit&a,const MeshAabbHit&b){return a.time==b.time&&a.penetration==b.penetration&&a.point.x==b.point.x&&a.point.y==b.point.y&&a.point.z==b.point.z&&a.normal.x==b.normal.x&&a.normal.y==b.normal.y&&a.normal.z==b.normal.z;}
int main(){std::mt19937_64 rng(772901);std::uniform_real_distribution<double> u(-2,2),angle(-3.14,3.14),size(.05,2);unsigned failures=0,hits=0,misses=0,invalid=0;
 for(int i=0;i<30000;++i){std::vector<CollisionTriangle> tris;
  for(int j=0;j<9;++j){Vec3 p{u(rng),u(rng),u(rng)},a{u(rng),u(rng),u(rng)},b{u(rng),u(rng),u(rng)};tris.push_back({p,p+a,p+b});}
  TriangleCollisionMesh mesh;if(!mesh.build(tris))return 2;TriangleMeshPose pose;pose.position={u(rng),u(rng),u(rng)};pose.rotation=Quat::fromAxisAngle({1,2,3},angle(rng));
  Vec3 center{u(rng),u(rng),u(rng)},half{size(rng),size(rng),size(rng)};
  if(i%7==0)center=pose.position+pose.rotation.rotate(tris[3].a);
  if(i%71==0){pose.position={1e17,1e17,1e17};center={1e17,1e17,1e17};}
  if(i%73==0){pose.position={1e308,0,0};center={-1e308,0,0};}
  if(i%97==0)half.x=0;
  if(i%101==0)pose.rotation={0,0,0,0};
  MeshAabbHit got,expected;got.time=expected.time=42;got.penetration=expected.penetration=77;got.point=expected.point={8,9,10};
  const auto a=mesh.deepestAabbContactAtPose(pose,center,half,got),b=reference(tris,pose,center,half,expected);
  if(a==MeshSweepStatus::Hit)hits++;else if(a==MeshSweepStatus::Miss)misses++;else if(a==MeshSweepStatus::Invalid)invalid++;
  if(a!=b||!equal(got,expected)){if(failures<10)std::cout<<"failure_case="<<i<<" got="<<int(a)<<" ref="<<int(b)<<"\n";failures++;}
 }
 std::cout<<"seed=772901 cases=30000 hit="<<hits<<" miss="<<misses<<" invalid="<<invalid<<" differences="<<failures<<"\n";return failures?1:0;
}
