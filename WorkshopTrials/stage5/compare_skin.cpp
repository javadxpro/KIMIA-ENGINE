// Compare KIMIA imported rest skinning with independent ufbx cluster reference.
#include <kimia/AssetPipeline.h>
#include <kimia/Skeleton.h>
#include <ufbx.h>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

int main(int argc,char**argv){
 if(argc!=2)return 2;std::string error;auto body=kimia::assets::loadFBXSkinned(argv[1],error);
 if(!body || !body->skinned.isValid()){std::cerr<<"KIMIA failed: "<<error<<"\n";return 1;}
 std::vector<kimia::Transform3D> pose;for(auto b:body->skinned.skeleton.bones)pose.push_back(b.restPose);
 std::vector<kimia::Mat4> mats;kimia::computeSkinMatrices(body->skinned.skeleton,pose,mats);kimia::MeshData out;
 if(!kimia::skinMesh(body->skinned,mats,out))return 1;
 ufbx_load_opts opt{};opt.target_axes=ufbx_axes_right_handed_y_up;opt.target_unit_meters=1;opt.space_conversion=UFBX_SPACE_CONVERSION_MODIFY_GEOMETRY;opt.generate_missing_normals=true;
 ufbx_error e{};auto* scene=ufbx_load_file(argv[1],&opt,&e);if(!scene)return 1;
 size_t index=0,weighted=0,multi=0;double maximum=0,sum=0;
 for(size_t i=0;i<scene->meshes.count;i++){
  auto* mesh=scene->meshes.data[i];if(mesh->skin_deformers.count==0)continue;
  auto* sk=mesh->skin_deformers.data[0];auto* node=mesh->instances.count?mesh->instances.data[0]:nullptr;
  ufbx_matrix geom=node?node->geometry_to_world:ufbx_identity_matrix;
  std::vector<uint32_t> tri(mesh->max_face_triangles*3+3);
  for(size_t j=0;j<mesh->faces.count;j++){
   auto tris=ufbx_triangulate_face(tri.data(),tri.size(),mesh,mesh->faces.data[j]);
   for(size_t k=0;k<tris*3;k++){
    uint32_t vi=tri[k], control=mesh->vertex_indices.data[vi];auto p=ufbx_get_vertex_vec3(&mesh->vertex_position,vi);auto expected=ufbx_transform_position(&geom,p);
    if(control<sk->vertices.count){auto skin=sk->vertices.data[control];size_t n=std::min<size_t>(skin.num_weights,kimia::kMaxBoneInfluences);double total=0;ufbx_vec3 mix{};
     if(n>1)multi++;
     for(size_t w=0;w<n;w++){auto weight=sk->weights.data[skin.weight_begin+w];auto cl=sk->clusters.data[weight.cluster_index];auto v=ufbx_transform_position(&cl->geometry_to_world,p);mix.x+=v.x*weight.weight;mix.y+=v.y*weight.weight;mix.z+=v.z*weight.weight;total+=weight.weight;}
     if(total>1e-12){expected={mix.x/total,mix.y/total,mix.z/total};weighted++;}}
    if(index>=out.positions.size()){std::cerr<<"reference count mismatch\n";ufbx_free_scene(scene);return 1;}
    auto got=out.positions[index++];double dx=got.x-expected.x,dy=got.y-expected.y,dz=got.z-expected.z;double d=std::sqrt(dx*dx+dy*dy+dz*dz);maximum=std::max(maximum,d);sum+=d;
   }
  }
 }
 ufbx_free_scene(scene);
 if(index!=out.positions.size()){std::cerr<<"missing vertices\n";return 1;}
 std::cout<<"file="<<argv[1]<<" bones="<<body->skinned.skeleton.boneCount()<<" vertices="<<index<<" weighted="<<weighted<<" multi="<<multi<<" max_error="<<maximum<<" mean="<<sum/(index?index:1)<<" clips="<<body->clips.size()<<"\n";
 return 0;
}
