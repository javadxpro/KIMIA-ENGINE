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
                                       usize maxVertices) {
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
  out = std::move(tmp);
  return Status::Generated;
}

}  // namespace kimia
