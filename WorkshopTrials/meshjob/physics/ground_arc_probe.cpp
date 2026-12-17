#include <kimia/MeshGroundSimulation.h>
#include <iostream>
int main(){
 kimia::TriangleCollisionMesh mesh;
 if(!mesh.build({{{0,-1,0},{-2,0,-0.1},{-2,0,0.1}}}))return 2;
 kimia::RigidContactBody body;body.position.y=1;body.angularVelocity.z=375;body.inverseMass=1;body.inverseInertia={1,1,1};
 kimia::MeshGroundSettings settings;settings.gravity={};settings.friction=0;settings.substeps=1;
 kimia::MeshGroundStepReport report; auto status=kimia::advanceMeshGround(mesh,body,settings,1.0/120.0,report);
 std::cout<<"status="<<int(status)<<" impacts="<<report.impactCount<<" angular_z="<<body.angularVelocity.z<<" max_penetration="<<report.maxPenetration<<" y="<<body.position.y<<"\n";
}
