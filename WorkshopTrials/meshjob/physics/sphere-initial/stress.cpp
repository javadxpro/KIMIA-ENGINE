#include <kimia/MeshBallSimulation.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
using namespace kimia;
struct Out {int advanced=0,invalid=0,unresolved=0,impacts=0; double minz=1e9,maxpen=0,z=0,v=0;};
Out run(bool gravity){TriangleCollisionMesh mesh; if(!mesh.build({{{-100,-100,0},{100,-100,0},{0,100,0}}}))return {};
 RigidContactBody a,b;b.position.z=2;b.linearVelocity.z=-1;b.inverseMass=1;MeshBallSettings settings;settings.gravity={0,0,gravity?-2.0:0.0};settings.restitution=1.;Out o;
 for(int i=0;i<1200;i++){MeshBallStepReport report;auto s=advanceMeshBall(mesh,a,b,.1,1./120.,settings,report);if(s==MeshBallStepStatus::Invalid){o.invalid++;break;}if(s==MeshBallStepStatus::Unresolved){o.unresolved++;break;}o.advanced++;o.impacts+=report.impacts;o.minz=std::min(o.minz,b.position.z);o.maxpen=std::max(o.maxpen,std::max(0.,.1-b.position.z));if(!isFinite(b.position)||!isFinite(b.linearVelocity)){o.invalid++;break;}}
 o.z=b.position.z;o.v=b.linearVelocity.z;return o;}
int main(){for(int g=0;g<2;g++){Out a=run(g),b=run(g);bool same=a.advanced==b.advanced&&a.invalid==b.invalid&&a.unresolved==b.unresolved&&a.impacts==b.impacts&&a.z==b.z&&a.v==b.v;std::printf("gravity=%d steps=%d twice=1 invalid=%d unresolved=%d impacts=%d minz=%.9g maxpenetration=%.9g final_z=%.9g final_v=%.9g deterministic=%d\n",g,a.advanced,a.invalid,a.unresolved,a.impacts,a.minz,a.maxpen,a.z,a.v,int(same));if(!same||a.invalid||a.unresolved||a.advanced!=1200||a.maxpen>1e-8)return 1;}}
