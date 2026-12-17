#include <kimia/MeshImpactStep.h>
#include <iostream>
#include <algorithm>
int main(){kimia::TriangleCollisionMesh mesh; if(!mesh.build({{{-1,-1,0},{1,-1,0},{0,1,0}}})) return 2; for(double r : {0.1,1e-7,1e-11}) for(double f : {0.5,2.0}) {kimia::RigidContactBody a,b; a.inverseMass=1; a.inverseInertia={1,1,1}; b.inverseMass=1; b.inverseInertia={1,1,1}; double slop=std::min(1e-7, r*1e-6); b.position={0,0,r-f*slop};b.linearVelocity={0,0,-1};kimia::MeshImpactStepResult out; auto s=kimia::advanceMeshSphereImpact(mesh,a,b,r,1.0/120,0.5,0,out); std::cout<<"radius="<<r<<" slop="<<slop<<" fraction="<<f<<" status="<<int(s)<<"\n"; if(int(s)!=(f<1?4:2)) return 1;}}
