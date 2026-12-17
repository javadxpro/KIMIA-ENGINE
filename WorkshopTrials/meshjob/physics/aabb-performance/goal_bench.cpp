#include <kimia/TriangleCollision.h>
#include <chrono>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
int main(){using namespace kimia;std::ifstream f("assets/street/props/goal_small.obj");if(!f)return 2;std::vector<Vec3> verts;std::vector<u32> indices;std::string line;
 while(std::getline(f,line)){std::istringstream is(line);std::string type;is>>type;if(type=="v"){Vec3 v;if(!(is>>v.x>>v.y>>v.z))return 3;verts.push_back(v);}else if(type=="f"){std::vector<u32> face;std::string token;while(is>>token){const auto slash=token.find('/');const auto index=std::stoul(token.substr(0,slash));if(index==0||index>verts.size())return 4;face.push_back(static_cast<u32>(index-1));}if(face.size()<3)return 4;for(usize k=1;k+1<face.size();++k){indices.push_back(face[0]);indices.push_back(face[k]);indices.push_back(face[k+1]);}}}
 TriangleCollisionMesh mesh;if(!mesh.buildIndexed(verts,indices))return 5;
 for(int kind=0;kind<2;++kind){const Vec3 center=kind?Vec3{.8,.5,0}:Vec3{10,10,0};unsigned hits=0;double sum=0;auto start=std::chrono::steady_clock::now();
  for(int i=0;i<2000;++i){MeshAabbHit h;auto status=mesh.deepestAabbContactAtPose({},center,{.1,.1,.1},h);if(status==MeshSweepStatus::Hit){++hits;sum+=h.penetration;}else if(status!=MeshSweepStatus::Miss)return 6;}
  const auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
  std::cout<<"asset=goal_small scenario="<<(kind?"post_overlap":"distant")<<" vertices="<<verts.size()<<" triangles="<<indices.size()/3<<" queries=2000 hits="<<hits<<" depth_sum="<<sum<<" elapsed_ms="<<ms<<"\n";
 }
}
