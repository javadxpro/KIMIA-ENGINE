#include <kimia/World.h>

#include <algorithm>
#include <map>
#include <set>

namespace kimia {
namespace {
constexpr const char* kLevelTag="architecture_level_";
bool levelTag(const std::string& tag) {return tag.rfind(kLevelTag,0U)==0U;}
}

bool WorldEditor::createArchitectureLevel(const std::string& name,f64 elevation,std::string& id,std::string& error) {
  id.clear();error.clear();
  if (!hasWorld_ || playing()) {error="open an editable world first";return false;}
  if (world_.architectureLevels.size()>=architecture::kMaxLevels) {error="maximum level count reached";return false;}
  architecture::Level level{"level_1",name,elevation};
  if (!architecture::validLevel(level)) {error="invalid level name or elevation";return false;}
  std::set<std::string> taken;
  for (const auto& existing:world_.architectureLevels) taken.insert(existing.id);
  world_.scene.forEach([&](EntityHandle,const EntityData& entity) {
    for (const auto& tag:entity.tags) if (levelTag(tag)) taken.insert(tag.substr(std::char_traits<char>::length(kLevelTag)));
  });
  usize suffix=1U;
  do {level.id="level_"+std::to_string(suffix++);} while (taken.count(level.id)!=0U);
  id=level.id;world_.architectureLevels.push_back(std::move(level));sceneHistory_.clear();return true;
}
bool WorldEditor::updateArchitectureLevel(const std::string& id,const std::string& name,f64 elevation,std::string& error) {
  error.clear();
  if (!hasWorld_ || playing()) {error="open an editable world first";return false;}
  const architecture::Level changed{id,name,elevation};
  if (!architecture::validLevel(changed)) {error="invalid level name or elevation";return false;}
  for (auto& level:world_.architectureLevels) if (level.id==id) {
    if (level.name!=name || level.elevation!=elevation) {level=changed;sceneHistory_.clear();}
    return true;
  }
  error="level not found";return false;
}
bool WorldEditor::deleteArchitectureLevel(const std::string& id,std::string& error) {
  error.clear();
  if (!hasWorld_ || playing()) {error="open an editable world first";return false;}
  auto& levels=world_.architectureLevels;
  const auto level=std::find_if(levels.begin(),levels.end(),[&](const architecture::Level& item){return item.id==id;});
  if (level==levels.end()) {error="level not found";return false;}
  std::vector<EntityHandle> members;
  const std::string tag=std::string(kLevelTag)+id;
  world_.scene.forEach([&](EntityHandle handle,const EntityData& entity) {if (entity.hasTag(tag)) members.push_back(handle);});
  for (const auto handle:members) world_.scene.get(handle)->removeTag(tag);
  levels.erase(level);sceneHistory_.clear();return true;
}
bool WorldEditor::assignArchitectureLevel(const std::string& id,const std::vector<std::string>& names,std::string& error) {
  error.clear();
  if (!hasWorld_ || playing()) {error="open an editable world first";return false;}
  if (!id.empty() && std::none_of(world_.architectureLevels.begin(),world_.architectureLevels.end(),
      [&](const architecture::Level& level){return level.id==id;})) {error="level not found";return false;}
  if (names.empty() || names.size()>128U) {error="choose between 1 and 128 objects per operation";return false;}
  std::map<std::string,usize> counts;std::set<std::string> unique;
  world_.scene.forEach([&](EntityHandle,const EntityData& entity){++counts[entity.name];});
  for (const auto& name:names) {
    if (name.empty() || name=="Ground" || name=="Player" || name=="Ball" || counts[name]!=1U ||
        !unique.insert(name).second) {error="objects must be unique, unambiguous and unprotected";return false;}
  }
  for (const auto& name:names) {
    EntityData* entity=world_.scene.get(world_.scene.find(name));
    auto& tags=entity->tags;
    tags.erase(std::remove_if(tags.begin(),tags.end(),levelTag),tags.end());
    if (!id.empty()) entity->addTag(std::string(kLevelTag)+id);
  }
  return true;
}
}  // namespace kimia
