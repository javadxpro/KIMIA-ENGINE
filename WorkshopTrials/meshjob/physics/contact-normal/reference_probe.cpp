#include <kimia/TriangleCollision.h>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <random>
int main() {
  kimia::TriangleCollisionMesh face, vertex;
  if (!face.build({{{-1,-1,0},{1,-1,0},{0,1,0}}}) ||
      !vertex.build({{{0,0,0},{1,0,0},{0,1,0}}})) return 2;
  std::mt19937_64 rng(12345);
  std::uniform_real_distribution<double> exponent(-250.0,-2.0);
  double maxError=0.0; int total=0, fail=0;
  for (int i=0; i<4000; ++i) {
    const double d=std::pow(10.0,exponent(rng));
    const double sign=i%2 ? 1.0 : -1.0;
    for (int which=0; which<2; ++which) {
      kimia::MeshSphereContact hit;
      const kimia::Vec3 center = which ? kimia::Vec3{-0.6*d,0,-0.8*d} : kimia::Vec3{0,0,sign*d};
      const kimia::Vec3 expected = which ? kimia::Vec3{-0.6,0,-0.8} : kimia::Vec3{0,0,sign};
      const auto status=(which ? vertex : face).closestSphereContactAtPose({},center,0.2,0,hit);
      const double error=std::hypot(hit.normal.x-expected.x,hit.normal.y-expected.y,hit.normal.z-expected.z);
      maxError=std::max(maxError,error);
      if (status != kimia::MeshSweepStatus::Hit || !std::isfinite(error) || error>1e-12 ||
          std::abs(hit.signedGap-(d-0.2))>1e-14) ++fail;
      ++total;
    }
  }
  std::cout<<"seed=12345 tests="<<total<<" failures="<<fail<<" max_normal_error="<<maxError<<"\n";
  return fail ? 1 : 0;
}
