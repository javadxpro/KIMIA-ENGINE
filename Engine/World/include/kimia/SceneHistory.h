#pragma once
#include <kimia/Scene.h>
#include <string>
#include <vector>

namespace kimia {
// A bounded scene-only transaction history. Callers must serialize access.
// A precise signature detects out-of-band scene edits before restoration.
class SceneHistory {
 public:
  struct Transaction { Scene before; std::string signature; bool captured = false; };
  Transaction begin(const Scene& scene);
  bool commit(Transaction transaction, const Scene& scene);
  bool undo(Scene& scene, std::string& error);
  bool redo(Scene& scene, std::string& error);
  bool canUndo(const Scene& scene) const;
  bool canRedo(const Scene& scene) const;
  void clear();
  // True when a snapshot was dropped due to the history's resource budget.
  bool limited() const { return limited_; }
 private:
  struct Entry { Scene snapshot; std::string expected; usize weight = 0; };
  std::vector<Entry> undo_;
  std::vector<Entry> redo_;
  bool limited_ = false;
  void prune();
  bool apply(Scene& scene, std::vector<Entry>& source, std::vector<Entry>& destination, std::string& error);
};
}  // namespace kimia
