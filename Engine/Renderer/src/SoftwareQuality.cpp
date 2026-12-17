#include <kimia/SoftwareQuality.h>

#include <kimia/ColorPipeline.h>
#include <kimia/EdgeSmooth.h>
#include <kimia/SoftwareCulling.h>

#include <array>
#include <limits>
#include <new>
#include <stdexcept>
#include <utility>

namespace kimia {

bool renderSoftwareSupersampled2x(const RenderScene& scene, i32 width, i32 height,
                                  const Vec3& clearColor, usize maxPixelBufferBytes,
                                  Image& out, std::string& error) {
  if (width <= 0 || height <= 0 || width > 4096 || height > 4096) {
    error = "supersampling output dimensions must be between 1 and 4096";
    return false;
  }
  const usize w = static_cast<usize>(width);
  const usize h = static_cast<usize>(height);
  // Four high-resolution RGB pixels and four f64 depth values, plus one
  // output RGB pixel. Checked even on 32-bit hosts before multiplying.
  constexpr usize bytesPerPixel = 4U * (3U + sizeof(f64)) + 3U;
  const usize max = std::numeric_limits<usize>::max();
  if (w > max / h || w * h > max / bytesPerPixel || w * h * bytesPerPixel > maxPixelBufferBytes) {
    error = "supersampling pixel buffers exceed budget";
    return false;
  }
  try {
    Image high;
    if (!renderSoftware(scene, width * 2, height * 2, clearColor, high)) {
      error = "supersampled software render failed";
      return false;
    }
    Image result;
    result.width = width;
    result.height = height;
    result.channels = 3;
    result.pixels.resize(w * h * 3U);
    std::array<f64, 256> decode{};
    for (usize i = 0; i < decode.size(); ++i) decode[i] = srgbDecode(static_cast<f64>(i) / 255.0);
    for (i32 y = 0; y < height; ++y) {
      for (i32 x = 0; x < width; ++x) {
        const u8* p00 = high.at(2 * x, 2 * y);
        const u8* p10 = high.at(2 * x + 1, 2 * y);
        const u8* p01 = high.at(2 * x, 2 * y + 1);
        const u8* p11 = high.at(2 * x + 1, 2 * y + 1);
        u8* dest = result.at(x, y);
        for (i32 c = 0; c < 3; ++c) {
          // Flat regions need no transfer functions. Besides avoiding a pow
          // per channel, this preserves constant byte values exactly.
          if (p00[c] == p10[c] && p00[c] == p01[c] && p00[c] == p11[c]) {
            dest[c] = p00[c];
          } else {
            const f64 linear = (decode[p00[c]] + decode[p10[c]] + decode[p01[c]] + decode[p11[c]]) * 0.25;
            dest[c] = static_cast<u8>(srgbEncode(linear) * 255.0 + 0.5);
          }
        }
      }
    }
    out = std::move(result);
    error.clear();
    return true;
  } catch (const std::bad_alloc&) {
    error = "supersampling allocation failed";
    return false;
  } catch (const std::length_error&) {
    error = "supersampling allocation is too large";
    return false;
  }
}

namespace {

bool renderNativeBounded(const RenderScene& scene, i32 width, i32 height, const Vec3& clearColor,
                         usize budget, Image& out, std::string& error) {
  if (width <= 0 || height <= 0 || width > 8192 || height > 8192) {
    error = "native output dimensions must be between 1 and 8192";
    return false;
  }
  const usize w = static_cast<usize>(width);
  const usize h = static_cast<usize>(height);
  constexpr usize bytesPerPixel = 3U + sizeof(f64);
  const usize max = std::numeric_limits<usize>::max();
  if (w > max / h || w * h > max / bytesPerPixel || w * h * bytesPerPixel > budget) {
    error = "native pixel buffers exceed budget";
    return false;
  }
  try {
    Image frame;
    if (!renderSoftware(scene, width, height, clearColor, frame)) {
      error = "native software render failed";
      return false;
    }
    out = std::move(frame);
    error.clear();
    return true;
  } catch (const std::bad_alloc&) {
    error = "native software allocation failed";
  } catch (const std::length_error&) {
    error = "native software allocation is too large";
  }
  return false;
}

}  // namespace

bool renderSoftwareWithQuality(const RenderScene& scene, i32 width, i32 height, const Vec3& clearColor,
                               const SoftwareQualityRequest& request, Image& out, SoftwareQualityStatus& status) {
  status = SoftwareQualityStatus{};
  status.requested = request.mode;
  if (request.mode != SoftwareAAMode::Native && request.mode != SoftwareAAMode::Supersample2x) {
    status.reason = "unknown or unavailable software AA mode";
    return false;
  }
  if (!(request.edgeSmoothStrength >= 0.0f && request.edgeSmoothStrength <= 1.0f)) {
    status.reason = "edgeSmoothStrength must be in 0..1";
    return false;
  }
  const RenderScene* effective = &scene;
  RenderScene filtered;
  if (request.culling != SoftwareCullingMode::Off) {
    SoftwareCullingStats cullStats;
    std::string cullError;
    bool filteredOk = false;
    if (request.culling == SoftwareCullingMode::SideCulling) {
      filteredOk = filterSoftwareSceneSideCulling(scene, width, height, filtered, cullStats, cullError);
    } else if (request.culling == SoftwareCullingMode::ParallelSideCulling) {
      if (request.jobs == nullptr) {
        status.reason = "parallel side culling requires a job system";
        return false;
      }
      filteredOk =
          filterSoftwareSceneSideCulling(scene, width, height, *request.jobs, filtered, cullStats, cullError);
    } else {
      status.reason = "unknown software culling mode";
      return false;
    }
    if (!filteredOk) {
      status.reason = "software culling failed: " + cullError;
      return false;
    }
    effective = &filtered;
    status.activeCulling = request.culling;
    status.culledObjects = cullStats.rejectedObjects;
    status.uncertainObjects = cullStats.uncertainObjects;
  }
  RenderScene lodded;
  if (request.lodSelector != nullptr && request.lodChains != nullptr) {
    usize replacements = 0;
    std::string lodError;
    if (!request.lodSelector->selectForScene(*effective, *request.lodChains, lodded,
                                            replacements, lodError)) {
      status.reason = "lod selection failed: " + lodError;
      return false;
    }
    effective = &lodded;
    status.lodReplacements = replacements;
  }
  Image frame;
  if (request.mode == SoftwareAAMode::Supersample2x) {
    std::string ssaaError;
    if (renderSoftwareSupersampled2x(*effective, width, height, clearColor, request.maxPixelBufferBytes, frame,
                                    ssaaError)) {
      status.active = SoftwareAAMode::Supersample2x;
    } else {
      status.reason = ssaaError;
      if (!request.allowNativeFallback) return false;
      std::string nativeError;
      if (!renderNativeBounded(*effective, width, height, clearColor, request.maxPixelBufferBytes, frame,
                               nativeError)) {
        status.reason += "; native fallback failed: " + nativeError;
        return false;
      }
      status.active = SoftwareAAMode::Native;
      status.usedFallback = true;
    }
  } else if (!renderNativeBounded(*effective, width, height, clearColor, request.maxPixelBufferBytes, frame,
                                  status.reason)) {
    return false;
  } else {
    status.active = SoftwareAAMode::Native;
  }

  // Optional EdgeSmooth post-pass on the resolved frame (strength 0 never
  // runs and leaves the frame byte-for-byte on the previous path).
  Image resolved = std::move(frame);
  if (request.edgeSmoothStrength > 0.0f) {
    EdgeSmoothOptions smooth;
    smooth.strength = request.edgeSmoothStrength;
    smooth.lumaThreshold = request.edgeSmoothThreshold;
    Image smoothed;
    std::string smoothError;
    if (!smoothEdges(resolved, smooth, resolved.pixels.size(), smoothed, smoothError)) {
      status.reason = "edge smooth post-pass failed: " + smoothError;
      return false;
    }
    resolved = std::move(smoothed);
    status.edgeSmoothApplied = true;
  }
  out = std::move(resolved);
  return true;
}

}  // namespace kimia
