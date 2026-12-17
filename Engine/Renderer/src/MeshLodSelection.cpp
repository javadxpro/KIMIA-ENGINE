#include "kimia/MeshLodSelection.h"

#include <cmath>
#include <utility>

namespace kimia {

bool validateMeshLodChain(const MeshLodChain& chain, std::string& error) {
  if (chain.levels.empty()) {
    error = "lod chain has no levels";
    return false;
  }
  if (chain.switchDistances.size() + 1U != chain.levels.size()) {
    error = "lod chain needs exactly levels-1 switch distances";
    return false;
  }
  for (const MeshData* level : chain.levels) {
    if (level == nullptr) {
      error = "lod chain has a null level";
      return false;
    }
  }
  f64 previous = 0.0;
  for (f64 distance : chain.switchDistances) {
    if (!(distance >= 0.0)) {
      error = "switch distances must be >= 0";
      return false;
    }
    if (distance < previous) {
      error = "switch distances must be non-decreasing";
      return false;
    }
    previous = distance;
  }
  error.clear();
  return true;
}

namespace {

bool configOk(const MeshLodSelector::Config& config) {
  return config.hysteresis >= 0.0 && config.hysteresis <= 0.5;
}

i32 candidateLevel(const MeshLodChain& chain, f64 distance) {
  i32 candidate = 0;
  for (usize i = 0; i < chain.switchDistances.size(); ++i) {
    if (distance >= chain.switchDistances[i]) {
      candidate = static_cast<i32>(i) + 1;
    }
  }
  return candidate;
}

}  // namespace

MeshLodSelector::MeshLodSelector() = default;

MeshLodSelector::MeshLodSelector(const Config& config) : config_(config) {}

void MeshLodSelector::reset() { activeLevels_.clear(); }

const MeshData* MeshLodSelector::select(const void* stateKey,
                                        const MeshLodChain& chain,
                                        f64 distance) {
  if (!configOk(config_)) return nullptr;
  std::string error;
  if (!validateMeshLodChain(chain, error)) return nullptr;
  const i32 candidate = candidateLevel(chain, distance);
  i32 current = 0;
  const auto it = activeLevels_.find(stateKey);
  if (it != activeLevels_.end()) current = it->second;
  i32 chosen = current;
  if (candidate > current) {
    chosen = candidate;  // coarser engages immediately at its threshold
  } else if (candidate < current) {
    // Finer requires dropping into the hysteresis band below the candidate's
    // upper threshold (switchDistances[candidate], the last distance at which
    // the candidate level is active).
    const f64 threshold = chain.switchDistances[static_cast<usize>(candidate)];
    if (distance < (1.0 - config_.hysteresis) * threshold) {
      chosen = candidate;
    }
  }
  if (chosen >= static_cast<i32>(chain.levels.size())) {
    chosen = static_cast<i32>(chain.levels.size()) - 1;  // chain shrank between calls
  }
  activeLevels_[stateKey] = chosen;
  return chain.levels[static_cast<usize>(chosen)];
}

bool MeshLodSelector::selectForScene(
    const RenderScene& scene,
    const std::unordered_map<const MeshData*, MeshLodChain>& chains,
    RenderScene& out, usize& replacements, std::string& error) {
  if (!configOk(config_)) {
    error = "hysteresis must be in 0..0.5";
    return false;
  }
  for (const auto& entry : chains) {
    if (entry.first == nullptr) {
      error = "lod chain is registered for a null mesh";
      return false;
    }
    if (!validateMeshLodChain(entry.second, error)) return false;
  }
  RenderScene result = scene;
  usize swapped = 0;
  for (RenderObject& object : result.objects) {
    const auto it = chains.find(object.mesh);
    if (it == chains.end()) continue;
    const f64 dx = object.model.at(3, 0) - scene.cameraPosition.x;
    const f64 dy = object.model.at(3, 1) - scene.cameraPosition.y;
    const f64 dz = object.model.at(3, 2) - scene.cameraPosition.z;
    const f64 distance = std::sqrt(dx * dx + dy * dy + dz * dz);
    const MeshData* level = select(object.mesh, it->second, distance);
    if (level == nullptr) {
      error = "lod selection failed";
      return false;
    }
    if (level != object.mesh) {
      object.mesh = level;
      ++swapped;
    }
  }
  out = std::move(result);
  replacements = swapped;
  error.clear();
  return true;
}

}  // namespace kimia
