#include <kimia/MeshImpactStep.h>
#include <iostream>
int main(){kimia::TriangleCollisionMesh mesh;if(!mesh.build({{{-1,-1,0},{1,-1,0},{0,1,0}}}))return 2;
 for(double r : {0.1,1e-6,1e-7,1e-8,1e-11}) {kimia::RigidContactBody m,b;m.inverseMass=1;m.inverseInertia={1,1,1};b.inverseMass=1;b.inverseInertia={1,1,1};b.position={0,0,r*.1};b.linearVelocity={0,0,-1};kimia::MeshImpactStepResult result;result.consumedSeconds=42;
 auto status=kimia::advanceMeshSphereImpact(mesh,m,b,r,1.0/120,0.5,0,result);
 std::cout<<"radius="<<r<<" initial_depth="<<.9*r<<" status="<<int(status)<<" sphere_velocity_z="<<b.linearVelocity.z<<" consumed="<<result.consumedSeconds<<"\n";
 }
}
