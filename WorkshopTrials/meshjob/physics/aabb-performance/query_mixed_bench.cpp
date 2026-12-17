#include <kimia/TriangleCollision.h>
#include <chrono>
#include <iostream>
int main(){using namespace kimia;
 for(int scenario=0;scenario<3;++scenario){std::vector<CollisionTriangle> tris;tris.reserve(1000);
  for(int i=0;i<1000;++i){double x=scenario==0?3.:scenario==1?(i%2?3.:0.2):0.2;tris.push_back({{x,-1,-1},{x,1,-1},{x,0,1}});}
  TriangleCollisionMesh m;if(!m.build(tris))return 2;unsigned hits=0;double sum=0;
  auto start=std::chrono::steady_clock::now();for(int i=0;i<30;++i){MeshAabbHit h;auto s=m.deepestAabbContactAtPose({}, {.5,0,0},{.5,.5,.5},h);if(s==MeshSweepStatus::Hit){hits++;sum+=h.penetration;}else if(s!=MeshSweepStatus::Miss)return 3;}
  auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
  std::cout<<"scenario="<<(scenario==0?"separated":scenario==1?"half_contact":"all_contact")<<" triangles=1000 queries=30 hits="<<hits<<" depth_sum="<<sum<<" elapsed_ms="<<ms<<"\n";
 }
}
