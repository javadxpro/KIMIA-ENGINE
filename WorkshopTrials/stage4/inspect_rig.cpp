// Stage 4 isolated diagnostic: original and corrected candidate, KIMIA APIs.
#include <kimia/Animator.h>
#include <kimia/AssetPipeline.h>
#include <kimia/Renderer.h>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>
using namespace kimia;
int main(int argc,char**argv) {
 if(argc!=5)return 2;
 std::string model=argv[1],motion=argv[2],render=argv[3],label=argv[4],err;
 auto body=assets::loadFBXSkinned(model,err); if(!body){std::cerr<<err;return 1;}
 auto clip=assets::loadFBXSkinned(motion,err);if(!clip||clip->clips.empty()){std::cerr<<err;return 1;}
 auto& skin=body->skinned; auto& target=skin.skeleton;auto& src=clip->skinned.skeleton;
 if(!skin.isValid()){std::cerr<<"invalid skinned mesh\n";return 1;}
 size_t valid=0,zeros=0,invalid=0,one=0;
 double minweight=1e9,maxweight=-1e9;
 for(auto s:skin.skins){double sum=s.totalWeight();if(sum<1e-8)zeros++;else{valid++;if(std::abs(sum-1)>1e-6)invalid++;if(std::abs(sum-1)<1e-6 && s.weights[0]>.999999)one++;minweight=std::min(minweight,sum);maxweight=std::max(maxweight,sum);}}
 size_t matched=0,parentMismatch=0;double maxAngle=0,maxTranslation=0;
 for(const auto& b:target.bones){int j=src.findBone(b.name);if(j<0)continue;matched++;auto& a=src.bones[j];
   std::string p=b.parent<0?"ROOT":target.bones[b.parent].name;std::string q=a.parent<0?"ROOT":src.bones[a.parent].name;if(p!=q)parentMismatch++;
   auto x=b.restPose.rotation.normalized(),y=a.restPose.rotation.normalized();double dot=std::abs(x.x*y.x+x.y*y.y+x.z*y.z+x.w*y.w);maxAngle=std::max(maxAngle,2*std::acos(std::min(1.,dot))*180/3.141592653589793);
   maxTranslation=std::max(maxTranslation,(b.restPose.position-a.restPose.position).length());}
 std::cout<<"model="<<label<<" bones="<<target.boneCount()<<" valid_hierarchy="<<target.isValid()<<" src_bones="<<src.boneCount()<<" matched="<<matched<<" parent_mismatches="<<parentMismatch<<" max_rotation_deg="<<maxAngle<<" max_translation="<<maxTranslation<<"\n";
 std::cout<<"weights vertices="<<skin.skins.size()<<" weighted="<<valid<<" unweighted="<<zeros<<" nonunit="<<invalid<<" first_full="<<one<<" min="<<minweight<<" max="<<maxweight<<"\n";
 std::vector<Transform3D> rest;for(auto b:target.bones)rest.push_back(b.restPose);
 std::vector<Mat4> matrices;computeSkinMatrices(target,rest,matrices);MeshData restmesh;if(!skinMesh(skin,matrices,restmesh))return 1;
 double maxRestError=0; for(size_t i=0;i<restmesh.positions.size();i++)maxRestError=std::max(maxRestError,(restmesh.positions[i]-skin.bindMesh.positions[i]).length());
 Vec3 lo{1e20,1e20,1e20},hi{-1e20,-1e20,-1e20};for(auto v:skin.bindMesh.positions){lo.x=std::min(lo.x,v.x);lo.y=std::min(lo.y,v.y);lo.z=std::min(lo.z,v.z);hi.x=std::max(hi.x,v.x);hi.y=std::max(hi.y,v.y);hi.z=std::max(hi.z,v.z);}
 std::cout<<"bind_bounds_low="<<lo.x<<","<<lo.y<<","<<lo.z<<" high="<<hi.x<<","<<hi.y<<","<<hi.z<<" rest_skin_error="<<maxRestError<<"\n";
 Vec3 center{(lo.x+hi.x)/2,(lo.y+hi.y)/2,(lo.z+hi.z)/2};double size=std::max({hi.x-lo.x,hi.y-lo.y,hi.z-lo.z});
 Animator animator(&target);AnimatorClip ac{&src,&clip->clips[0],motion};if(!animator.playClip(ac,false))return 1;
 std::cout<<"clip="<<clip->clips[0].name<<" duration="<<clip->clips[0].duration<<" tracks="<<clip->clips[0].tracks.size()<<" retargetable="<<Animator::retargetable(src,target)<<"\n";
 MeshData prior;for(int step=0;step<5;step++){
  if(step)animator.update(.2);std::vector<Transform3D> pose;std::vector<Mat4> mat;MeshData mesh;
  if(!animator.samplePose(pose))return 1;computeSkinMatrices(target,pose,mat);if(!skinMesh(skin,mat,mesh))return 1;
  double delta=0;for(size_t i=0;i<mesh.positions.size();i++){Vec3 v=mesh.positions[i];if(!isFinite(v))return 1;delta=std::max(delta,(v-skin.bindMesh.positions[i]).length());}
  std::cout<<"sample_t="<<animator.currentTime()<<" max_delta_from_bind="<<delta<<"\n";
  RenderScene scene;scene.cameraPosition={center.x,center.y,center.z+size*2.6};scene.view=Mat4::lookAt(scene.cameraPosition,center,{0,1,0});scene.projection=Mat4::perspective(.75,1,.01,1000);scene.ambient=.5;
  RenderObject ob;ob.mesh=&mesh;ob.color={.25,.5,.8};scene.objects.push_back(ob);Image image;
  if(!renderSoftware(scene,256,256,{.03,.04,.05},image)||!image.writePNG(render+"/"+label+"_"+std::to_string(step)+".png"))return 1;
 }
 return 0;
}
