#include <kimia/Visibility.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace kimia {
namespace {
bool finiteVec(const Vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
}  // namespace

bool calculateLocalBounds(const MeshData& mesh, LocalBounds& out) {
  if (mesh.positions.empty() || !finiteVec(mesh.positions.front())) return false;
  LocalBounds result{mesh.positions.front(), mesh.positions.front()};
  for (const Vec3& v : mesh.positions) {
    if (!finiteVec(v)) return false;
    result.min.x = std::min(result.min.x, v.x);
    result.min.y = std::min(result.min.y, v.y);
    result.min.z = std::min(result.min.z, v.z);
    result.max.x = std::max(result.max.x, v.x);
    result.max.y = std::max(result.max.y, v.y);
    result.max.z = std::max(result.max.z, v.z);
  }
  out = result;
  return true;
}

VisibilityResult testClipFrustum(const LocalBounds& bounds, const Mat4& matrix, ClipDepthRange depthRange) {
  if (!finiteVec(bounds.min) || !finiteVec(bounds.max) || bounds.min.x > bounds.max.x ||
      bounds.min.y > bounds.max.y || bounds.min.z > bounds.max.z ||
      (depthRange != ClipDepthRange::MinusOneToOne && depthRange != ClipDepthRange::ZeroToOne)) {
    return VisibilityResult::Invalid;
  }
  for (f64 value : matrix.m_) {
    if (!std::isfinite(value)) return VisibilityResult::Invalid;
  }
  std::array<bool, 6> allOutside = {true, true, true, true, true, true};
  for (i32 i = 0; i < 8; ++i) {
    const Vec4 p{(i & 1) != 0 ? bounds.max.x : bounds.min.x,
                 (i & 2) != 0 ? bounds.max.y : bounds.min.y,
                 (i & 4) != 0 ? bounds.max.z : bounds.min.z, 1.0};
    const Vec4 c = matrix * p;
    if (!std::isfinite(c.x) || !std::isfinite(c.y) || !std::isfinite(c.z) || !std::isfinite(c.w)) {
      return VisibilityResult::Invalid;
    }
    // Tolerance accounts for round-off of the four matrix-vector products,
    // including cancellation, and errs toward keeping the object.
    const f64 coords[4] = {p.x, p.y, p.z, p.w};
    f64 sumAbs = 0.0;
    for (i32 col = 0; col < 4; ++col) {
      for (i32 row = 0; row < 4; ++row) sumAbs += std::abs(matrix.at(col, row) * coords[col]);
    }
    if (!std::isfinite(sumAbs)) return VisibilityResult::Invalid;
    const f64 tolerance = 64.0 * std::numeric_limits<f64>::epsilon() * std::max(1.0, sumAbs);
    const f64 planes[6] = {c.w + c.x, c.w - c.x, c.w + c.y, c.w - c.y,
                           depthRange == ClipDepthRange::MinusOneToOne ? c.w + c.z : c.z, c.w - c.z};
    for (usize plane = 0; plane < allOutside.size(); ++plane) {
      if (!std::isfinite(planes[plane])) return VisibilityResult::Invalid;
      if (planes[plane] >= -tolerance) allOutside[plane] = false;
    }
  }
  for (bool outside : allOutside) {
    if (outside) return VisibilityResult::Outside;
  }
  return VisibilityResult::MaybeVisible;
}

VisibilityResult testClipSides(const LocalBounds& bounds, const Mat4& matrix, f64 guardX, f64 guardY,
                               f64 extraTolerance) {
  if (!finiteVec(bounds.min) || !finiteVec(bounds.max) || bounds.min.x > bounds.max.x ||
      bounds.min.y > bounds.max.y || bounds.min.z > bounds.max.z || !std::isfinite(guardX) ||
      !std::isfinite(guardY) || !std::isfinite(extraTolerance) || extraTolerance < 0.0 ||
      guardX < 0.0 || guardY < 0.0 || guardX > 4.0 || guardY > 4.0) {
    return VisibilityResult::Invalid;
  }
  for (const f64 v : matrix.m_) if (!std::isfinite(v)) return VisibilityResult::Invalid;
  std::array<bool, 4> outside{true, true, true, true};
  for (i32 i = 0; i < 8; ++i) {
    const Vec4 p{(i & 1) != 0 ? bounds.max.x : bounds.min.x,
                 (i & 2) != 0 ? bounds.max.y : bounds.min.y,
                 (i & 4) != 0 ? bounds.max.z : bounds.min.z, 1.0};
    const Vec4 c = matrix * p;
    if (!std::isfinite(c.x) || !std::isfinite(c.y) || !std::isfinite(c.z) || !std::isfinite(c.w)) {
      return VisibilityResult::Invalid;
    }
    const f64 coords[4] = {p.x, p.y, p.z, p.w};
    f64 sumAbs = 0.0;
    for (i32 col = 0; col < 4; ++col) {
      for (i32 row = 0; row < 4; ++row) sumAbs += std::abs(matrix.at(col, row) * coords[col]);
    }
    if (!std::isfinite(sumAbs)) return VisibilityResult::Invalid;
    const f64 tolerance = (128.0 * std::numeric_limits<f64>::epsilon() * std::max(1.0, sumAbs) +
                           2.0 * extraTolerance) * (1.0 + std::max(guardX, guardY));
    if (!std::isfinite(tolerance)) return VisibilityResult::Invalid;
    // A box crossing w=0 can be affected by clipping; never cull it here.
    if (c.w <= tolerance) return VisibilityResult::MaybeVisible;
    const f64 planes[4] = {(1.0 + guardX) * c.w + c.x, (1.0 + guardX) * c.w - c.x,
                           (1.0 + guardY) * c.w + c.y, (1.0 + guardY) * c.w - c.y};
    for (usize plane = 0; plane < outside.size(); ++plane) {
      if (!std::isfinite(planes[plane])) return VisibilityResult::Invalid;
      if (planes[plane] >= -tolerance) outside[plane] = false;
    }
  }
  for (bool rejected : outside) if (rejected) return VisibilityResult::Outside;
  return VisibilityResult::MaybeVisible;
}

}  // namespace kimia
