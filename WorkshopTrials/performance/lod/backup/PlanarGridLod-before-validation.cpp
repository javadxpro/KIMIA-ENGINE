#include <kimia/PlanarGridLod.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

namespace kimia {
namespace {
f64 coordinate(const Vec3& v, int axis) {
  return axis == 0 ? v.x : (axis == 1 ? v.y : v.z);
}
bool finite(const Vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
bool equal(const Vec3& a, const Vec3& b) { return a.x == b.x && a.y == b.y && a.z == b.z; }
bool finite(const Vec2& v) { return std::isfinite(v.x) && std::isfinite(v.y); }
bool equal(const Vec2& a, const Vec2& b) { return a.x == b.x && a.y == b.y; }

// Exactly one coordinate must differ. Equality here is intentional: this is a
// strictly recognized exact case, not a tolerance-based planarity guess.
int onlyDifferentAxis(const Vec3& a, const Vec3& b) {
  int axis = -1;
  for (int i = 0; i < 3; ++i) {
    if (coordinate(a, i) != coordinate(b, i)) {
      if (axis != -1) return -1;
      axis = i;
    }
  }
  return axis;
}

struct Cell {
  unsigned int firstMask = 0U;
  unsigned int count = 0U;
};
}  // namespace

PlanarGridLodStatus generatePlanarGridLod(const MeshData& source, MeshData& out, usize maxVertices) {
  using Status = PlanarGridLodStatus;
  if (&source == &out || !source.isValid()) return Status::InvalidInput;
  const usize n = source.positions.size();
  if (n > maxVertices) return Status::BudgetExceeded;
  if (n > static_cast<usize>(std::numeric_limits<u32>::max())) return Status::BudgetExceeded;
  if (n < 6U || !finite(source.positions[0]) || !finite(source.positions[1])) return Status::NotApplicable;

  for (usize i = 0; i < n; ++i) {
    if (!finite(source.positions[i]) || !finite(source.normals[i]) ||
        (!source.uvs.empty() && !finite(source.uvs[i]))) return Status::InvalidInput;
    if (!equal(source.normals[i], source.normals[0]) ||
        (!source.uvs.empty() && !equal(source.uvs[i], source.uvs[0]))) return Status::NotApplicable;
  }

  const Vec3 origin = source.positions[0];
  const int axisU = onlyDifferentAxis(origin, source.positions[1]);
  if (axisU < 0) return Status::NotApplicable;
  usize width = 1U;
  while (width < n) {
    bool sameRow = true;
    for (int axis = 0; axis < 3; ++axis) {
      if (axis != axisU && coordinate(source.positions[width], axis) != coordinate(origin, axis)) sameRow = false;
    }
    if (!sameRow) break;
    ++width;
  }
  if (width < 2U || width >= n || n % width != 0U) return Status::NotApplicable;
  const usize height = n / width;
  const int axisV = onlyDifferentAxis(origin, source.positions[width]);
  if (height < 2U || axisV < 0 || axisV == axisU) return Status::NotApplicable;
  const int fixedAxis = 3 - axisU - axisV;
  const bool increasingU = coordinate(source.positions[1], axisU) > coordinate(origin, axisU);
  const bool increasingV = coordinate(source.positions[width], axisV) > coordinate(origin, axisV);
  for (usize x = 1U; x < width; ++x) {
    const f64 prev = coordinate(source.positions[x - 1U], axisU);
    const f64 next = coordinate(source.positions[x], axisU);
    if (increasingU ? next <= prev : next >= prev) return Status::NotApplicable;
  }
  for (usize y = 1U; y < height; ++y) {
    const f64 prev = coordinate(source.positions[(y - 1U) * width], axisV);
    const f64 next = coordinate(source.positions[y * width], axisV);
    if (increasingV ? next <= prev : next >= prev) return Status::NotApplicable;
  }
  for (usize y = 0U; y < height; ++y) {
    for (usize x = 0U; x < width; ++x) {
      const Vec3& vertex = source.positions[y * width + x];
      if (coordinate(vertex, axisU) != coordinate(source.positions[x], axisU) ||
          coordinate(vertex, axisV) != coordinate(source.positions[y * width], axisV) ||
          coordinate(vertex, fixedAxis) != coordinate(origin, fixedAxis)) return Status::NotApplicable;
    }
  }
  const usize cellCount = (width - 1U) * (height - 1U);  // <= n
  if (cellCount > std::numeric_limits<usize>::max() / 6U || source.indices.size() != cellCount * 6U) {
    return Status::NotApplicable;
  }
  std::vector<Cell> cells(cellCount);
  int winding = 0;
  for (usize triangle = 0; triangle < source.indices.size(); triangle += 3U) {
    std::array<usize, 3> xs{}, ys{};
    for (usize corner = 0; corner < 3U; ++corner) {
      const usize index = static_cast<usize>(source.indices[triangle + corner]);
      if (index >= n) return Status::InvalidInput;
      xs[corner] = index % width;
      ys[corner] = index / width;
    }
    const auto xmin = *std::min_element(xs.begin(), xs.end());
    const auto xmax = *std::max_element(xs.begin(), xs.end());
    const auto ymin = *std::min_element(ys.begin(), ys.end());
    const auto ymax = *std::max_element(ys.begin(), ys.end());
    if (xmax - xmin != 1U || ymax - ymin != 1U) return Status::NotApplicable;
    unsigned int mask = 0U;
    int px[3] = {}, py[3] = {};
    for (usize corner = 0; corner < 3U; ++corner) {
      px[corner] = static_cast<int>(xs[corner] - xmin);
      py[corner] = static_cast<int>(ys[corner] - ymin);
      const unsigned int bit = 1U << static_cast<unsigned int>(px[corner] + 2 * py[corner]);
      if ((mask & bit) != 0U) return Status::NotApplicable;
      mask |= bit;
    }
    const int area = (px[1] - px[0]) * (py[2] - py[0]) - (py[1] - py[0]) * (px[2] - px[0]);
    if (area == 0 || (winding != 0 && winding != area)) return Status::NotApplicable;
    winding = area;
    Cell& cell = cells[ymin * (width - 1U) + xmin];
    if (cell.count == 0U) cell.firstMask = mask;
    else if (cell.count == 1U) {
      const unsigned int diff = cell.firstMask ^ mask;
      if (diff != 6U && diff != 9U) return Status::NotApplicable;
    } else {
      return Status::NotApplicable;
    }
    ++cell.count;
  }
  for (const Cell& cell : cells) if (cell.count != 2U) return Status::NotApplicable;

  MeshData result;
  result.name = source.name;
  result.materialName = source.materialName;
  const usize corners[4] = {0U, width - 1U, (height - 1U) * width, n - 1U};
  for (usize corner : corners) {
    result.positions.push_back(source.positions[corner]);
    result.normals.push_back(source.normals[corner]);
    if (!source.uvs.empty()) result.uvs.push_back(source.uvs[corner]);
  }
  result.indices = winding > 0 ? std::vector<u32>{0U, 1U, 3U, 0U, 3U, 2U}
                               : std::vector<u32>{0U, 3U, 1U, 0U, 2U, 3U};
  out = std::move(result);
  return Status::Generated;
}

}  // namespace kimia
