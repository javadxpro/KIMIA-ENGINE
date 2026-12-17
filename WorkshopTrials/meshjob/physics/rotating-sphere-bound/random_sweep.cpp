#include <kimia/TriangleCollision.h>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>
using namespace kimia;
int main(){std::mt19937_64 rng(965284);std::uniform_real_distribution<double> u(-2,2),e(-4,-.2);
 for(int i=0;i<12000;i++){
  std::vector<CollisionTriangle> tris;for(int j=0;j<6;j++){Vec3 p{u(rng),u(rng),u(rng)},a{u(rng),u(rng),u(rng)},b{u(rng),u(rng),u(rng)};tris.push_back({p,p+a,p+b});}TriangleCollisionMesh mesh;if(!mesh.build(tris))return 2;
  TriangleMeshPose pose{{u(rng),u(rng),u(rng)},Quat::fromAxisAngle({1,2,3},u(rng))};Vec3 start{u(rng),u(rng),u(rng)},d{u(rng),u(rng),u(rng)},m{u(rng),u(rng),u(rng)};
  double angle=u(rng),radius=std::pow(10.,e(rng));SphereTriangleHit hit;hit.time=42;auto s=mesh.sweepSphereRotating(pose,{1,2,3},angle,start,radius,d,m,hit);
  std::printf("%d %d %.17g\n",i,int(s),hit.time);
 }
}
