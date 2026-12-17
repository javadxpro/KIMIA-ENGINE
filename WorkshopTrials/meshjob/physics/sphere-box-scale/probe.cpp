#include <kimia/BoxCollision.h>
#include <cstdio>
using namespace kimia;
int main(){for(double r:{1e-3,1e-8,1e-10}) {for(int mode=0;mode<3;mode++){SphereAabbHit h;h.time=42;Vec3 c{4*r,0,0},d{mode==1?-r:mode==2?-4*r:0,0,0};auto s=sweepSphereAabb(c,r,d,{}, {r,r,r},{},h);std::printf("r=%.2g mode=%d status=%d time=%.12g\n",r,mode,int(s),h.time);}}}
