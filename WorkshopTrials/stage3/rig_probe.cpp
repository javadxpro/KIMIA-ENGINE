// Isolated trial: generated skinned FBX, procedural in-memory KIMIA clip,
// plus optional retarget from an existing project clip. No final assets.
#include <kimia/Animator.h>
#include <kimia/AssetPipeline.h>
#include <kimia/Renderer.h>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <vector>

int main(int argc,char**argv) {
  if(argc!=3) return 2;
  std::string root=argv[1], out=argv[2], error;
  auto body=kimia::assets::loadFBXSkinned(root+"/generated_character.fbx",error);
  if(!body || !body->hasSkeleton() || !body->skinned.isValid()) { std::cerr<<"body failed: "<<error<<"\n"; return 1; }
  auto walk=kimia::assets::loadFBXSkinned(root+"/walk_existing.fbx",error);
  if(!walk || !walk->hasAnimation()) { std::cerr<<"walk failed: "<<error<<"\n"; return 1; }
  auto& skeleton=body->skinned.skeleton;
  const auto arm=skeleton.findBone("mixamorig6:LeftArm");
  if(arm<0) return 1;
  kimia::AnimationClip clip; clip.name="trial_arm_wave_in_memory"; clip.duration=1; clip.loop=false;
  kimia::BoneTrack track; track.bone=arm;
  auto rest=skeleton.bones[static_cast<size_t>(arm)].restPose, raised=rest;
  raised.rotation=rest.rotation*kimia::Quat::fromAxisAngle({0,0,1},0.7);
  track.keys={{0,rest},{.5,raised},{1,rest}}; clip.tracks.push_back(track);
  kimia::Animator animator(&skeleton);
  kimia::AnimatorClip source{&skeleton,&clip,"procedural in memory"};
  if(!animator.playClip(source,false)) return 1;
  std::vector<kimia::MeshData> poses;
  for(int i=0;i<2;i++) {
    if(i) animator.update(.5);
    std::vector<kimia::Transform3D> locals; std::vector<kimia::Mat4> matrices; kimia::MeshData posed;
    if(!animator.samplePose(locals)) return 1;
    kimia::computeSkinMatrices(skeleton,locals,matrices);
    if(!kimia::skinMesh(body->skinned,matrices,posed)) return 1;
    poses.push_back(posed);
  }
  double displacement=0;
  for(size_t i=0;i<poses[0].positions.size();i++) {
    const auto p=poses[1].positions[i]-poses[0].positions[i];
    if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z)) return 1;
    displacement=std::max(displacement,p.length());
  }
  std::cout<<"generated body vertices="<<poses[0].vertexCount()<<" triangles="<<poses[0].triangleCount()
           <<" bones="<<skeleton.boneCount()<<" procedural clip tracks="<<clip.tracks.size()
           <<" displacement_raw_max="<<displacement<<"\n";
  if(displacement<1e-6) return 1;
  const auto& pts=poses[0].positions;
  kimia::Vec3 lo{1e20,1e20,1e20}, hi{-1e20,-1e20,-1e20};
  for(auto p:pts){lo.x=std::min(lo.x,p.x);lo.y=std::min(lo.y,p.y);lo.z=std::min(lo.z,p.z);hi.x=std::max(hi.x,p.x);hi.y=std::max(hi.y,p.y);hi.z=std::max(hi.z,p.z);}
  kimia::Vec3 center{(lo.x+hi.x)/2,(lo.y+hi.y)/2,(lo.z+hi.z)/2};
  double span=std::max({hi.x-lo.x,hi.y-lo.y,hi.z-lo.z});
  std::cout<<"raw_rest_bounds ("<<lo.x<<","<<lo.y<<","<<lo.z<<")..("<<hi.x<<","<<hi.y<<","<<hi.z<<")\n";
  for(int i=0;i<2;i++) {
    kimia::RenderScene scene; scene.cameraPosition={center.x,center.y,center.z+span*2.6};
    scene.view=kimia::Mat4::lookAt(scene.cameraPosition,center,{0,1,0});
    scene.projection=kimia::Mat4::perspective(.75,1,.1,2000); scene.ambient=.45;
    kimia::RenderObject obj; obj.mesh=&poses[i]; obj.color={.25,.5,.8}; scene.objects.push_back(obj);
    kimia::Image image;
    if(!kimia::renderSoftware(scene,256,256,{.03,.04,.05},image)||!image.writePNG(out+"/rig_wave_"+std::to_string(i)+".png")) return 1;
  }
  std::cout<<"existing walk clips="<<walk->clips.size()<<" bones="<<walk->skinned.skeleton.boneCount()
           <<" retargetable="<<kimia::Animator::retargetable(walk->skinned.skeleton,skeleton)<<"\n";
  kimia::Animator retarget(&skeleton);
  kimia::AnimatorClip w{&walk->skinned.skeleton,&walk->clips[0],"existing walk"};
  if(!retarget.playClip(w,false)) return 1;
  retarget.update(.1); std::vector<kimia::Transform3D> local;
  if(!retarget.samplePose(local)) return 1;
  std::vector<kimia::Mat4> mats; kimia::MeshData sample;
  kimia::computeSkinMatrices(skeleton,local,mats);
  if(!kimia::skinMesh(body->skinned,mats,sample)) return 1;
  double walk_max=0;
  for(size_t i=0;i<sample.positions.size();i++) {
    auto p=sample.positions[i]-poses[0].positions[i];
    if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z)) return 1;
    walk_max=std::max(walk_max,p.length());
  }
  std::cout<<"existing walk sample at 0.1s finite=true displacement_from_rest_raw_max="<<walk_max<<"\n";
}
