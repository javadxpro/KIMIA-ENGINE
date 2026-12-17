#include <kimia/SoftwareCulling.h>
#include <kimia/JobSystem.h>
#include <kimia/Visibility.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <stdexcept>
#include <utility>

namespace kimia {
namespace {
// The software rasterizer transforms model-space Vec3 to Vec3, discarding
// model w. The combined clip matrix matches that path only for affine models.
bool isAffine(const Mat4& m) {
  return m.at(0, 3) == 0.0 && m.at(1, 3) == 0.0 && m.at(2, 3) == 0.0 && m.at(3, 3) == 1.0;
}

// Bound the magnitudes of all intermediate multiply-adds, without relying on
// cancellation in a precomposed matrix. Overflow becomes Invalid/fail-open.
f64 compositionAllowance(const LocalBounds& b, const Mat4& model, const Mat4& view, const Mat4& projection) {
  f64 v[4] = {std::max(std::abs(b.min.x), std::abs(b.max.x)),
              std::max(std::abs(b.min.y), std::abs(b.max.y)),
              std::max(std::abs(b.min.z), std::abs(b.max.z)), 1.0};
  for (const Mat4* matrix : {&model, &view, &projection}) {
    f64 next[4] = {};
    for (i32 row = 0; row < 4; ++row) {
      for (i32 col = 0; col < 4; ++col) next[row] += std::abs(matrix->at(col, row)) * v[col];
    }
    for (i32 i = 0; i < 4; ++i) {
      if (!std::isfinite(next[i])) return std::numeric_limits<f64>::infinity();
      v[i] = next[i];
    }
  }
  const f64 magnitude = std::max({1.0, v[0], v[1], v[2], v[3]});
  return magnitude * (128.0 * std::numeric_limits<f64>::epsilon());
}

VisibilityResult classify(const RenderObject& object, const RenderScene& scene, const Mat4& viewProjection,
                          f64 guardX, f64 guardY) {
  LocalBounds bounds;
  if (object.mesh == nullptr || !isAffine(object.model) || !calculateLocalBounds(*object.mesh, bounds)) {
    return VisibilityResult::Invalid;
  }
  const f64 allowance = compositionAllowance(bounds, object.model, scene.view, scene.projection);
  return testClipSides(bounds, viewProjection * object.model, guardX, guardY, allowance);
}

bool filterCulled(const RenderScene& scene, i32 width, i32 height, JobSystem* jobs,
                  RenderScene& visible, SoftwareCullingStats& stats, std::string& error) {
  stats = SoftwareCullingStats{};
  stats.totalObjects = scene.objects.size();
  if (width <= 0 || height <= 0 || width > 8192 || height > 8192) {
    error = "software output dimensions must be between 1 and 8192";
    return false;
  }
  try {
    RenderScene filtered = scene;
    filtered.objects.clear();
    const Mat4 viewProjection = scene.projection * scene.view;
    const f64 guardX = 4.0 / static_cast<f64>(width);  // two output pixels in NDC
    const f64 guardY = 4.0 / static_cast<f64>(height);
    std::vector<VisibilityResult> classifications;
    if (jobs != nullptr) {
      classifications.resize(scene.objects.size());
      jobs->parallelFor(scene.objects.size(), [&](usize index) {
        classifications[index] = classify(scene.objects[index], scene, viewProjection, guardX, guardY);
      });
    }
    for (usize index = 0; index < scene.objects.size(); ++index) {
      const RenderObject& object = scene.objects[index];
      const auto result = jobs != nullptr ? classifications[index] : classify(object, scene, viewProjection, guardX, guardY);
      if (result == VisibilityResult::Outside) {
        ++stats.rejectedObjects;
      } else {
        if (result == VisibilityResult::Invalid) ++stats.uncertainObjects;
        filtered.objects.push_back(object);
      }
    }
    visible = std::move(filtered);
    error.clear();
    return true;
  } catch (const std::bad_alloc&) {
    error = "software culling allocation failed";
  } catch (const std::length_error&) {
    error = "software culling allocation is too large";
  }
  return false;
}

bool renderCulled(const RenderScene& scene, i32 width, i32 height, const Vec3& clearColor, JobSystem* jobs,
                  Image& out, SoftwareCullingStats& stats, std::string& error) {
  RenderScene filtered;
  if (!filterCulled(scene, width, height, jobs, filtered, stats, error)) return false;
  try {
    Image frame;
    if (!renderSoftware(filtered, width, height, clearColor, frame)) {
      error = "software render failed";
      return false;
    }
    out = std::move(frame);
    error.clear();
    return true;
  } catch (const std::bad_alloc&) {
    error = "software rendering allocation failed";
  } catch (const std::length_error&) {
    error = "software rendering allocation is too large";
  }
  return false;
}
}  // namespace

bool renderSoftwareWithSideCulling(const RenderScene& scene, i32 width, i32 height, const Vec3& clearColor,
                                   Image& out, SoftwareCullingStats& stats, std::string& error) {
  return renderCulled(scene, width, height, clearColor, nullptr, out, stats, error);
}

bool renderSoftwareWithParallelSideCulling(const RenderScene& scene, i32 width, i32 height, const Vec3& clearColor,
                                           JobSystem& jobs, Image& out, SoftwareCullingStats& stats,
                                           std::string& error) {
  return renderCulled(scene, width, height, clearColor, &jobs, out, stats, error);
}

bool filterSoftwareSceneSideCulling(const RenderScene& scene, i32 width, i32 height,
                                    RenderScene& visible, SoftwareCullingStats& stats, std::string& error) {
  return filterCulled(scene, width, height, nullptr, visible, stats, error);
}

bool filterSoftwareSceneSideCulling(const RenderScene& scene, i32 width, i32 height, JobSystem& jobs,
                                    RenderScene& visible, SoftwareCullingStats& stats, std::string& error) {
  return filterCulled(scene, width, height, &jobs, visible, stats, error);
}

}  // namespace kimia
