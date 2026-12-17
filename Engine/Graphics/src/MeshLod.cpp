#include <kimia/MeshLod.h>

#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <utility>
#include <vector>

namespace kimia {
namespace {
bool finite(const Vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
bool finite(const Vec2& v) { return std::isfinite(v.x) && std::isfinite(v.y); }
f64 lengthSquared(const Vec3& v) { return v.x * v.x + v.y * v.y + v.z * v.z; }

struct Accumulator {
  Vec3 meanPosition;
  Vec3 meanNormal;
  Vec2 meanUv;
  Vec3 firstNormal;
  u32 count = 0U;

  // Incremental mean: a plain sum would overflow to infinity for large but
  // finite coordinates; this stays finite and is still order-deterministic.
  void add(const Vec3& position, const Vec3& normal, const Vec2& uv, bool hasUv) {
    ++count;
    const f64 weight = 1.0 / static_cast<f64>(count);
    meanPosition.x += (position.x - meanPosition.x) * weight;
    meanPosition.y += (position.y - meanPosition.y) * weight;
    meanPosition.z += (position.z - meanPosition.z) * weight;
    meanNormal.x += (normal.x - meanNormal.x) * weight;
    meanNormal.y += (normal.y - meanNormal.y) * weight;
    meanNormal.z += (normal.z - meanNormal.z) * weight;
    if (hasUv) {
      meanUv.x += (uv.x - meanUv.x) * weight;
      meanUv.y += (uv.y - meanUv.y) * weight;
    }
  }
};

using CellKey = std::array<i64, 3>;
constexpr f64 kMaxCellIndex = 9.0e18;
}  // namespace

MeshLodStatus generateVertexClusterLod(const MeshData& source, f64 cellSize, MeshData& out,
                                       usize maxVertices, MeshLodStats* stats) {
  using Status = MeshLodStatus;
  if (&source == &out || !source.isValid()) return Status::InvalidInput;
  if (!(cellSize > 0.0) || !std::isfinite(cellSize)) return Status::InvalidInput;

  const usize n = source.positions.size();
  if (n > maxVertices || n > static_cast<usize>(std::numeric_limits<u32>::max()))
    return Status::BudgetExceeded;
  const usize triangleCount = source.indices.size() / 3U;
  if (triangleCount == 0U) return Status::NotApplicable;

  std::vector<u32> referenced(n, 0U);
  for (u32 index : source.indices) {
    if (static_cast<usize>(index) >= n) return Status::InvalidInput;
    referenced[index] = 1U;
  }
  for (usize i = 0; i < n; ++i) {
    const f64 normalLength2 = lengthSquared(source.normals[i]);
    if (!finite(source.positions[i]) || !finite(source.normals[i]) ||
        !(normalLength2 > 0.0) || !std::isfinite(normalLength2))
      return Status::InvalidInput;
    if (!source.uvs.empty() && !finite(source.uvs[i])) return Status::InvalidInput;
  }

  Vec3 origin = source.positions[0];
  bool haveOrigin = false;
  for (usize i = 0; i < n; ++i) {
    if (referenced[i] == 0U) continue;
    const Vec3& p = source.positions[i];
    if (!haveOrigin) {
      origin = p;
      haveOrigin = true;
    } else {
      origin.x = std::min(origin.x, p.x);
      origin.y = std::min(origin.y, p.y);
      origin.z = std::min(origin.z, p.z);
    }
  }

  std::map<CellKey, u32> cellToCluster;
  std::vector<Accumulator> clusters;
  std::vector<u32> vertexToCluster(n, std::numeric_limits<u32>::max());
  for (usize i = 0; i < n; ++i) {
    if (referenced[i] == 0U) continue;
    const Vec3& p = source.positions[i];
    const std::array<f64, 3> offset{p.x - origin.x, p.y - origin.y, p.z - origin.z};
    CellKey key{};
    bool valid = true;
    for (usize axis = 0; axis < 3U; ++axis) {
      const f64 cell = std::floor(offset[axis] / cellSize);
      if (!std::isfinite(cell) || std::abs(cell) > kMaxCellIndex) {
        valid = false;
        break;
      }
      key[axis] = static_cast<i64>(cell);
    }
    if (!valid) return Status::InvalidInput;

    const auto found = cellToCluster.find(key);
    u32 cluster;
    if (found == cellToCluster.end()) {
      cluster = static_cast<u32>(clusters.size());
      cellToCluster.emplace(key, cluster);
      Accumulator acc;
      acc.firstNormal = source.normals[i];
      clusters.push_back(acc);
    } else {
      cluster = found->second;
    }
    vertexToCluster[i] = cluster;
    Accumulator& acc = clusters[cluster];
    acc.add(p, source.normals[i], source.uvs.empty() ? Vec2{} : source.uvs[i], !source.uvs.empty());
  }

  MeshData tmp;
  tmp.name = source.name;
  tmp.materialName = source.materialName;
  tmp.positions.reserve(clusters.size());
  tmp.normals.reserve(clusters.size());
  if (!source.uvs.empty()) tmp.uvs.reserve(clusters.size());
  for (const Accumulator& acc : clusters) {
    tmp.positions.push_back(acc.meanPosition);
    Vec3 normal = acc.meanNormal;
    f64 length2 = lengthSquared(normal);
    if (!(length2 > 0.0) || !std::isfinite(length2)) {
      normal = acc.firstNormal;
      length2 = lengthSquared(normal);
    }
    const f64 invLength = 1.0 / std::sqrt(length2);
    tmp.normals.push_back({normal.x * invLength, normal.y * invLength, normal.z * invLength});
    if (!source.uvs.empty()) tmp.uvs.push_back(acc.meanUv);
  }

  tmp.indices.reserve(source.indices.size());
  for (usize i = 0; i + 2U < source.indices.size(); i += 3U) {
    const u32 a = vertexToCluster[source.indices[i]];
    const u32 b = vertexToCluster[source.indices[i + 1U]];
    const u32 c = vertexToCluster[source.indices[i + 2U]];
    if (a == b || b == c || a == c) continue;
    tmp.indices.insert(tmp.indices.end(), {a, b, c});
  }

  const bool reducedTriangles = tmp.indices.size() < source.indices.size();
  const bool mergedVertices = tmp.positions.size() < n;
  if (tmp.indices.empty() || !(reducedTriangles || mergedVertices)) return Status::NotApplicable;
  if (stats != nullptr) {
    MeshLodStats measured;
    measured.droppedTriangles = triangleCount - tmp.indices.size() / 3U;
    f64 maxDeviationSquared = 0.0;
    for (usize i = 0; i < n; ++i) {
      if (referenced[i] == 0U) continue;
      const Vec3& p = source.positions[i];
      const Vec3& q = tmp.positions[vertexToCluster[i]];
      const f64 dx = p.x - q.x, dy = p.y - q.y, dz = p.z - q.z;
      maxDeviationSquared = std::max(maxDeviationSquared, dx * dx + dy * dy + dz * dz);
    }
    measured.maxPositionDeviation = std::sqrt(maxDeviationSquared);
    *stats = measured;
  }
  out = std::move(tmp);
  return Status::Generated;
}

MeshLodSetStatus generateMeshLodSet(const MeshData& source, const MeshLodSetOptions& options,
                                    MeshLodSet& out) {
  using Status = MeshLodSetStatus;
  if (!(options.baseCellSize > 0.0) || !std::isfinite(options.baseCellSize)) return Status::InvalidInput;
  if (!(options.cellSizeFactor > 1.0) || !std::isfinite(options.cellSizeFactor)) return Status::InvalidInput;
  if (options.maxAdditionalLevels < 1 || options.maxAdditionalLevels > 8) return Status::InvalidInput;

  MeshLodSet result;
  MeshLodLevel base;
  base.mesh = source;
  base.cellSize = 0.0;
  base.positionErrorBound = 0.0;
  result.levels.push_back(std::move(base));

  f64 cellSize = options.baseCellSize;
  usize generated = 0U;
  for (int k = 0; k < options.maxAdditionalLevels; ++k) {
    MeshData mesh;
    MeshLodStats stats;
    const MeshLodStatus status =
        generateVertexClusterLod(source, cellSize, mesh, options.maxVerticesPerLevel, &stats);
    if (status == MeshLodStatus::NotApplicable) {
      // Too small to merge anything yet; a coarser level may still simplify.
    } else if (status == MeshLodStatus::BudgetExceeded) {
      return Status::BudgetExceeded;
    } else if (status != MeshLodStatus::Generated) {
      return Status::InvalidInput;
    } else {
      MeshLodLevel level;
      level.mesh = std::move(mesh);
      level.cellSize = cellSize;
      level.positionErrorBound = stats.maxPositionDeviation;
      result.levels.push_back(std::move(level));
      ++generated;
    }
    cellSize *= options.cellSizeFactor;
  }
  if (generated == 0U) return Status::NotApplicable;
  out = std::move(result);
  return Status::Generated;
}

usize selectMeshLodByErrorTolerance(const MeshLodSet& set, f64 tolerance) {
  usize chosen = 0U;
  if (!(tolerance > 0.0) || !std::isfinite(tolerance)) return 0U;
  for (usize i = 0; i < set.levels.size(); ++i) {
    if (set.levels[i].positionErrorBound <= tolerance) chosen = i;
  }
  return chosen;
}

usize selectMeshLodByDistance(const MeshLodSet& set, f64 distance, f64 errorSlope) {
  if (!(errorSlope >= 0.0) || !std::isfinite(errorSlope) || !std::isfinite(distance)) return 0U;
  return selectMeshLodByErrorTolerance(set, errorSlope * distance);
}

namespace {
bool cacheOptionsValid(const MeshLodCacheOptions& options) {
  return options.baseCellSize > 0.0 && std::isfinite(options.baseCellSize) &&
         options.cellSizeFactor > 1.0 && std::isfinite(options.cellSizeFactor) &&
         options.maxAdditionalLevels >= 1 && options.maxAdditionalLevels <= 8 &&
         options.errorSlope >= 0.0 && std::isfinite(options.errorSlope);
}
}  // namespace

MeshLodCache::MeshLodCache(const MeshLodCacheOptions& options) : options_(options) {}

MeshLodSelection MeshLodCache::select(const MeshData& source, f64 distance) {
  ++stats_.selectionCalls;
  stats_.sourceTriangles += static_cast<usize>(source.triangleCount());
  const MeshLodSelection result = [&]() -> MeshLodSelection {
    MeshLodSelection fallback;
    fallback.mesh = &source;
    if (!cacheOptionsValid(options_)) return fallback;
    if (!std::isfinite(distance) || !(distance > 0.0)) return fallback;
    if (failed_.find(&source) != failed_.end()) return fallback;
    auto found = sets_.find(&source);
    if (found == sets_.end()) {
      MeshLodSetOptions setOptions;
      setOptions.baseCellSize = options_.baseCellSize;
      setOptions.cellSizeFactor = options_.cellSizeFactor;
      setOptions.maxAdditionalLevels = options_.maxAdditionalLevels;
      setOptions.maxVerticesPerLevel = options_.maxVerticesPerLevel;
      MeshLodSet built;
      if (generateMeshLodSet(source, setOptions, built) != MeshLodSetStatus::Generated) {
        failed_.emplace(&source, true);
        ++stats_.failedMeshes;
        return fallback;
      }
      ++stats_.setsBuilt;
      found = sets_.emplace(&source, std::move(built)).first;
    }
    const MeshLodSet& set = found->second;
    const usize index = selectMeshLodByDistance(set, distance, options_.errorSlope);
    if (index == 0U) return fallback;  // level 0 is the source itself
    MeshLodSelection selection;
    selection.mesh = &set.levels[index].mesh;
    selection.positionErrorBound = set.levels[index].positionErrorBound;
    selection.levelIndex = index;
    selection.usedLevel = true;
    return selection;
  }();
  stats_.selectedTriangles += static_cast<usize>(result.mesh->triangleCount());
  if (result.usedLevel) ++stats_.levelSelections;
  return result;
}

void MeshLodCache::clear() {
  sets_.clear();
  failed_.clear();
  stats_ = MeshLodCacheStats{};
}

}  // namespace kimia
