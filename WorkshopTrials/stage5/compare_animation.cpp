// Compare KIMIA animation samples with independently evaluated ufbx clusters.
#include <kimia/AssetPipeline.h>
#include <kimia/Skeleton.h>
#include <ufbx.h>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <vector>
int main(int argc,char**argv){
 if(argc!=2)return 2;std::string error;auto b=kimia::assets::loadFBXSkinned(argv[1],error);
 if(!b||!b->skinned.isValid()||b->clips.empty()){std::cerr<<"KIMIA: "<<error;return 1;}
 ufbx_load_opts opt{};opt.target_axes=ufbx_axes_right_handed_y_up;opt.target_unit_meters=1;opt.space_conversion=UFBX_SPACE_CONVERSION_MODIFY_GEOMETRY;opt.generate_missing_normals=true;
 ufbx_error e{};auto* base=ufbx_load_file(argv[1],&opt,&e);if(!base||base->anim_stacks.count==0)return 1;
 auto* stack=base->anim_stacks.data[0];double duration=b->clips[0].duration;size_t frames=static_cast<size_t>(duration*30);
 if(frames<1 || frames>1000){ufbx_free_scene(base);return 1;} double maxError=0,sum=0;size_t vertices=0;
 for(size_t frame=0;frame<frames;frame++){
  double time=double(frame)/30;kimia::MeshData out;if(!kimia::poseMesh(b->skinned,b->clips[0],time,out)){ufbx_free_scene(base);return 1;}
  ufbx_evaluate_opts eval{};auto* scene=ufbx_evaluate_scene(base,stack->anim,stack->time_begin+time,&eval,&e);if(!scene){ufbx_free_scene(base);return 1;}
  size_t index=0;
  for(size_t i=0;i<scene->meshes.count;i++){
   auto* mesh=scene->meshes.data[i];if(mesh->skin_deformers.count==0)continue;
   auto* sk=mesh->skin_deformers.data[0];auto* node=mesh->instances.count?mesh->instances.data[0]:nullptr;ufbx_matrix geom=node?node->geometry_to_world:ufbx_identity_matrix;
   std::vector<uint32_t> tri(mesh->max_face_triangles*3+3);
   for(size_t j=0;j<mesh->faces.count;j++){
    auto tris=ufbx_triangulate_face(tri.data(),tri.size(),mesh,mesh->faces.data[j]);
    for(size_t k=0;k<tris*3;k++){
     uint32_t vi=tri[k],control=mesh->vertex_indices.data[vi];auto p=ufbx_get_vertex_vec3(&mesh->vertex_position,vi);auto expected=ufbx_transform_position(&geom,p);
     if(control<sk->vertices.count){auto sv=sk->vertices.data[control];size_t n=std::min<size_t>(sv.num_weights,kimia::kMaxBoneInfluences);double total=0;ufbx_vec3 mix{};
      for(size_t w=0;w<n;w++){auto wt=sk->weights.data[sv.weight_begin+w];auto* cl=sk->clusters.data[wt.cluster_index];auto p2=ufbx_transform_position(&cl->geometry_to_world,p);mix.x+=p2.x*wt.weight;mix.y+=p2.y*wt.weight;mix.z+=p2.z*wt.weight;total+=wt.weight;}
      if(total>1e-12)expected={mix.x/total,mix.y/total,mix.z/total};}
     if(index>=out.positions.size()){ufbx_free_scene(scene);ufbx_free_scene(base);return 1;}
     auto got=out.positions[index++];auto dx=got.x-expected.x,dy=got.y-expected.y,dz=got.z-expected.z;double d=std::sqrt(dx*dx+dy*dy+dz*dz);maxError=std::max(maxError,d);sum+=d;vertices++;
    }
   }
  }
  if(index!=out.positions.size()){ufbx_free_scene(scene);ufbx_free_scene(base);return 1;}
  ufbx_free_scene(scene);
 }
 std::cout<<"file="<<argv[1]<<" duration="<<duration<<" sampled_frames="<<frames<<" vertices_compared="<<vertices<<" max_error="<<maxError<<" mean_error="<<sum/vertices<<"\n";
 ufbx_free_scene(base);
}
