#include <kimia/SceneHistory.h>
#include <kimia/SceneIO.h>
#include <utility>

namespace kimia {
namespace {
std::string signature(const Scene& scene) { std::string text; SceneIO::saveExact(scene,text); return text; }
constexpr usize kMaxEntries=32U;
constexpr usize kBudget=32U*1024U*1024U;
// Conservative estimate, not a promise about allocator overhead. This bounds
// retained history approximately and avoids cloning a very large scene.
usize estimate(const Scene& scene,const std::string& text,usize expectedSize=0) {
  constexpr usize perEntity=sizeof(EntityData)*2U;
  if (scene.count()>kBudget/perEntity) return kBudget+1U;
  const usize entities=scene.count()*perEntity;
  if (text.size()>(kBudget-entities)/4U) return kBudget+1U;
  const usize total=entities+text.size()*4U;
  if (expectedSize>kBudget-total) return kBudget+1U;
  return total+expectedSize;
}
}

SceneHistory::Transaction SceneHistory::begin(const Scene& scene) {
  const std::string current=signature(scene);
  if ((!undo_.empty() && undo_.back().expected!=current) || (!redo_.empty() && redo_.back().expected!=current)) clear();
  if (estimate(scene,current)>kBudget) {clear();limited_=true;return Transaction{Scene{},current,false};}
  return Transaction{scene.clone(),current,true};
}
bool SceneHistory::commit(Transaction transaction,const Scene& scene) {
  if (!transaction.captured) return false;
  const std::string current=signature(scene);
  if (transaction.signature==current) return false;
  const usize weight=estimate(transaction.before,transaction.signature,current.size());
  redo_.clear();
  if (weight>kBudget) {undo_.clear();limited_=true;return false;}
  undo_.push_back(Entry{std::move(transaction.before),current,weight});
  prune();return true;
}
bool SceneHistory::canUndo(const Scene& scene) const {return !undo_.empty() && undo_.back().expected==signature(scene);}
bool SceneHistory::canRedo(const Scene& scene) const {return !redo_.empty() && redo_.back().expected==signature(scene);}
void SceneHistory::clear() {undo_.clear();redo_.clear();limited_=false;}
void SceneHistory::prune() {
  usize bytes=0;
  for (const auto& e:undo_) bytes+=e.weight;
  for (const auto& e:redo_) bytes+=e.weight;
  while (undo_.size()+redo_.size()>kMaxEntries || bytes>kBudget) {
    // Removing the oldest entry leaves the remaining undo/redo chain intact.
    auto& entries=!undo_.empty()?undo_:redo_;
    bytes-=entries.front().weight;entries.erase(entries.begin());limited_=true;
  }
}
bool SceneHistory::apply(Scene& scene,std::vector<Entry>& source,std::vector<Entry>& destination,std::string& error) {
  error.clear();
  if (source.empty()) {error="history is empty";return false;}
  const std::string current=signature(scene);
  if (source.back().expected!=current) {error="scene changed outside history; undo or redo is unsafe";return false;}
  Scene inverse=scene.clone();
  scene.restoreSnapshot(source.back().snapshot);
  const std::string restored=signature(scene);
  const usize weight=estimate(inverse,current,restored.size());
  source.pop_back();
  if (weight>kBudget) {destination.clear();limited_=true;}
  else destination.push_back(Entry{std::move(inverse),restored,weight});
  prune();return true;
}
bool SceneHistory::undo(Scene& scene,std::string& error) {return apply(scene,undo_,redo_,error);}
bool SceneHistory::redo(Scene& scene,std::string& error) {return apply(scene,redo_,undo_,error);}
}  // namespace kimia
