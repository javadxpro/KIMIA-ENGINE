#include <kimia/MeshBallGroundSimulation.h>
#include <cmath>
#include <iomanip>
#include <iostream>
int main(){
 kimia::TriangleCollisionMesh mesh;
 if(!mesh.build({{{0,-.5,-.5},{0,.5,-.5},{0,0,.5}}}))return 2;
 std::cout<<std::setprecision(12);
 for(int scenario=0;scenario<4;++scenario) {
  kimia::RigidContactBody body,ball; body.position={5,2,0};body.inverseMass=1;body.inverseInertia={1,1,1};
  ball.position={0,2,0};ball.inverseMass=1;ball.inverseInertia={1,1,1};
  kimia::MeshBallGroundSettings s;s.ground.gravity={};s.ground.substeps=1;s.ballRestitution=0;s.ballFriction=0;
  if(scenario<3){const double overlap=scenario==0?0:scenario==1?0.00005:0.001;
   s.obstacles.push_back({{-.6+overlap,2,0},{.5,.5,.5},0,0,true});
   s.obstacles.push_back({{ .6-overlap,2,0},{.5,.5,.5},0,0,true});
  } else {
   ball.position.x=.100001; ball.linearVelocity.x=120;
   s.obstacles.push_back({{-.5,2,0},{.5,.5,.5},0,0,true});
   s.obstacles.push_back({{1,2,0},{.2,.5,.5},0,0,true});
  }
  kimia::MeshBallGroundReport r;r.meshSupports=42;
  auto st=kimia::advanceMeshBallGround(mesh,body,ball,.1,1.0/120,s,r);
  std::cout<<"case="<<(scenario==0?"touching":scenario==1?"shallow_pinch":scenario==2?"deep_pinch":"leave_and_hit")
    <<" status="<<int(st)<<" x="<<ball.position.x<<" vx="<<ball.linearVelocity.x
    <<" impacts="<<r.ballObstacleImpacts<<" maxPen="<<r.maxPenetration<<" report="<<r.meshSupports<<"\n";
 }
}
