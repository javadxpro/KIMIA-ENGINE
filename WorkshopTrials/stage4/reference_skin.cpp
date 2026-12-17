// Independently inspect ufbx's FBX cluster matrices vs KIMIA's rest assumption.
#include <ufbx.h>
#include <algorithm>
#include <cmath>
#include <iostream>
int main(int argc,char**argv){
 if(argc!=2)return 2; ufbx_load_opts opts{};opts.target_axes=ufbx_axes_right_handed_y_up;opts.target_unit_meters=1;opts.space_conversion=UFBX_SPACE_CONVERSION_MODIFY_GEOMETRY;ufbx_error error{};auto* scene=ufbx_load_file(argv[1],&opts,&error);if(!scene)return 1;
 size_t count=0; double maxErr=0;
 for(size_t i=0;i<scene->meshes.count;i++){
  auto mesh=scene->meshes.data[i];if(mesh->skin_deformers.count==0||mesh->instances.count==0)continue;
  auto* skin=mesh->skin_deformers.data[0];auto* node=mesh->instances.data[0];
  for(size_t j=0;j<mesh->num_vertices;j++){
   auto p=mesh->vertices.data[j];auto normal=ufbx_transform_position(&node->geometry_to_world,p);auto sum=ufbx_vec3{};double total=0;
   auto sv=skin->vertices.data[j];for(size_t w=0;w<sv.num_weights;w++){auto weight=skin->weights.data[sv.weight_begin+w];auto cluster=skin->clusters.data[weight.cluster_index];auto pos=ufbx_transform_position(&cluster->geometry_to_world,p);sum.x+=pos.x*weight.weight;sum.y+=pos.y*weight.weight;sum.z+=pos.z*weight.weight;total+=weight.weight;}
   if(total>0){double x=normal.x-sum.x/total,y=normal.y-sum.y/total,z=normal.z-sum.z/total;maxErr=std::max(maxErr,std::sqrt(x*x+y*y+z*z));count++;}
  }
 }
 std::cout<<"vertices="<<count<<" max_reference_cluster_bind_deviation="<<maxErr<<"\n";ufbx_free_scene(scene);return count?0:1;
}
