// Deterministic multistep checks of limited experimental combined solver.
#include <kimia/MeshBallGroundSimulation.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
struct Result {kimia::RigidContactBody mesh,ball;kimia::MeshDynamicBox box;unsigned steps=0,unresolved=0,invalid=0,invariant=0,impacts=0;double maxPen=0;};
static bool same(const kimia::RigidContactBody&a,const kimia::RigidContactBody&b){
 return (a.position-b.position).length()==0 && (a.linearVelocity-b.linearVelocity).length()==0 &&
 (a.angularVelocity-b.angularVelocity).length()==0 && a.orientation.x==b.orientation.x && a.orientation.y==b.orientation.y &&
 a.orientation.z==b.orientation.z && a.orientation.w==b.orientation.w && a.inverseMass==b.inverseMass && (a.inverseInertia-b.inverseInertia).length()==0;
}
static Result run(const kimia::TriangleCollisionMesh& mesh,int scenario){
 using namespace kimia; Result out;out.mesh.inverseMass=1;out.mesh.inverseInertia={1,1,1};out.ball.inverseMass=1;out.ball.inverseInertia={1,1,1};
 MeshBallGroundSettings cfg;cfg.ground.restitution=0;cfg.meshBallRestitution=0;cfg.ballRestitution=0;
 if(scenario==0){out.mesh.position={0,.5,0};out.ball.position={0,1.5,0};}
 if(scenario==1){out.mesh.position={0,1,0};out.ball.position={-2,1,0};out.ball.linearVelocity={4,0,0};}
 if(scenario==2){out.mesh.position={10,10,0};out.ball.position={0,1.6,0};out.box.body.position={0,.5,0};out.box.body.inverseMass=1;out.box.body.inverseInertia={};}
 for(unsigned i=0;i<1200;i++){
  auto m=out.mesh,b=out.ball; auto box=out.box; MeshBallGroundReport report;report.meshSupports=717;report.maxPenetration=88;
  auto status=advanceMeshBallGround(mesh,out.mesh,out.ball,.1,1.0/120,cfg,report,scenario==2?&out.box:nullptr);
  if(status!=MeshBallGroundStatus::Advanced){
   if(status==MeshBallGroundStatus::Unresolved)out.unresolved++;else out.invalid++;
   if(!same(m,out.mesh)||!same(b,out.ball)||(scenario==2&&!same(box.body,out.box.body))||report.meshSupports!=717||report.maxPenetration!=88)out.invariant++;
   break;
  }
  out.steps++;out.impacts+=report.meshBallImpacts+report.ballGroundImpacts+report.meshGroundImpacts+report.meshDynamicBoxImpacts+report.ballDynamicBoxImpacts+report.dynamicBoxGroundImpacts;
  out.maxPen=std::max(out.maxPen,report.maxPenetration);
  if(!isFinite(out.mesh.position)||!isFinite(out.ball.position)||out.ball.position.y-.1 < -0.000101)out.invariant++;
  MeshPlaneHit h;auto ground=mesh.sweepPlaneAtPoseChecked({out.mesh.position,out.mesh.orientation},{0,1,0},0,{},h);
  if(ground==MeshSweepStatus::Invalid||(ground==MeshSweepStatus::Hit&&h.initialDistance < -0.000101))out.invariant++;
  if(scenario==2&&out.box.body.position.y-out.box.halfExtents.y < -0.000101)out.invariant++;
 }
 return out;
}
int main(){using namespace kimia;TriangleCollisionMesh plate,wall;
 if(!plate.build({{{-1,0,-1},{1,0,-1},{1,0,1}},{{-1,0,-1},{1,0,1},{-1,0,1}}})||!wall.build({{{0,-.5,-1},{0,.5,-1},{0,.5,1}},{{0,-.5,-1},{0,.5,1},{0,-.5,1}}}))return 2;
 auto start=std::chrono::steady_clock::now();bool pass=true;
 for(int s=0;s<3;s++){auto& mesh=s==1?wall:plate;auto a=run(mesh,s),b=run(mesh,s);bool deterministic=a.steps==b.steps&&a.invalid==b.invalid&&a.unresolved==b.unresolved&&a.invariant==b.invariant&&a.impacts==b.impacts&&a.maxPen==b.maxPen&&same(a.mesh,b.mesh)&&same(a.ball,b.ball)&&(s!=2||same(a.box.body,b.box.body));
 std::cout<<"scenario="<<(s==0?"ball_over_plate":s==1?"ball_hits_wall":"ball_over_dynamic_box")<<" steps="<<a.steps<<" unresolved="<<a.unresolved<<" invalid="<<a.invalid<<" invariant_violations="<<a.invariant<<" impacts="<<a.impacts<<" maxPen="<<a.maxPen<<" deterministic="<<deterministic<<"\n";
 pass=pass&&deterministic&&a.invalid==0&&a.invariant==0;}
 std::cout<<"elapsed_ms="<<std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start).count()<<" (two runs per scenario)\n";return pass?0:1;}
