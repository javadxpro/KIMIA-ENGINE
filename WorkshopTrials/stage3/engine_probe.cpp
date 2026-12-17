// NON-FINAL isolated compatibility probe; uses KIMIA software renderer and collision query.
#include <kimia/AssetPipeline.h>
#include <kimia/Renderer.h>
#include <kimia/TriangleCollision.h>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

int main(int argc, char** argv) {
  if (argc != 3) return 2;
  const std::string root = argv[1], output = argv[2];
  for (const std::string name : {"goal", "ball", "character_frame0", "character_frame1", "character_frame2", "ground", "wall"}) {
    std::string error;
    auto asset = kimia::assets::loadOBJAsset(root + "/" + name + ".obj", error);
    if (!asset || !asset->mesh.isValid()) { std::cerr << "LOAD FAILED " << name << ": " << error << "\n"; return 1; }
    auto& mesh = asset->mesh;
    kimia::Vec3 lo{1e20,1e20,1e20}, hi{-1e20,-1e20,-1e20};
    for (const auto& p:mesh.positions) {
      lo.x=std::min(lo.x,p.x); lo.y=std::min(lo.y,p.y); lo.z=std::min(lo.z,p.z);
      hi.x=std::max(hi.x,p.x); hi.y=std::max(hi.y,p.y); hi.z=std::max(hi.z,p.z);
    }
    const kimia::Vec3 center{(lo.x+hi.x)/2,(lo.y+hi.y)/2,(lo.z+hi.z)/2};
    const double size = std::max({hi.x-lo.x,hi.y-lo.y,hi.z-lo.z});
    const kimia::Vec3 camera{center.x+size*.5,center.y+size*.65,center.z+size*2.2};
    kimia::RenderScene scene;
    scene.cameraPosition=camera;
    scene.view=kimia::Mat4::lookAt(camera,center,{0,1,0});
    scene.projection=kimia::Mat4::perspective(0.75,1.0,.001,100.0);
    scene.ambient=.45;
    std::vector<kimia::Image> images;
    images.reserve(asset->subMeshes.size());
    for (const auto& sub:asset->subMeshes) {
      kimia::RenderObject obj; obj.mesh=&sub;
      for (const auto& mat:asset->materials) if (mat.name==sub.materialName) {
        obj.color=mat.color;
        if (!mat.texturePath.empty()) {
          auto img=kimia::assets::loadImage(mat.texturePath,error);
          if (!img) { std::cerr << "TEXTURE FAILED " << mat.texturePath << ": " << error << "\n"; return 1; }
          images.push_back(*img); obj.texture=&images.back();
        }
        break;
      }
      scene.objects.push_back(obj);
    }
    if (scene.objects.empty()) { kimia::RenderObject obj; obj.mesh=&mesh; scene.objects.push_back(obj); }
    kimia::Image background, image;
    auto empty=scene; empty.objects.clear();
    if (!kimia::renderSoftware(empty,256,256,{.03,.04,.05},background) ||
        !kimia::renderSoftware(scene,256,256,{.03,.04,.05},image)) return 1;
    size_t changed=0;
    for(int y=0;y<256;y++) for(int x=0;x<256;x++) {
      const auto* a=background.at(x,y); const auto* b=image.at(x,y);
      if(a[0]!=b[0] || a[1]!=b[1] || a[2]!=b[2]) changed++;
    }
    if (!changed || !image.writePNG(output+"/"+name+".png")) { std::cerr << "RENDER FAILED " << name << "\n"; return 1; }
    std::cout << name << " vertices=" << mesh.vertexCount() << " triangles=" << mesh.triangleCount()
              << " bounds=(" << lo.x << "," << lo.y << "," << lo.z << ")..(" << hi.x << "," << hi.y << "," << hi.z
              << ") materials=" << asset->materials.size() << " submeshes=" << asset->subMeshes.size()
              << " textures_loaded=" << images.size() << " changed_pixels=" << changed << "\n";
    if(name=="goal") {
      kimia::TriangleCollisionMesh collider;
      if(!collider.buildIndexed(mesh.positions,mesh.indices)) { std::cerr << "goal collider failed\n"; return 1; }
      kimia::SphereTriangleHit hit;
      bool opening=collider.sweepSphere({0,1,2},.11,{0,0,-4},{},hit);
      bool post=collider.sweepSphere({1.5,1,2},.11,{0,0,-4},{},hit);
      std::cout << "goal_collision opening=" << opening << " post=" << post << " post_hit_t=" << hit.time << "\n";
      if(opening || !post) return 1;
    }
  }
  std::string error;
  auto audio=kimia::assets::loadAudio(root+"/kick.wav",error);
  if(!audio) { std::cerr << "AUDIO FAILED " << error << "\n"; return 1; }
  std::cout << "kick audio channels=" << audio->channels << " rate=" << audio->sampleRate << " duration=" << audio->durationSeconds() << "\n";
  return 0;
}
