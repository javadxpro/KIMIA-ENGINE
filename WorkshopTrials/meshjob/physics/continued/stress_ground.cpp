// Deterministic multi-step smoke tests of the experimental mesh/plane solver.
#include <kimia/MeshGroundSimulation.h>
#include <chrono>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>
struct Outcome { kimia::RigidContactBody body; unsigned steps=0, impacts=0, unresolved=0, invalid=0; double penetration=0; };
static Outcome run(const kimia::TriangleCollisionMesh& mesh, kimia::RigidContactBody body, kimia::MeshGroundSettings settings, unsigned steps) {
 Outcome r; r.body=body;
 for(unsigned i=0;i<steps;i++) {
  const auto before=r.body; kimia::MeshGroundStepReport report; report.impactCount=333;
  auto status=kimia::advanceMeshGround(mesh,r.body,settings,1.0/120.0,report);
  if(status!=kimia::MeshGroundStepStatus::Advanced) {
   if(status==kimia::MeshGroundStepStatus::Unresolved)r.unresolved++;else r.invalid++;
   if((before.position-r.body.position).length()!=0 || (before.linearVelocity-r.body.linearVelocity).length()!=0 ||
      (before.angularVelocity-r.body.angularVelocity).length()!=0 || before.orientation.x!=r.body.orientation.x ||
      before.orientation.y!=r.body.orientation.y || before.orientation.z!=r.body.orientation.z ||
      before.orientation.w!=r.body.orientation.w || report.impactCount!=333) r.invalid++;
   break;
  }
  ++r.steps;r.impacts+=report.impactCount;r.penetration=std::max(r.penetration,report.maxPenetration);
  if(!kimia::isFinite(r.body.position)||!kimia::isFinite(r.body.linearVelocity)||!kimia::isFinite(r.body.angularVelocity)||!kimia::isFinite(r.body.orientation)){++r.invalid;break;}
 }
 return r;
}
int main(){
 using namespace kimia;
 TriangleCollisionMesh plate,blade;
 if(!plate.build({{{-1,0,-0.5},{1,0,-0.5},{1,0,0.5}},{{-1,0,-0.5},{1,0,0.5},{-1,0,0.5}}})||
    !blade.build({{{0,-1,0},{-2,0,-0.1},{-2,0,0.1}}}))return 2;
 MeshGroundSettings base;RigidContactBody fall;fall.position.y=2;fall.inverseMass=1;fall.inverseInertia={1,1,1};
 RigidContactBody tilt=fall;tilt.orientation=Quat::fromAxisAngle({0,0,1},0.4);tilt.angularVelocity={0,0,2};
 RigidContactBody spin;spin.position.y=1;spin.angularVelocity.z=375;spin.inverseMass=1;spin.inverseInertia={1,1,1};
 MeshGroundSettings spinSettings;spinSettings.gravity={};spinSettings.friction=0;spinSettings.substeps=1;
 const auto begin=std::chrono::steady_clock::now(); bool all=true;
 for(int i=0;i<3;i++){
  auto &mesh=i==2?blade:plate;auto b=i==0?fall:(i==1?tilt:spin);auto s=i==2?spinSettings:base;
  Outcome a=run(mesh,b,s,1200), repeat=run(mesh,b,s,1200);
  bool deterministic=a.steps==repeat.steps && a.impacts==repeat.impacts && a.unresolved==repeat.unresolved &&
    a.invalid==repeat.invalid && a.penetration==repeat.penetration &&
    (a.body.position-repeat.body.position).length()==0 && (a.body.linearVelocity-repeat.body.linearVelocity).length()==0 &&
    (a.body.angularVelocity-repeat.body.angularVelocity).length()==0 && a.body.orientation.x==repeat.body.orientation.x &&
    a.body.orientation.y==repeat.body.orientation.y && a.body.orientation.z==repeat.body.orientation.z && a.body.orientation.w==repeat.body.orientation.w;
  std::cout<<"scenario="<<(i==0?"flat_fall":(i==1?"tilted_fall":"initial_touch_fast_spin"))<<" steps="<<a.steps<<" impacts="<<a.impacts<<" unresolved="<<a.unresolved<<" invalid="<<a.invalid<<" max_penetration="<<a.penetration<<" deterministic="<<deterministic<<"\n";
  all=all&&deterministic&&a.invalid==0;
 }
 std::cout<<"elapsed_ms="<<std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-begin).count()<<" (two runs per scenario)\n";
 return all?0:1;
}
