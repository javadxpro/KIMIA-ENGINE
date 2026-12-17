#define main differential_program_main
#include "differential.cpp"
#undef main
int main(){
 const std::vector<CollisionTriangle> triangles{{{0,-1,-1},{0,1,-1},{0,0,1}},{{.2,-1,-1},{.2,1,-1},{.2,0,1}}};
 TriangleCollisionMesh mesh;if(!mesh.build(triangles))return 2;int cases=0,failures=0,invalid=0;
 for(double off:{0.,1e6,1e12,1e17}) for(int axis=0;axis<3;axis++) for(int side:{-1,1}) for(int n=-20;n<=20;n++){
  TriangleMeshPose pose{{off,off,off},{}};Vec3 center{off,off,off};double a=off+side*.5;
  for(int k=0;k<std::abs(n);k++)a=std::nextafter(a,n<0?-std::numeric_limits<double>::infinity():std::numeric_limits<double>::infinity());
  if(axis==0)center.x=a;else if(axis==1)center.y=a;else center.z=a;
  MeshAabbHit actual,expected;actual.time=expected.time=42;actual.penetration=expected.penetration=77;
  auto s=mesh.deepestAabbContactAtPose(pose,center,{.5,.5,.5},actual),r=reference(triangles,pose,center,{.5,.5,.5},expected);
  if(s==MeshSweepStatus::Invalid)invalid++;
  if(s!=r||!equal(actual,expected)){if(failures<4)std::cout<<"failure offset="<<off<<" axis="<<axis<<" n="<<n<<"\n";failures++;}cases++;
 }
 std::cout<<"boundary cases="<<cases<<" invalid="<<invalid<<" differences="<<failures<<"\n";return failures?1:0;
}
