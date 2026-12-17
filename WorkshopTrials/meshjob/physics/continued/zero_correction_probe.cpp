#include <kimia/MeshGroundSimulation.h>
#include <iostream>
int main(){kimia::TriangleCollisionMesh mesh; if(!mesh.build({{{-1,0,-1},{1,0,-1},{0,0,1}}}))return 2;kimia::RigidContactBody body;body.inverseMass=1;body.inverseInertia={1,1,1};kimia::MeshGroundSettings settings;settings.gravity={};settings.maxCorrection=0;settings.substeps=1;kimia::MeshGroundStepReport report;report.impactCount=99;auto status=kimia::advanceMeshGround(mesh,body,settings,1.0/120,report);std::cout<<"status="<<int(status)<<" impactCount="<<report.impactCount<<"\n";return 0;}
