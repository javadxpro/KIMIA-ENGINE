#include <kimia/MeshImpactStep.h>
#include <iomanip>
#include <iostream>
int main(){
 kimia::TriangleCollisionMesh mesh;
 if(!mesh.build({{{-1,-1,0},{1,-1,0},{0,1,0}}}))return 2;
 std::cout<<std::setprecision(17);
 for(double z : {-5e-13,0.0,5e-13}) for(double velocity : {-1.0,1.0}) {
  kimia::SphereTriangleHit hit;
  auto query=mesh.sweepSphereRotating({}, {0,0,1},0.01,{0,0,z},1e-13,{0,0,velocity*0.01},{},hit);
  kimia::RigidContactBody body,ball;body.inverseMass=1;body.inverseInertia={1,1,1};body.angularVelocity={0,0,1};
  ball.position={0,0,z};ball.inverseMass=1;ball.inverseInertia={1,1,1};ball.linearVelocity={0,0,velocity};
  kimia::MeshImpactStepResult result;result.consumedSeconds=42;
  auto step=kimia::advanceMeshSphereImpact(mesh,body,ball,1e-13,0.01,0.5,0,result);
  std::cout<<"z="<<z<<" v="<<velocity<<" query="<<int(query)<<" normal_z="<<hit.normal.z
           <<" step="<<int(step)<<" ball_v="<<ball.linearVelocity.z<<" mesh_v="<<body.linearVelocity.z
           <<" consumed="<<result.consumedSeconds<<"\n";
 }
}
