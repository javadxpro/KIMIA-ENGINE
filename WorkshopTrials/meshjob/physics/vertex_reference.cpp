// Deterministic analytical vertex checks for an orthogonal vertical path.
#include <kimia/TriangleCollision.h>
#include <cmath>
#include <cstdint>
#include <iostream>
int main() {
  kimia::TriangleCollisionMesh mesh;
  if (!mesh.build({{{0,0,0},{1,0,0},{0,1,0}}})) return 2;
  uint64_t seed=0x123456789abcdefULL;
  auto next=[&](){seed=seed*6364136223846793005ULL+1442695040888963407ULL; return double(seed >> 11)*(1.0/9007199254740992.0);};
  int tests=0, wrong=0; double max_t_error=0;
  for (double r : {1e-15, 1e-12, 1e-11, 1e-8, 1e-4, 0.1}) {
    for (int i=0; i<1000; ++i) {
      const double theta=next()*1.5707963267948966;
      // Stay well away from tangency; near-grazing is a separate problem.
      const bool expected=i%2==0;
      const double radial=expected ? 0.1+0.75*next() : 1.15+0.25*next();
      const double x=-radial*r*std::cos(theta), y=-radial*r*std::sin(theta);
      const double h=20*r;
      kimia::SphereTriangleHit hit{7.0,{8,9,10},{1,0,0}};
      const bool actual=mesh.sweepSphere({x,y,h},r,{0,0,-2*h},{},hit);
      tests++;
      if (actual!=expected) { if(wrong<10)std::cerr<<"mismatch r="<<r<<" radial="<<radial<<" expected="<<expected<<" got="<<actual<<"\n"; wrong++; continue; }
      if (actual) {
        const double want=(20.0-std::sqrt(1.0-radial*radial))/40.0;
        double diff=std::abs(hit.time-want); max_t_error=std::max(max_t_error,diff);
        if(diff>1e-8){if(wrong<10)std::cerr<<"time r="<<r<<" error="<<diff<<"\n";wrong++;}
      } else if(hit.time!=7.0 || hit.point.x!=8.0) wrong++;
    }
  }
  std::cout<<"cases="<<tests<<" failures="<<wrong<<" max_t_error="<<max_t_error<<"\n";
  return wrong ? 1 : 0;
}
