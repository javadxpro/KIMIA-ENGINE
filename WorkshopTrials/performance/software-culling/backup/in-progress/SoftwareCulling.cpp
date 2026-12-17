#include <kimia/SoftwareCulling.h>
#include <kimia/Visibility.h>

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
}  // namespace

bool renderSoftwareWithSideCulling(const RenderScene& scene, i32 width, i32 height, const Vec3& clearColor,
                                   Image& out, SoftwareCullingStats& stats, std::string& error) {
  stats = SoftwareCullingStats{};
  stats.totalObjects = scene.objects.size();
  if (width <= 0 || height <= 0 || width > 8192 || height > 8192) {
    error = "software output dimensions must be between 1 and 8192";
    return false;
  }
  try {
    RenderScene visible = scene;
    visible.objects.clear();
    const Mat4 viewProjection = scene.projection * scene.view;
    const f64 guardX = 4.0 / static_cast<f64>(width);  // two output pixels in NDC
    const f64 guardY = 4.0 / static_cast<f64>(height);
    for (const RenderObject& object : scene.objects) {
      LocalBounds bounds;
      if (object.mesh == nullptr || !isAffine(object.model) || !calculateLocalBounds(*object.mesh, bounds)) {
        ++stats.uncertainObjects;
        visible.objects.push_back(object);
        continue;
      }
      const auto result = testClipSides(bounds, viewProjection * object.model, guardX, guardY);
      if (result == VisibilityResult::Outside) {
        ++stats.rejectedObjects;
      } else {
        if (result == VisibilityResult::Invalid) ++stats.uncertainObjects;
        visible.objects.push_back(object);
      }
    }
    Image frame;
    if (!renderSoftware(visible, width, height, clearColor, frame)) {
      error = "software render failed";
      return false;
    }
    out = std::move(frame);
    error.clear();
    return true;
  } catch (const std::bad_alloc&) {
    error = "software culling or rendering allocation failed";
  } catch (const std::length_error&) {
    error = "software culling or rendering allocation is too large";
  }
  return false;
}

}  // namespace kimia
