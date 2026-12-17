// Experimental only: stage-4 box character + existing walk, NOT Blender export.
#include <kimia/Animator.h>
#include <kimia/AssetPipeline.h>
#include <kimia/Renderer.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <vector>
int main(int argc,char**argv){
 if(argc!=4)return 2;std::string err;
 auto body=kimia::assets::loadFBXSkinned(argv[1],err);if(!body||!body->skinned.isValid()){std::cerr<<err;return 1;}
 auto walk=kimia::assets::loadFBXSkinned(argv[2],err);if(!walk||walk->clips.empty()){std::cerr<<err;return 1;}
 auto& skin=body->skinned;kimia::Vec3 lo{1e10,1e10,1e10},hi{-1e10,-1e10,-1e10};
 for(auto p:skin.bindMesh.positions){lo.x=std::min(lo.x,p.x);lo.y=std::min(lo.y,p.y);lo.z=std::min(lo.z,p.z);hi.x=std::max(hi.x,p.x);hi.y=std::max(hi.y,p.y);hi.z=std::max(hi.z,p.z);}
 kimia::Vec3 center{(lo.x+hi.x)/2,(lo.y+hi.y)/2,(lo.z+hi.z)/2};double size=std::max({hi.x-lo.x,hi.y-lo.y,hi.z-lo.z});
 auto& clip=walk->clips[0]; if(clip.duration<=0)return 1;
 // Sample one loop without duplicating the end frame; non-looping Animator
 // stops at duration and intentionally has no sampleable state thereafter.
 double maxDelta=0;unsigned frames=30;
 for(unsigned i=0;i<frames;i++){
  kimia::Animator anim(&skin.skeleton);kimia::AnimatorClip entry{&walk->skinned.skeleton,&clip,argv[2]};
  if(!anim.playClip(entry,false))return 1;double time=clip.duration*i/frames;anim.update(time);
  std::vector<kimia::Transform3D> pose;std::vector<kimia::Mat4> mats;kimia::MeshData mesh;
  if(!anim.samplePose(pose))return 1;kimia::computeSkinMatrices(skin.skeleton,pose,mats);if(!kimia::skinMesh(skin,mats,mesh))return 1;
  for(size_t v=0;v<mesh.positions.size();v++){if(!kimia::isFinite(mesh.positions[v]))return 1;maxDelta=std::max(maxDelta,(mesh.positions[v]-skin.bindMesh.positions[v]).length());}
  kimia::RenderScene scene;scene.cameraPosition={center.x+size*.45,center.y+size*.12,center.z+size*2.9};scene.view=kimia::Mat4::lookAt(scene.cameraPosition,center,{0,1,0});scene.projection=kimia::Mat4::perspective(.65,1,.01,100);scene.ambient=.45;
  kimia::RenderObject obj;obj.mesh=&mesh;obj.color={.25,.5,.8};scene.objects.push_back(obj);kimia::Image image;
  char path[4096];std::snprintf(path,sizeof(path),"%s/frame_%03u.png",argv[3],i);
  if(!kimia::renderSoftware(scene,320,320,{.03,.04,.05},image)||!image.writePNG(path))return 1;
 }
 std::cout<<"source_existing="<<argv[2]<<" animation="<<clip.name<<" duration="<<clip.duration<<" samples="<<frames<<" max_displacement="<<maxDelta<<"\n";
}
