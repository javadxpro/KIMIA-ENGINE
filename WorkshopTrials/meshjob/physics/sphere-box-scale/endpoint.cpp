#include <kimia/BoxCollision.h>
#include <cstdio>
using namespace kimia;
int main(){double radius=.1, tolerance=1e-7; for(double multiplier:{1.00000025,1.0000005,1.00000075,1.000002}){double initial=2*tolerance,remaining=multiplier*tolerance;double x=1+radius+initial;double v=-(initial-remaining);SphereAabbHit h;h.time=42;auto s=sweepSphereAabb({x,0,0},radius,{v,0,0},{},{1,1,1},{},h);std::printf("factor=%.9g status=%d time=%.17g endpoint_gap=%.17g\n",multiplier,int(s),h.time,(x+v-1)-radius);}}
