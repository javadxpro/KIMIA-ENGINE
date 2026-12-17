#include "kimia/MeshDetail.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <new>
#include <utility>
#include <vector>

namespace kimia {
namespace {

constexpr usize kMaxVertices = 4194304U;   // 4M
constexpr usize kMaxIndices = 12582912U;   // 4M triangles

bool validateMesh(const MeshData& mesh, std::string& error) {
  if (mesh.positions.empty()) {
    error = "mesh has no vertices";
    return false;
  }
  if (mesh.positions.size() != mesh.normals.size()) {
    error = "positions/normals count mismatch";
    return false;
  }
  if (!mesh.uvs.empty() && mesh.uvs.size() != mesh.positions.size()) {
    error = "uvs count mismatch";
    return false;
  }
  if (mesh.indices.empty() || (mesh.indices.size() % 3U) != 0U) {
    error = "indices must form triangles";
    return false;
  }
  if (mesh.positions.size() > kMaxVertices || mesh.indices.size() > kMaxIndices) {
    error = "mesh too large";
    return false;
  }
  for (const Vec3& v : mesh.positions) {
    if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z)) {
      error = "nonfinite vertex";
      return false;
    }
  }
  for (const Vec3& n : mesh.normals) {
    if (!std::isfinite(n.x) || !std::isfinite(n.y) || !std::isfinite(n.z)) {
      error = "nonfinite normal";
      return false;
    }
  }
  for (const u32 index : mesh.indices) {
    if (static_cast<usize>(index) >= mesh.positions.size()) {
      error = "index out of range";
      return false;
    }
  }
  return true;
}

bool nonnegativeFinite(f64 value, f64 cap) {
  return std::isfinite(value) && value >= 0.0 && value <= cap;
}

bool positiveFinite(f64 value, f64 cap) {
  return std::isfinite(value) && value > 0.0 && value <= cap;
}

// ---- deterministic value noise ----

u32 hashCell(i32 x, i32 y, i32 z, u32 seed) {
  u32 h = seed;
  h ^= static_cast<u32>(x) * 0x8da6b343u;
  h ^= static_cast<u32>(y) * 0xd8163841u;
  h ^= static_cast<u32>(z) * 0xcb1ab31fu;
  h ^= h >> 13;
  h *= 0x9e3779b1u;
  h ^= h >> 16;
  return h;
}

f64 hashUnit(i32 x, i32 y, i32 z, u32 seed) {
  return static_cast<f64>(hashCell(x, y, z, seed)) / 4294967295.0;
}

f64 smoothstep01(f64 t) {
  const f64 clamped = std::min(std::max(t, 0.0), 1.0);
  return clamped * clamped * (3.0 - 2.0 * clamped);
}

f64 valueNoise(f64 x, f64 y, f64 z, u32 seed) {
  const f64 fx = std::floor(x);
  const f64 fy = std::floor(y);
  const f64 fz = std::floor(z);
  const i32 ix = static_cast<i32>(fx);
  const i32 iy = static_cast<i32>(fy);
  const i32 iz = static_cast<i32>(fz);
  const f64 tx = smoothstep01(x - fx);
  const f64 ty = smoothstep01(y - fy);
  const f64 tz = smoothstep01(z - fz);
  f64 corners[2][2][2];
  for (i32 dz = 0; dz < 2; ++dz) {
    for (i32 dy = 0; dy < 2; ++dy) {
      for (i32 dx = 0; dx < 2; ++dx) {
        corners[dz][dy][dx] = hashUnit(ix + dx, iy + dy, iz + dz, seed);
      }
    }
  }
  const f64 x00 = corners[0][0][0] + (corners[0][0][1] - corners[0][0][0]) * tx;
  const f64 x10 = corners[0][1][0] + (corners[0][1][1] - corners[0][1][0]) * tx;
  const f64 x01 = corners[1][0][0] + (corners[1][0][1] - corners[1][0][0]) * tx;
  const f64 x11 = corners[1][1][0] + (corners[1][1][1] - corners[1][1][0]) * tx;
  const f64 y0 = x00 + (x10 - x00) * ty;
  const f64 y1 = x01 + (x11 - x01) * ty;
  return y0 + (y1 - y0) * tz;
}

// fBm in [-1, 1].
f64 fbm(f64 x, f64 y, f64 z, u32 octaves, u32 seed) {
  f64 sum = 0.0;
  f64 amplitude = 0.5;
  f64 norm = 0.0;
  f64 frequency = 1.0;
  for (u32 octave = 0; octave < octaves; ++octave) {
    sum += (valueNoise(x * frequency, y * frequency, z * frequency, seed + octave * 17u) - 0.5) *
           2.0 * amplitude;
    norm += amplitude;
    amplitude *= 0.5;
    frequency *= 2.0;
  }
  return norm > 0.0 ? sum / norm : 0.0;
}

