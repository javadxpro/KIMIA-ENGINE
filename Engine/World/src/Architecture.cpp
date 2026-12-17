#include <kimia/Architecture.h>
#include <kimia/MathUtils.h>
#include <kimia/World.h>

#include <cmath>
#include <map>
#include <set>

namespace kimia {
namespace architecture {
namespace {

bool fail(std::vector<Part>& parts, std::string& error, const char* message) {
  parts.clear(); error=message; return false;
}
bool validPart(const Part& p) {
  return isFinite(p.position) && isFinite(p.scale) && isFinite(p.color) && std::isfinite(p.yawDegrees) &&
         p.scale.x > 0 && p.scale.y > 0 && p.scale.z > 0;
}
bool validPath(const Vec3& a,const Vec3& b,f64 base,f64 height,f64 width,int count,int minimum) {
  return isFinite(a) && isFinite(b) && std::isfinite(base) && std::isfinite(height) && std::isfinite(width) &&
         height > 0 && width > 0 && count >= minimum && count <= 128;
}
bool segments(const Vec3& start,const Vec3& end,const Vec3& control,f64 base,f64 height,f64 width,int count,
              bool curve,std::vector<Part>& parts,std::string& error) {
  parts.clear(); error.clear();
  if (!validPath(start,end,base,height,width,count,curve?2:1) || (curve && !isFinite(control)))
    return fail(parts,error,"invalid dimensions or part count (maximum 128 per operation)");
  const auto point = [&](f64 t) -> Vec3 {
    if (curve) return {start.x*(1-t)*(1-t)+control.x*2*t*(1-t)+end.x*t*t,0,
                       start.z*(1-t)*(1-t)+control.z*2*t*(1-t)+end.z*t*t};
    return {start.x*(1-t)+end.x*t,0,start.z*(1-t)+end.z*t};
  };
  for (int i=0;i<count;++i) {
    const Vec3 a=point(static_cast<f64>(i)/count), b=point(static_cast<f64>(i+1)/count);
    const f64 dx=b.x-a.x,dz=b.z-a.z,span=std::hypot(dx,dz);
    if (!isFinite(a) || !isFinite(b) || !std::isfinite(span) || span <= 1e-9)
      return fail(parts,error,"path has a zero length segment or exceeds numerical range");
    const f64 tall=curve?height:height*static_cast<f64>(i+1)/count;
    Part part{{a.x*.5+b.x*.5,base+tall*.5,a.z*.5+b.z*.5}, {span,tall,width},
              -degrees(std::atan2(dz,dx)),curve?Vec3{.77,.75,.70}:Vec3{.66,.60,.52}};
    if (!validPart(part)) return fail(parts,error,"assembly exceeds numerical range");
    parts.push_back(part);
  }
  return true;
}
}  // namespace

bool validLevel(const Level& level) {
  if (level.id.empty() || level.id.size()>64U || level.name.empty() || level.name.size()>256U ||
      !std::isfinite(level.elevation) || std::abs(level.elevation)>1000000.0) return false;
  for (char raw:level.id) {
    const auto c=static_cast<unsigned char>(raw);
    if (!((c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') || c=='_' || c=='-')) return false;
  }
  bool nonspace=false;
  for (char raw:level.name) {
    const auto c=static_cast<unsigned char>(raw);
    if (c<32U || c==127U) return false;
    if (c!=' ') nonspace=true;
  }
  return nonspace;
}

bool planCurve(const CurveSpec& s,std::vector<Part>& parts,std::string& error) {
  return segments(s.start,s.end,s.control,s.base,s.height,s.thickness,s.segments,true,parts,error);
}
bool planStairs(const StairsSpec& s,std::vector<Part>& parts,std::string& error) {
  return segments(s.start,s.end,{},s.base,s.rise,s.width,s.steps,false,parts,error);
}
bool planOpening(const OpeningSpec& s,std::vector<Part>& parts,std::string& error) {
  parts.clear();error.clear();
  if (!isFinite(s.start) || !isFinite(s.end) || !std::isfinite(s.base) || !std::isfinite(s.height) ||
      !std::isfinite(s.thickness) || !std::isfinite(s.width) || !std::isfinite(s.openingHeight) ||
      !std::isfinite(s.sill) || !std::isfinite(s.offset)) return fail(parts,error,"invalid opening parameters");
  const f64 dx=s.end.x-s.start.x,dz=s.end.z-s.start.z,length=std::hypot(dx,dz);
  if (!std::isfinite(length) || length<=1e-9 || s.height<=0 || s.thickness<=0 || s.width<=0 ||
      s.openingHeight<=0 || s.sill<0 || s.sill>s.height || s.openingHeight>s.height-s.sill ||
      s.offset<s.width*.5 || s.offset>length-s.width*.5)
    return fail(parts,error,"opening must fit within wall dimensions");
  const f64 yaw=-degrees(std::atan2(dz,dx));
  const auto add=[&](f64 begin,f64 span,f64 bottom,f64 tall) {
    if (span<=0 || tall<=0) return;
    const f64 t=(begin+span*.5)/length;
    parts.push_back({{s.start.x*(1-t)+s.end.x*t,s.base+bottom+tall*.5,s.start.z*(1-t)+s.end.z*t},
                     {span,tall,s.thickness},yaw,{.77,.75,.70}});
  };
  const f64 left=s.offset-s.width*.5,right=s.offset+s.width*.5;
  add(0,left,0,s.height);add(right,length-right,0,s.height);
  add(left,s.width,0,s.sill);add(left,s.width,s.sill+s.openingHeight,s.height-s.sill-s.openingHeight);
  if (parts.empty()) return fail(parts,error,"empty assembly");
  for (const auto& part:parts) if (!validPart(part)) return fail(parts,error,"assembly exceeds numerical range");
  return true;
}

bool createAssembly(WorldEditor& editor,const std::vector<Part>& parts,Assembly& result,std::string& error) {
  result=Assembly{};error.clear();
  if (!editor.hasWorld() || editor.playing()) {error="open an editable world first";return false;}
  if (parts.empty()) {error="empty assembly";return false;}
  for (const auto& part:parts) if (!validPart(part)) {error="assembly exceeds numerical range";return false;}
  const auto rollback=[&]() {for (const auto& name:result.names) editor.deleteEntity(name);result=Assembly{};};
  for (const auto& part:parts) {
    const std::string name=editor.createObject("cube",part.position);
    if (!name.empty()) result.names.push_back(name);
    if (name.empty() || !editor.setEntityTransform(name,part.position,part.scale) ||
        !editor.setEntityEulerDegrees(name,{0,part.yawDegrees,0}) || !editor.setEntityColor(name,part.color)) {
      rollback();error="could not create assembly; created parts were removed";return false;
    }
  }
  std::set<std::string> existing;
  editor.world().scene.forEach([&](EntityHandle,const EntityData& entity) {
    for (const auto& tag:entity.tags) existing.insert(tag);
  });
  const std::string stem="architecture_group_"+result.names.front();result.group=stem;
  for (usize suffix=2U;existing.count(result.group)!=0U;++suffix) result.group=stem+"_"+std::to_string(suffix);
  for (const auto& name:result.names) if (!editor.addEntityTag(name,result.group)) {
    rollback();error="could not group assembly; created parts were removed";return false;
  }
  return true;
}
bool cutOpening(WorldEditor& editor,const std::string& name,f64 width,f64 openingHeight,f64 sill,f64 offset,
                Assembly& result,std::string& error) {
  result=Assembly{};error.clear();
  if (!editor.hasWorld() || editor.playing()) {error="open an editable world first";return false;}
  usize matches=0;editor.world().scene.forEach([&](EntityHandle,const EntityData& e){if (e.name==name) ++matches;});
  const EntityData* found=editor.entity(name);
  if (matches!=1U || !found || name=="Ground" || objectKindForName(name)!=ObjectKind::Decoration) {
    error="select a unique plain architectural cuboid";return false;
  }
  const EntityData source=*found;
  if (source.mesh!=MeshKind::Cube || !source.meshFile.empty() || !source.texture.empty() ||
      source.body.has_value() || source.motor.has_value() || source.ai.has_value() || source.cameraTarget.has_value() ||
      !source.animations.empty() || !source.sounds.empty() || !source.dialogue.empty() || !source.rig.empty() ||
      source.alpha!=1 || source.emissive.x!=0 || source.emissive.y!=0 || source.emissive.z!=0 ||
      !std::isfinite(source.roughness) || source.roughness<0 || source.roughness>1 ||
      !std::isfinite(source.metallic) || source.metallic<0 || source.metallic>1 ||
      !isFinite(source.transform.position) || !isFinite(source.transform.scale) || !isFinite(source.transform.rotation)) {
    error="only a plain cuboid without components, tags or textures can be cut";return false;
  }
  std::string levelTag;
  constexpr const char* levelPrefix="architecture_level_";
  for (const auto& tag:source.tags) {
    if (tag.rfind(levelPrefix,0U)!=0U || !levelTag.empty()) {
      error="only a plain cuboid without other tags can be cut";return false;
    }
    const std::string levelId=tag.substr(std::char_traits<char>::length(levelPrefix));
    bool foundLevel=false;
    for (const auto& level:editor.architectureLevels()) if (level.id==levelId) foundLevel=true;
    if (!foundLevel) {error="wall has an unknown level";return false;}
    levelTag=tag;
  }
  const Vec3 up=source.transform.rotation.rotate({0,1,0});
  const Vec3 forward=source.transform.rotation.rotate({1,0,0});
  if (!isFinite(up) || !isFinite(forward) || std::abs(up.x)>1e-9 || std::abs(up.y-1)>1e-9 ||
      std::abs(up.z)>1e-9 || std::abs(forward.y)>1e-9) {
    error="wall must be upright; yaw rotation is supported";return false;
  }
  OpeningSpec spec;const Vec3 half=forward*(source.transform.scale.x*.5);
  spec.start=source.transform.position-half;spec.end=source.transform.position+half;
  spec.base=source.transform.position.y-source.transform.scale.y*.5;
  spec.height=source.transform.scale.y;spec.thickness=source.transform.scale.z;
  spec.width=width;spec.openingHeight=openingHeight;spec.sill=sill;spec.offset=offset;
  std::vector<Part> parts;
  if (!planOpening(spec,parts,error)) return false;
  for (auto& part:parts) part.color=source.color;
  if (!createAssembly(editor,parts,result,error)) return false;
  for (const auto& part:result.names) {
    if (!editor.setEntityMaterial(part,source.roughness,source.metallic) ||
        (!levelTag.empty() && !editor.addEntityTag(part,levelTag))) {
      for (const auto& made:result.names) editor.deleteEntity(made);
      result=Assembly{};error="could not copy wall material or level";return false;
    }
  }
  if (!editor.deleteEntity(name)) {
    for (const auto& made:result.names) editor.deleteEntity(made);
    result=Assembly{};error="could not replace original wall";return false;
  }
  return true;
}

bool groupEntities(WorldEditor& editor,const std::vector<std::string>& names,std::string& group,std::string& error) {
  group.clear();error.clear();
  if (!editor.hasWorld() || editor.playing()) {error="open an editable world first";return false;}
  if (names.size()<2U || names.size()>128U) {error="choose between 2 and 128 objects per group";return false;}
  std::map<std::string,usize> counts;std::set<std::string> tags;
  editor.world().scene.forEach([&](EntityHandle,const EntityData& entity) {
    ++counts[entity.name];for (const auto& tag:entity.tags) tags.insert(tag);
  });
  std::set<std::string> unique;
  for (const auto& name:names) {
    if (name.empty() || name=="Ground" || name=="Player" || name=="Ball" || counts[name]!=1U ||
        !unique.insert(name).second) {error="objects must be unique, unambiguous and unprotected";return false;}
    const auto* entity=editor.entity(name);
    for (const auto& tag:entity->tags) if (tag.rfind("architecture_group_",0U)==0U) {
      error="an object already belongs to an architecture group";return false;
    }
  }
  const std::string stem="architecture_group_user_";
  usize suffix=1U;do {group=stem+std::to_string(suffix++);} while (tags.count(group)!=0U);
  std::vector<std::string> added;
  for (const auto& name:names) {
    if (!editor.addEntityTag(name,group)) {
      for (const auto& prior:added) editor.removeEntityTag(prior,group);
      group.clear();error="could not group objects";return false;
    }
    added.push_back(name);
  }
  return true;
}

bool ungroupEntities(WorldEditor& editor,const std::string& group,std::vector<std::string>& names,std::string& error) {
  names.clear();error.clear();
  if (!editor.hasWorld() || editor.playing()) {error="open an editable world first";return false;}
  if (group.rfind("architecture_group_",0U)!=0U || group.size()>256U) {error="invalid architecture group";return false;}
  std::map<std::string,usize> counts;
  editor.world().scene.forEach([&](EntityHandle,const EntityData& entity) {
    ++counts[entity.name];if (entity.hasTag(group)) names.push_back(entity.name);
  });
  if (names.empty()) {error="group not found";return false;}
  for (const auto& name:names) if (name.empty() || counts[name]!=1U || name=="Ground" || name=="Player" || name=="Ball") {
    names.clear();error="group contains a protected or ambiguous name";return false;
  }
  std::vector<std::string> removed;
  for (const auto& name:names) {
    if (!editor.removeEntityTag(name,group)) {
      for (const auto& prior:removed) editor.addEntityTag(prior,group);
      names.clear();error="could not ungroup objects";return false;
    }
    removed.push_back(name);
  }
  return true;
}
}  // namespace architecture
}  // namespace kimia
