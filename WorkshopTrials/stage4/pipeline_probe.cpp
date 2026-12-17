// Independent KIMIA rigid-object pipeline trial. Motion is constructed in
// code to match move.json; this JSON is NOT a native KIMIA animation format.
#include <kimia/AssetPipeline.h>
#include <kimia/Renderer.h>
#include <kimia/TriangleCollision.h>
#include <cmath>
#include <iostream>
#include <string>
int main(int argc,char**argv){
 if(argc!=3)return 2;std::string root=argv[1],out=argv[2],error;
 auto model=kimia::assets::loadOBJAsset(root+"/crate.obj",error);
 if(!model||model->subMeshes.empty()||model->materials.empty()){std::cerr<<error;return 1;}
 auto tex=kimia::assets::loadImage(root+"/crate.png",error);if(!tex){std::cerr<<error;return 1;}
 kimia::TriangleCollisionMesh shape;if(!shape.buildIndexed(model->mesh.positions,model->mesh.indices))return 1;
 kimia::SphereTriangleHit hit;bool impact=shape.sweepSphere({.8,.4,0},.1,{}, {.5,0,0},hit);
 std::cout<<"mesh_vertices="<<model->mesh.vertexCount()<<" triangles="<<model->mesh.triangleCount()<<" materials="<<model->materials.size()<<" texture="<<tex->width<<"x"<<tex->height<<" sphere_hit="<<impact<<" hit_t="<<hit.time<<"\n";
 if(!impact)return 1;
 for(int i=0;i<5;i++){
  double t=.25*i,x=t<=.5?t:1-t;
  kimia::RenderScene scene;scene.cameraPosition={2,1.5,3};scene.view=kimia::Mat4::lookAt(scene.cameraPosition,{0,.4,0},{0,1,0});scene.projection=kimia::Mat4::perspective(.75,1,.1,100);scene.ambient=.4;
  for(auto& sub:model->subMeshes){kimia::RenderObject object;object.mesh=&sub;object.model=kimia::Mat4::translation({x,0,0});object.texture=&*tex;scene.objects.push_back(object);}
  kimia::Image image;if(!kimia::renderSoftware(scene,256,256,{.03,.04,.05},image)||!image.writePNG(out+"/crate_"+std::to_string(i)+".png"))return 1;
  std::cout<<"frame time="<<t<<" translation_x="<<x<<"\n";
 }
}