// Voronoi F2-F1 edge distance (small at cell boundaries = crack lines).
f64 voronoiEdgeDistance(f64 x, f64 y, f64 z, u32 seed) {
  const f64 fx = std::floor(x);
  const f64 fy = std::floor(y);
  const f64 fz = std::floor(z);
  const i32 ix = static_cast<i32>(fx);
  const i32 iy = static_cast<i32>(fy);
  const i32 iz = static_cast<i32>(fz);
  f64 f1 = 1e18;
  f64 f2 = 1e18;
  for (i32 dz = -1; dz <= 1; ++dz) {
    for (i32 dy = -1; dy <= 1; ++dy) {
      for (i32 dx = -1; dx <= 1; ++dx) {
        const i32 cx = ix + dx;
        const i32 cy = iy + dy;
        const i32 cz = iz + dz;
        const f64 px = static_cast<f64>(cx) + hashUnit(cx, cy, cz, seed);
        const f64 py = static_cast<f64>(cy) + hashUnit(cx, cy, cz, seed + 7u);
        const f64 pz = static_cast<f64>(cz) + hashUnit(cx, cy, cz, seed + 13u);
        const f64 ddx = px - x;
        const f64 ddy = py - y;
        const f64 ddz = pz - z;
        const f64 distance = std::sqrt(ddx * ddx + ddy * ddy + ddz * ddz);
        if (distance < f1) {
          f2 = f1;
          f1 = distance;
        } else if (distance < f2) {
          f2 = distance;
        }
      }
    }
  }
  return f2 - f1;
}

}  // namespace

bool tessellate(const MeshData& in, const TessellateOptions& options, MeshData& out,
                std::string& error) {
  error.clear();
  if (!validateMesh(in, error)) return false;
  if (options.levels < 1U || options.levels > 4U) {
    error = "tessellate: levels must be 1..4";
    return false;
  }

  MeshData current = in;
  for (u32 level = 0; level < options.levels; ++level) {
    MeshData next;
    next.materialName = current.materialName;
    std::map<std::pair<u32, u32>, u32> midpointIndex;
    next.positions = current.positions;
    next.normals = current.normals;
    next.uvs = current.uvs;

    auto midpoint = [&](u32 a, u32 b) -> u32 {
      const u32 lo = std::min(a, b);
      const u32 hi = std::max(a, b);
      const auto key = std::make_pair(lo, hi);
      const auto found = midpointIndex.find(key);
      if (found != midpointIndex.end()) return found->second;
      const Vec3 position = (current.positions[lo] + current.positions[hi]) * 0.5;
      const Vec3 normal = (current.normals[lo] + current.normals[hi]).normalized();
      const u32 index = static_cast<u32>(next.positions.size());
      next.positions.push_back(position);
      next.normals.push_back(normal);
      if (!current.uvs.empty()) {
        next.uvs.push_back((current.uvs[lo] + current.uvs[hi]) * 0.5);
      }
      midpointIndex.emplace(key, index);
      return index;
    };

    for (usize i = 0; i < current.indices.size(); i += 3U) {
      const u32 a = current.indices[i];
      const u32 b = current.indices[i + 1U];
      const u32 c = current.indices[i + 2U];
      const u32 ab = midpoint(a, b);
      const u32 bc = midpoint(b, c);
      const u32 ca = midpoint(c, a);
      next.indices.push_back(a); next.indices.push_back(ab); next.indices.push_back(ca);
      next.indices.push_back(ab); next.indices.push_back(b); next.indices.push_back(bc);
      next.indices.push_back(ca); next.indices.push_back(bc); next.indices.push_back(c);
      next.indices.push_back(ab); next.indices.push_back(bc); next.indices.push_back(ca);
    }
    if (next.positions.size() > kMaxVertices || next.indices.size() > kMaxIndices) {
      error = "tessellate: result too large";
      return false;
    }
    current = std::move(next);
  }
  out = std::move(current);
  error.clear();
  return true;
}

bool tessellate(const MeshData& in, u32 levels, MeshData& out, std::string& error) {
  TessellateOptions options;
  options.levels = levels;
  return tessellate(in, options, out, error);
}

bool addSurfaceDetail(const MeshData& in, const DetailOptions& options, MeshData& out,
                      std::string& error) {
  error.clear();
  if (!validateMesh(in, error)) return false;
  if (!nonnegativeFinite(options.grainAmplitude, 10.0) ||
      !positiveFinite(options.grainFrequency, 1000.0) || options.grainOctaves < 1U ||
      options.grainOctaves > 8U || !nonnegativeFinite(options.crackDepth, 10.0) ||
      !positiveFinite(options.crackWidth, 1.0) || !positiveFinite(options.crackScale, 100.0) ||
      !nonnegativeFinite(options.pitDepth, 10.0) || !positiveFinite(options.pitScale, 100.0)) {
    error = "addSurfaceDetail: option out of range";
    return false;
  }

  MeshData result = in;
  for (usize i = 0; i < result.positions.size(); ++i) {
    const Vec3 position = in.positions[i];
    const Vec3 normal = in.normals[i].normalized();

    // grain: fBm in [-1,1] scaled to amplitude
    const f64 grain =
        options.grainAmplitude *
        fbm(position.x * options.grainFrequency, position.y * options.grainFrequency,
            position.z * options.grainFrequency, options.grainOctaves, options.seed);

    // pits: low-frequency soft depressions
    const f64 pitField =
        smoothstep01(valueNoise(position.x * options.pitScale, position.y * options.pitScale,
                                position.z * options.pitScale, options.seed + 101u));
    const f64 pit = options.pitDepth * pitField * pitField;

    // cracks: grooves along Voronoi cell boundaries
    const f64 edgeDistance =
        voronoiEdgeDistance(position.x * options.crackScale, position.y * options.crackScale,
                            position.z * options.crackScale, options.seed + 211u);
    const f64 crackField = 1.0 - smoothstep01(edgeDistance / options.crackWidth);
    const f64 crack = options.crackDepth * crackField;

    const f64 offset = grain - pit - crack;
    result.positions[i] = position + normal * offset;
  }
  out = std::move(result);
  error.clear();
  return true;
}

}  // namespace kimia
