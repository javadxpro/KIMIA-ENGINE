#include <kimia/TriangleCollision.h>
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <random>
int main(){using namespace kimia;std::mt19937_64 rng(994351);std::uniform_real_distribution<double> xs(0,.4);unsigned fail=0;double worst=0;
 for(int i=0;i<1200;++i){std::vector<CollisionTriangle> tris;double deepest=0;
  for(int j=0;j<12;j++){double x=xs(rng);deepest=std::max(deepest,x);tris.push_back({{x,-2,-2},{x,2,-2},{x,0,2}});}
  TriangleCollisionMesh mesh;if(!mesh.build(tris))return 2;MeshAabbHit hit;
  auto status=mesh.deepestAabbContactAtPose({}, {.5,0,0},{.5,.5,.5},hit);double err=std::abs(hit.penetration-deepest);worst=std::max(worst,err);
  if(status!=MeshSweepStatus::Hit||!std::isfinite(err)||err>1e-12||std::abs(hit.point.x-deepest)>1e-12)fail++;
 }
 std::cout<<std::setprecision(12)<<"seed=994351 scenes=1200 triangles_per_scene=12 failed="<<fail<<" max_abs_depth_error="<<worst<<"\n";return fail?1:0;
}
