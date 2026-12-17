#include <kimia/MeshBallGroundSimulation.h>
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
struct Out { kimia::Vec3 pos{},vel{}; unsigned advanced=0,unresolved=0,invalid=0,violations=0;double maxDepth=0; };
Out run(const kimia::TriangleCollisionMesh& mesh,double overlap){
 kimia::RigidContactBody m,b;m.position={5,2,0};m.inverseMass=1;m.inverseInertia={1,1,1};
 b.position={0,2,0};b.inverseMass=1;b.inverseInertia={1,1,1};
 kimia::MeshBallGroundSettings s;s.ground.gravity={};s.ground.substeps=1;s.supportPasses=4;
 s.obstacles.push_back({{-.6+overlap,2,0},{.5,.5,.5},0,0,true});s.obstacles.push_back({{.6-overlap,2,0},{.5,.5,.5},0,0,true});
 Out out;for(int i=0;i<1200;i++){kimia::MeshBallGroundReport r;auto status=kimia::advanceMeshBallGround(mesh,m,b,.1,1./120,s,r);
  if(status!=kimia::MeshBallGroundStatus::Advanced){status==kimia::MeshBallGroundStatus::Invalid?++out.invalid:++out.unresolved;break;}
  ++out.advanced;double depth=std::max(overlap-b.position.x,overlap+b.position.x);out.maxDepth=std::max(out.maxDepth,depth);
  if(depth>.000100001||!kimia::isFinite(b.position)||!kimia::isFinite(b.linearVelocity))++out.violations;
 }
 out.pos=b.position;out.vel=b.linearVelocity;return out;
}
int main(){kimia::TriangleCollisionMesh mesh;if(!mesh.build({{{0,-.5,-.5},{0,.5,-.5},{0,0,.5}}}))return 2;bool pass=true;
 for(double overlap : {0.,.00002}){auto a=run(mesh,overlap),b=run(mesh,overlap);
  const bool same=a.advanced==b.advanced&&a.invalid==b.invalid&&a.unresolved==b.unresolved&&a.violations==b.violations&&a.maxDepth==b.maxDepth&&a.pos.x==b.pos.x&&a.pos.y==b.pos.y&&a.pos.z==b.pos.z&&a.vel.x==b.vel.x&&a.vel.y==b.vel.y&&a.vel.z==b.vel.z;
  std::cout<<std::setprecision(12)<<"overlap="<<overlap<<" steps="<<a.advanced<<" invalid="<<a.invalid<<" unresolved="<<a.unresolved<<" violations="<<a.violations<<" max_depth="<<a.maxDepth<<" deterministic="<<same<<"\n";
  pass=pass&&same&&a.advanced==1200&&a.invalid==0&&a.unresolved==0&&a.violations==0;
 }return pass?0:1;
}
