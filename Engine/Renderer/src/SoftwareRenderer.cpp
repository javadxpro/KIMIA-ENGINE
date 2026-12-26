#include <kimia/CinePost.h>
#include <kimia/ColorPipeline.h>
#include <kimia/Pbr.h>
#include <kimia/Renderer.h>

#include "SoftwareClip.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace kimia {

namespace {

// Signed edge function in screen space.
f64 edge(f64 ax, f64 ay, f64 bx, f64 by, f64 px, f64 py) {
  return (px - ax) * (by - ay) - (py - ay) * (bx - ax);
}

struct Vertex {
  f64 x = 0.0;  // screen x (pixels)
  f64 y = 0.0;  // screen y (pixels)
  f64 clipZ = 0.0;
  f64 clipW = 1.0;
};

using software_detail::Corner;
using software_detail::ClippedTriangle;

// Nearest-neighbour sample, wrapping so a UV outside 0..1 tiles rather
// than smearing the edge pixel. Nearest rather than bilinear on purpose:
// this rasteriser runs on a phone CPU, and the art is pixel-art scale.
void sampleTexture(const Image& image, f64 u, f64 v, f64& r, f64& g, f64& b) {
  r = g = b = 1.0;
  if (image.width <= 0 || image.height <= 0 || image.channels < 3) return;
  f64 wrappedU = u - std::floor(u);
  f64 wrappedV = v - std::floor(v);
  i32 x = static_cast<i32>(wrappedU * static_cast<f64>(image.width));
  i32 y = static_cast<i32>(wrappedV * static_cast<f64>(image.height));
  if (x < 0) x = 0;
  if (y < 0) y = 0;
  if (x >= image.width) x = image.width - 1;
  if (y >= image.height) y = image.height - 1;
  const usize index = (static_cast<usize>(y) * static_cast<usize>(image.width) + static_cast<usize>(x)) *
                      static_cast<usize>(image.channels);
  if (index + 2U >= image.pixels.size()) return;
  // The image is sRGB-encoded; shading is linear, so decode first.
  r = srgbDecode(static_cast<f64>(image.pixels[index]) / 255.0);
  g = srgbDecode(static_cast<f64>(image.pixels[index + 1U]) / 255.0);
  b = srgbDecode(static_cast<f64>(image.pixels[index + 2U]) / 255.0);
}

// Raw sample WITHOUT the sRGB decode: normal-map data is linear vectors,
// and decoding it would bend every normal it carries.
void sampleTextureRaw(const Image& image, f64 u, f64 v, f64& r, f64& g, f64& b) {
  r = g = b = 1.0;
  if (image.width <= 0 || image.height <= 0 || image.channels < 3) return;
  f64 wrappedU = u - std::floor(u);
  f64 wrappedV = v - std::floor(v);
  i32 x = static_cast<i32>(wrappedU * static_cast<f64>(image.width));
  i32 y = static_cast<i32>(wrappedV * static_cast<f64>(image.height));
  if (x < 0) x = 0;
  if (y < 0) y = 0;
  if (x >= image.width) x = image.width - 1;
  if (y >= image.height) y = image.height - 1;
  const usize index = (static_cast<usize>(y) * static_cast<usize>(image.width) + static_cast<usize>(x)) *
                      static_cast<usize>(image.channels);
  if (index + 2U >= image.pixels.size()) return;
  r = static_cast<f64>(image.pixels[index]) / 255.0;
  g = static_cast<f64>(image.pixels[index + 1U]) / 255.0;
  b = static_cast<f64>(image.pixels[index + 2U]) / 255.0;
}

}  // namespace

bool renderSoftwareImpl(const RenderScene& scene, i32 width, i32 height, const Vec3& clearColor, Image& out,
                        SoftwareFrameBuffers* buffers, bool mirrorWinding);

bool renderSoftwareImpl(const RenderScene& scene, i32 width, i32 height, const Vec3& clearColor, Image& out,
                        SoftwareFrameBuffers* buffers, bool mirrorWinding) {
  if (width <= 0 || height <= 0 || width > 8192 || height > 8192) return false;

  out.width = width;
  out.height = height;
  out.channels = 3;
  out.pixels.assign(static_cast<usize>(width) * static_cast<usize>(height) * 3U, 0);
  std::vector<f64> zBuffer(static_cast<usize>(width) * static_cast<usize>(height), 1.0);

  // Background (sRGB-encoded clear color).
  const u8 clearR = unitToByte(srgbEncode(clearColor.x));
  const u8 clearG = unitToByte(srgbEncode(clearColor.y));
  const u8 clearB = unitToByte(srgbEncode(clearColor.z));
  for (i32 y = 0; y < height; ++y) {
    for (i32 x = 0; x < width; ++x) {
      u8* pixel = out.at(x, y);
      pixel[0] = clearR;
      pixel[1] = clearG;
      pixel[2] = clearB;
    }
  }

  // Near plane for clipping, recovered from a standard perspective matrix.
  f64 nearValue = 1e-3;
  bool useNearClip = false;
  if (std::abs(scene.projection.at(2, 3) + 1.0) < 1e-9) {
    const f64 denominator = scene.projection.at(2, 2) - 1.0;
    if (std::abs(denominator) > 1e-12) {
      const f64 nearPlane = scene.projection.at(3, 2) / denominator;
      if (nearPlane > 1e-4) {
        nearValue = nearPlane;
        useNearClip = true;
      }
    }
  }

  const Vec3 light = scene.lightDirection.normalized();
  const bool fogEnabled = scene.fogDensity > 0.0;

  // --- Cine pass state -------------------------------------------------------
  // Auxiliary buffers exist only when a post pass (or the caller) needs
  // them; with everything off this path is the pre-cine rasteriser.
  SoftwareFrameBuffers localBuffers;
  const bool postNeeded = scene.motionBlur || scene.ssao || scene.bloom;
  SoftwareFrameBuffers* buf = buffers != nullptr ? buffers : (postNeeded ? &localBuffers : nullptr);
  if (buf != nullptr) {
    const usize pixelCount = static_cast<usize>(width) * static_cast<usize>(height);
    buf->depth.assign(pixelCount, 1.0);
    buf->velocity.assign(pixelCount, Vec2{0.0, 0.0});
    buf->excess.assign(pixelCount, Vec3{0.0, 0.0, 0.0});
  }
  const bool cineNoise = scene.proceduralNoise > 0.0;

  // Software shadow map (item 5): one orthographic depth render from the
  // sun using the same scene bounds as the GL path, PCF-filtered below.
  constexpr i32 kShadowMapSize = 1024;
  const bool shadowOn = scene.softwareShadows;
  std::vector<f64> shadowMap;
  Mat4 lightViewProj;
  if (shadowOn) {
    shadowMap.assign(static_cast<usize>(kShadowMapSize) * static_cast<usize>(kShadowMapSize), 2.0);
    lightViewProj = Renderer::shadowViewProjection(scene);
    const auto shadowTriangle = [&](const Vec3& a, const Vec3& b, const Vec3& c) {
      const Vec4 verts[3] = {lightViewProj * Vec4{a.x, a.y, a.z, 1.0},
                             lightViewProj * Vec4{b.x, b.y, b.z, 1.0},
                             lightViewProj * Vec4{c.x, c.y, c.z, 1.0}};
      f64 sx[3] = {0.0, 0.0, 0.0};
      f64 sy[3] = {0.0, 0.0, 0.0};
      f64 sd[3] = {0.0, 0.0, 0.0};
      for (usize k = 0; k < 3U; ++k) {
        if (verts[k].w <= 1e-9) return;
        sx[k] = (verts[k].x / verts[k].w * 0.5 + 0.5) * static_cast<f64>(kShadowMapSize);
        sy[k] = (1.0 - (verts[k].y / verts[k].w * 0.5 + 0.5)) * static_cast<f64>(kShadowMapSize);
        sd[k] = verts[k].z / verts[k].w * 0.5 + 0.5;
      }
      const f64 area = edge(sx[0], sy[0], sx[1], sy[1], sx[2], sy[2]);
      if (std::abs(area) < 1e-12) return;
      const f64 invArea = 1.0 / area;
      const i32 minX = std::max(0, static_cast<i32>(std::floor(std::min(std::min(sx[0], sx[1]), sx[2]))));
      const i32 maxX =
          std::min(kShadowMapSize - 1, static_cast<i32>(std::ceil(std::max(std::max(sx[0], sx[1]), sx[2]))));
      const i32 minY = std::max(0, static_cast<i32>(std::floor(std::min(std::min(sy[0], sy[1]), sy[2]))));
      const i32 maxY =
          std::min(kShadowMapSize - 1, static_cast<i32>(std::ceil(std::max(std::max(sy[0], sy[1]), sy[2]))));
      for (i32 y = minY; y <= maxY; ++y) {
        for (i32 x = minX; x <= maxX; ++x) {
          const f64 px = static_cast<f64>(x) + 0.5;
          const f64 py = static_cast<f64>(y) + 0.5;
          const f64 w0 = edge(sx[1], sy[1], sx[2], sy[2], px, py) * invArea;
          const f64 w1 = edge(sx[2], sy[2], sx[0], sy[0], px, py) * invArea;
          const f64 w2 = edge(sx[0], sy[0], sx[1], sy[1], px, py) * invArea;
          if (w0 < -1e-9 || w1 < -1e-9 || w2 < -1e-9) continue;
          const f64 depth = w0 * sd[0] + w1 * sd[1] + w2 * sd[2];
          f64& slot =
              shadowMap[static_cast<usize>(y) * static_cast<usize>(kShadowMapSize) + static_cast<usize>(x)];
          if (depth < slot) slot = depth;
        }
      }
    };
    for (const RenderObject& object : scene.objects) {
      if (object.alpha < 1.0 || object.mesh == nullptr || !object.mesh->isValid()) continue;
      const MeshData& mesh = *object.mesh;
      for (usize t = 0; t + 2U < mesh.indices.size(); t += 3U) {
        u32 i0 = mesh.indices[t];
        u32 i1 = mesh.indices[t + 1U];
        u32 i2 = mesh.indices[t + 2U];
        if (mirrorWinding) std::swap(i1, i2);
        shadowTriangle(object.model * mesh.positions[i0], object.model * mesh.positions[i1],
                       object.model * mesh.positions[i2]);
      }
    }
  }
  const auto shadowFactorAt = [&](const Vec3& world, const Vec3& normal) -> f64 {
    if (!shadowOn) return 1.0;
    const Vec4 clip = lightViewProj * Vec4{world.x, world.y, world.z, 1.0};
    if (clip.w <= 1e-9) return 1.0;
    const f64 nx = clip.x / clip.w;
    const f64 ny = clip.y / clip.w;
    const f64 nz = clip.z / clip.w;
    if (nx < -1.0 || nx > 1.0 || ny < -1.0 || ny > 1.0 || nz < -1.0 || nz > 1.0) return 1.0;
    const f64 fragDepth = nz * 0.5 + 0.5;
    const f64 shadowBias = 0.0012 + 0.004 * (1.0 - std::max(dot(normal, light * -1.0), 0.0));
    const i32 cx = static_cast<i32>(std::lround((nx * 0.5 + 0.5) * static_cast<f64>(kShadowMapSize - 1)));
    const i32 cy = static_cast<i32>(std::lround((1.0 - (ny * 0.5 + 0.5)) * static_cast<f64>(kShadowMapSize - 1)));
    const i32 stepTex = std::max(1, static_cast<i32>(std::round(scene.shadowSoftness)));
    f64 lit = 0.0;
    i32 taps = 0;
    for (i32 oy = -2; oy <= 2; ++oy) {
      for (i32 ox = -2; ox <= 2; ++ox) {
        const i32 tx = std::min(kShadowMapSize - 1, std::max(0, cx + ox * stepTex));
        const i32 ty = std::min(kShadowMapSize - 1, std::max(0, cy + oy * stepTex));
        const f64 occluder =
            shadowMap[static_cast<usize>(ty) * static_cast<usize>(kShadowMapSize) + static_cast<usize>(tx)];
        if (fragDepth - shadowBias <= occluder) lit += 1.0;
        ++taps;
      }
    }
    return taps > 0 ? lit / static_cast<f64>(taps) : 1.0;
  };

  // Planar reflection (item 8): render the mirrored world once; ground
  // fragments project into it below. The mirrored copy disables every
  // other cine feature so this stays a single extra render.
  Image reflectionImage;
  bool reflectionReady = false;
  Mat4 mirrorMatrix;
  if (scene.planarReflection) {
    const f64 planeY = scene.reflectionPlaneY;
    mirrorMatrix = Mat4::translation(Vec3{0.0, 2.0 * planeY, 0.0}) * Mat4::scaling(Vec3{1.0, -1.0, 1.0});
    RenderScene mirrored = scene;
    mirrored.planarReflection = false;
    mirrored.softwareShadows = false;
    // The reflection is blurred by roughness anyway: skip the
    // per-pixel noise/normal work in this throwaway pass.
    mirrored.proceduralNoise = 0.0;
    mirrored.normalDetail = 0.0;
    mirrored.motionBlur = false;
    mirrored.ssao = false;
    mirrored.bloom = false;
    mirrored.cameraPosition =
        Vec3{scene.cameraPosition.x, 2.0 * planeY - scene.cameraPosition.y, scene.cameraPosition.z};
    for (RenderObject& object : mirrored.objects) {
      object.model = mirrorMatrix * object.model;
      object.reflectivity = 0.0;
      object.velocity = Vec3{0.0, 0.0, 0.0};
    }
    reflectionReady = renderSoftwareImpl(mirrored, width, height, clearColor, reflectionImage, nullptr, true);
  }

  // Rasterize one object. `blend` draws a translucent surface over the
  // pixels already there (no depth write) so glass and smoke stack.
  auto rasterizeObject = [&](const RenderObject& object, bool blend) {
    if (object.mesh == nullptr || !object.mesh->isValid()) return;
    const MeshData& mesh = *object.mesh;
    for (usize t = 0; t + 2U < mesh.indices.size(); t += 3U) {
      u32 i0 = mesh.indices[t];
      u32 i1 = mesh.indices[t + 1U];
      u32 i2 = mesh.indices[t + 2U];
      // Mirroring the world flips every winding; swap so the reflected
      // render keeps its outward faces (see the planar reflection pass).
      if (mirrorWinding) std::swap(i1, i2);
      Vec3 w0 = object.model * mesh.positions[i0];
      Vec3 w1 = object.model * mesh.positions[i1];
      Vec3 w2 = object.model * mesh.positions[i2];
      if (object.wind > 0.0) {
        // Wind sway (doc 5.10): flags and palm crowns travel, bases hold.
        w0 += kimia::windOffsetAt(w0, scene.timeSeconds, object.wind);
        w1 += windOffsetAt(w1, scene.timeSeconds, object.wind);
        w2 += windOffsetAt(w2, scene.timeSeconds, object.wind);
      }

      // Flat shading with the world-space face normal.
      Vec3 normal = kimia::cross(w1 - w0, w2 - w0);
      if (normal.lengthSquared() < 1e-24) continue;
      normal = normal.normalized();
      if (kimia::dot(normal, w0 - scene.cameraPosition) > 0.0) continue;  // backface

      // UVs travel with the corners so texturing survives near-plane
      // clipping. A mesh without UVs textures as a flat colour.
      const bool textured = object.texture != nullptr && mesh.uvs.size() == mesh.positions.size();
      const Vec2 uv0 = textured ? mesh.uvs[i0] : Vec2{0.0, 0.0};
      const Vec2 uv1 = textured ? mesh.uvs[i1] : Vec2{0.0, 0.0};
      const Vec2 uv2 = textured ? mesh.uvs[i2] : Vec2{0.0, 0.0};

      // Tangent basis of this triangle (item 2), from the UV Jacobian:
      // T and B span the texture plane in world space so per-pixel
      // normal detail can tilt the face normal along the texture.
      Vec3 tangentT{1.0, 0.0, 0.0};
      Vec3 tangentB{0.0, 0.0, 1.0};
      bool hasTangent = false;
      if (textured) {
        const Vec3 edge1 = w1 - w0;
        const Vec3 edge2 = w2 - w0;
        const f64 du1 = uv1.x - uv0.x;
        const f64 dv1 = uv1.y - uv0.y;
        const f64 du2 = uv2.x - uv0.x;
        const f64 dv2 = uv2.y - uv0.y;
        const f64 det = du1 * dv2 - du2 * dv1;
        if (std::abs(det) > 1e-12) {
          const Vec3 tRaw = (edge1 * dv2 - edge2 * dv1) * (1.0 / det);
          const Vec3 bRaw = (edge2 * du1 - edge1 * du2) * (1.0 / det);
          if (tRaw.lengthSquared() > 1e-18 && bRaw.lengthSquared() > 1e-18) {
            tangentT = tRaw.normalized();
            tangentB = bRaw.normalized();
            hasTangent = true;
          }
        }
      }

      ClippedTriangle clipped;
      const Corner view0{scene.view * Vec4{w0.x, w0.y, w0.z, 1.0}, uv0};
      const Corner view1{scene.view * Vec4{w1.x, w1.y, w1.z, 1.0}, uv1};
      const Corner view2{scene.view * Vec4{w2.x, w2.y, w2.z, 1.0}, uv2};
      if (useNearClip) {
        clipped = software_detail::clipNear(view0, view1, view2, nearValue);
      } else {
        clipped.corners = {view0, view1, view2, Corner{}};
        clipped.count = 3U;
      }
      if (clipped.count < 3U) continue;  // entirely behind the camera

      // Cook-Torrance PBR. Flat shading samples the BRDF once per triangle
      // at its centroid (the flat-shaded stand-in for a per-pixel position);
      // the textured path re-runs the same lambda per pixel so the texture
      // pixel is the albedo the BRDF sees. Direct lighting is additive and
      // HDR: the tone mapper rolls the excess off. This mirrors the GL
      // shader's per-pixel version of the exact same BRDF.
      const Vec3 centroid = (w0 + w1 + w2) * (1.0 / 3.0);
      const Vec3 viewDir = (scene.cameraPosition - centroid).normalized();
      const usize lightCount =
          scene.pointLights.size() < kMaxPointLights ? scene.pointLights.size() : kMaxPointLights;
      auto lightSurface = [&](const Vec3& albedo, f64 roughness, const Vec3& surfNormal,
                              const Vec3& surfViewDir, f64 shadowF) {
        Vec3 lit = kimia::cookTorrance(albedo, roughness, object.metallic, surfNormal, surfViewDir,
                                       light * -1.0, scene.lightColor);
        lit.x *= shadowF;
        lit.y *= shadowF;
        lit.z *= shadowF;
        if (object.clearcoat > 0.0) {
          const Vec3 coat = kimia::clearcoatRadiance(object.clearcoat, roughness, surfNormal, surfViewDir,
                                                     light * -1.0, scene.lightColor);
          lit.x += coat.x * shadowF;
          lit.y += coat.y * shadowF;
          lit.z += coat.z * shadowF;
        }
        if (object.sheen > 0.0) {
          const Vec3 sh = kimia::sheenRadiance(object.sheen, albedo, surfNormal, surfViewDir,
                                               light * -1.0, scene.lightColor);
          lit.x += sh.x * shadowF;
          lit.y += sh.y * shadowF;
          lit.z += sh.z * shadowF;
        }
        if (object.subsurface > 0.0) {
          const Vec3 ss = kimia::sssRadiance(object.subsurface, albedo, object.metallic, surfNormal,
                                             surfViewDir, light * -1.0, scene.lightColor);
          lit.x += ss.x * shadowF;
          lit.y += ss.y * shadowF;
          lit.z += ss.z * shadowF;
        }
        if (scene.ambientGround.lengthSquared() > 0.0) {
          // Hemisphere bounce (doc 3.2): the ground colour uplights
          // shadow sides, the sky scalar fills the rest.
          const f64 up = 0.5 + 0.5 * surfNormal.y;
          lit.x += albedo.x * (scene.ambientGround.x + (scene.ambient - scene.ambientGround.x) * up);
          lit.y += albedo.y * (scene.ambientGround.y + (scene.ambient - scene.ambientGround.y) * up);
          lit.z += albedo.z * (scene.ambientGround.z + (scene.ambient - scene.ambientGround.z) * up);
        } else {
          lit.x += albedo.x * scene.ambient;
          lit.y += albedo.y * scene.ambient;
          lit.z += albedo.z * scene.ambient;
        }
        for (usize i = 0; i < lightCount; ++i) {
          const PointLight& lamp = scene.pointLights[i];
          const Vec3 toLight = lamp.position - centroid;
          const f64 distSq = toLight.lengthSquared();
          if (distSq <= 1e-24) continue;
          const f64 radius = lamp.radius > 0.0 ? lamp.radius : 1.0;
          if (distSq > radius * radius) continue;
          const f64 dist = std::sqrt(distSq);
          const f64 falloff = 1.0 - dist / radius;
          const f64 attenuation = falloff * falloff;
          const Vec3 direction = toLight * (1.0 / dist);
          const Vec3 lampColor{lamp.color.x * attenuation, lamp.color.y * attenuation,
                               lamp.color.z * attenuation};
          const Vec3 contribution = kimia::cookTorrance(albedo, roughness, object.metallic, surfNormal,
                                                        surfViewDir, direction, lampColor);
          lit.x += contribution.x;
          lit.y += contribution.y;
          lit.z += contribution.z;
          if (object.clearcoat > 0.0) {
            const Vec3 coat = kimia::clearcoatRadiance(object.clearcoat, roughness, surfNormal, surfViewDir,
                                                       direction, lampColor);
            lit.x += coat.x;
            lit.y += coat.y;
            lit.z += coat.z;
          }
          if (object.sheen > 0.0) {
            const Vec3 sh = kimia::sheenRadiance(object.sheen, albedo, surfNormal, surfViewDir,
                                                 direction, lampColor);
            lit.x += sh.x;
            lit.y += sh.y;
            lit.z += sh.z;
          }
          if (object.subsurface > 0.0) {
            const Vec3 ss = kimia::sssRadiance(object.subsurface, albedo, object.metallic, surfNormal,
                                               surfViewDir, direction, lampColor);
            lit.x += ss.x;
            lit.y += ss.y;
            lit.z += ss.z;
          }
        }
        return lit;
      };
      // Textured pixels shade their sampled albedo below, so computing a
      // separate flat BRDF (and tone-mapping it) per triangle is wasted work.
      Vec3 flatRadiance{};
      const Vec3 emissive = object.emissive;
      u8 r = 0U, g = 0U, b = 0U;
      // Cine features that need the world position per pixel (noise,
      // wetness, reflection, motion velocity) force the slow path even
      // for flat colours; everything else keeps the fast path.
      const bool perPixelExtras =
          cineNoise || scene.motionBlur || object.wetness > 0.0 || object.reflectivity > 0.0;
      if (!textured) {
        const f64 flatShadow = shadowOn ? shadowFactorAt(centroid, normal) : 1.0;
        flatRadiance = lightSurface(object.color, object.roughness, normal, viewDir, flatShadow);
        if (!blend && !fogEnabled && !perPixelExtras) {
          r = unitToByte(srgbEncode(acesToneMap(flatRadiance.x + emissive.x)));
          g = unitToByte(srgbEncode(acesToneMap(flatRadiance.y + emissive.y)));
          b = unitToByte(srgbEncode(acesToneMap(flatRadiance.z + emissive.z)));
        }
      }

      // Fan-triangulate the clipped polygon (3 or 4 vertices).
      for (usize k = 1; k + 1U < clipped.count; ++k) {
        const Vec4 c0 = scene.projection * clipped.corners[0].at;
        const Vec4 c1 = scene.projection * clipped.corners[k].at;
        const Vec4 c2 = scene.projection * clipped.corners[k + 1U].at;
        const Vec2 t0 = clipped.corners[0].uv;
        const Vec2 t1 = clipped.corners[k].uv;
        const Vec2 t2 = clipped.corners[k + 1U].uv;
        if (c0.w <= 1e-9 || c1.w <= 1e-9 || c2.w <= 1e-9) continue;

        const Vertex v0{(c0.x / c0.w * 0.5 + 0.5) * static_cast<f64>(width),
                        (1.0 - (c0.y / c0.w * 0.5 + 0.5)) * static_cast<f64>(height), c0.z, c0.w};
        const Vertex v1{(c1.x / c1.w * 0.5 + 0.5) * static_cast<f64>(width),
                        (1.0 - (c1.y / c1.w * 0.5 + 0.5)) * static_cast<f64>(height), c1.z, c1.w};
        const Vertex v2{(c2.x / c2.w * 0.5 + 0.5) * static_cast<f64>(width),
                        (1.0 - (c2.y / c2.w * 0.5 + 0.5)) * static_cast<f64>(height), c2.z, c2.w};

        const f64 area = edge(v0.x, v0.y, v1.x, v1.y, v2.x, v2.y);
        if (std::abs(area) < 1e-12) continue;
        const f64 invArea = 1.0 / area;

        const f64 minXf = std::min(std::min(v0.x, v1.x), v2.x);
        const f64 maxXf = std::max(std::max(v0.x, v1.x), v2.x);
        const f64 minYf = std::min(std::min(v0.y, v1.y), v2.y);
        const f64 maxYf = std::max(std::max(v0.y, v1.y), v2.y);
        const i32 minX = std::max(0, static_cast<i32>(std::floor(minXf)));
        const i32 maxX = std::min(width - 1, static_cast<i32>(std::ceil(maxXf)));
        const i32 minY = std::max(0, static_cast<i32>(std::floor(minYf)));
        const i32 maxY = std::min(height - 1, static_cast<i32>(std::ceil(maxYf)));

        for (i32 y = minY; y <= maxY; ++y) {
          for (i32 x = minX; x <= maxX; ++x) {
            const f64 px = static_cast<f64>(x) + 0.5;
            const f64 py = static_cast<f64>(y) + 0.5;
            const f64 w0b = edge(v1.x, v1.y, v2.x, v2.y, px, py) * invArea;
            const f64 w1b = edge(v2.x, v2.y, v0.x, v0.y, px, py) * invArea;
            const f64 w2b = edge(v0.x, v0.y, v1.x, v1.y, px, py) * invArea;
            if (w0b < -1e-9 || w1b < -1e-9 || w2b < -1e-9) continue;
            // Depth: clip z and w are affine in screen space for planar
            // surfaces, so interpolate both and divide (NDC depth = z/w).
            const f64 depth = (w0b * v0.clipZ + w1b * v1.clipZ + w2b * v2.clipZ) /
                                  (w0b * v0.clipW + w1b * v1.clipW + w2b * v2.clipW) * 0.5 +
                              0.5;
            const usize index = static_cast<usize>(y) * static_cast<usize>(width) + static_cast<usize>(x);
            if (depth >= zBuffer[index]) continue;
            u8* pixel = out.at(x, y);

            // Fast path: an opaque, untextured triangle under no fog has
            // the same LINEAR colour everywhere, so it was tone-mapped once
            // above (r/g/b).
            if (!blend && !fogEnabled && !textured && !perPixelExtras) {
              if (buf != nullptr && scene.bloom) {
                const Vec3 hdr{flatRadiance.x + emissive.x, flatRadiance.y + emissive.y,
                               flatRadiance.z + emissive.z};
                buf->excess[index] = Vec3{std::max(hdr.x - 1.0, 0.0), std::max(hdr.y - 1.0, 0.0),
                                          std::max(hdr.z - 1.0, 0.0)};
              }
              pixel[0] = r;
              pixel[1] = g;
              pixel[2] = b;
              zBuffer[index] = depth;
              continue;
            }

            // Perspective-correct interpolation denominator, shared by
            // texturing and fog. 1/clipW is linear in screen space, so
            // interpolating u/w (and world/w) then dividing is correct.
            f64 iw0 = 0.0;
            f64 iw1 = 0.0;
            f64 iw2 = 0.0;
            f64 invW = 0.0;
            if (textured || fogEnabled || perPixelExtras) {
              iw0 = 1.0 / v0.clipW;
              iw1 = 1.0 / v1.clipW;
              iw2 = 1.0 / v2.clipW;
              invW = w0b * iw0 + w1b * iw1 + w2b * iw2;
              if (std::abs(invW) < 1e-12) continue;
            }

            // World position of this pixel (only when a feature needs
            // it; the interpolation shares the texture's weights).
            Vec3 world{0.0, 0.0, 0.0};
            if (textured || fogEnabled || perPixelExtras) {
              world = Vec3{(w0b * w0.x * iw0 + w1b * w1.x * iw1 + w2b * w2.x * iw2) / invW,
                           (w0b * w0.y * iw0 + w1b * w1.y * iw1 + w2b * w2.y * iw2) / invW,
                           (w0b * w0.z * iw0 + w1b * w1.z * iw1 + w2b * w2.z * iw2) / invW};
            }

            // LINEAR colour before tone mapping: PBR lighting + emissive,
            // then distance fog. Mirrors the GL fragment shader.
            Vec3 linear;
            f64 rough = object.roughness;
            f64 puddle = 0.0;
            Vec3 surfNormal = normal;
            Vec3 surfViewDir = viewDir;
            if (textured) {
              const f64 u = (w0b * t0.x * iw0 + w1b * t1.x * iw1 + w2b * t2.x * iw2) / invW;
              const f64 v = (w0b * t0.y * iw0 + w1b * t1.y * iw1 + w2b * t2.y * iw2) / invW;
              f64 tr = 1.0;
              f64 tg = 1.0;
              f64 tb = 1.0;
              sampleTexture(*object.texture, u, v, tr, tg, tb);
              // The object colour tints the texture, so a white object
              // shows the image unchanged; the texel is the PBR albedo.
              Vec3 albedo{object.color.x * tr, object.color.y * tg, object.color.z * tb};
              rough = object.roughness;
              puddle = 0.0;
              if (object.wetness > 0.0) {
                const WetSurface wet = wetSurfaceAt(world.x, world.z, object.roughness, object.wetness);
                rough = wet.roughness;
                puddle = wet.puddle;
                const f64 darken = 1.0 - 0.18 * puddle;
                albedo = Vec3{albedo.x * darken, albedo.y * darken, albedo.z * darken};
              }
              if (cineNoise) {
                Vec3 noiseWorld = world;
                if (object.reflectivity > 0.0 && scene.timeSeconds > 0.0) {
                  // Animated normals (doc 1.13): reflective water detail
                  // drifts with the render clock instead of sitting frozen.
                  noiseWorld.x += scene.timeSeconds * 0.35;
                  noiseWorld.z += scene.timeSeconds * 0.22;
                }
                const f64 factor = 1.0 + (proceduralDetailFactor(noiseWorld, normal) - 1.0) * scene.proceduralNoise;
                albedo = Vec3{albedo.x * factor, albedo.y * factor, albedo.z * factor};
              }
              // Normal detail (item 2): tilt the flat face normal by the
              // albedo's height gradient, or by a real normal map when
              // the object carries one.
              surfNormal = normal;
              const bool perturb = scene.normalDetail > 0.0 || object.normalTexture != nullptr;
              if (perturb && hasTangent) {
                if (object.normalTexture != nullptr) {
                  f64 nr = 0.0;
                  f64 ng = 0.0;
                  f64 nb = 1.0;
                  sampleTextureRaw(*object.normalTexture, u, v, nr, ng, nb);
                  const f64 strength = scene.normalDetail > 0.0 ? scene.normalDetail : 1.0;
                  surfNormal = perturbNormal(normal, tangentT, tangentB, (nr * 2.0 - 1.0) * strength,
                                             (ng * 2.0 - 1.0) * strength);
                } else {
                  const f64 du = 6.0 / static_cast<f64>(object.texture->width);
                  const f64 dv = 6.0 / static_cast<f64>(object.texture->height);
                  f64 hr = 1.0;
                  f64 hg = 1.0;
                  f64 hb = 1.0;
                  sampleTexture(*object.texture, u + du, v, hr, hg, hb);
                  const f64 hu = hr * 0.299 + hg * 0.587 + hb * 0.114;
                  sampleTexture(*object.texture, u, v + dv, hr, hg, hb);
                  const f64 hv = hr * 0.299 + hg * 0.587 + hb * 0.114;
                  const f64 h0 = tr * 0.299 + tg * 0.587 + tb * 0.114;
                  const f64 strength = scene.normalDetail * 3.0;
                  surfNormal = perturbNormal(normal, tangentT, tangentB, (hu - h0) * strength,
                                             (hv - h0) * strength);
                }
              }
              surfViewDir = viewDir;
              if (cineNoise || perturb || object.wetness > 0.0 || object.reflectivity > 0.0) {
                surfViewDir = (scene.cameraPosition - world).normalized();
              }
              const f64 pixelShadow = shadowOn ? shadowFactorAt(world, surfNormal) : 1.0;
              linear = lightSurface(albedo, rough, surfNormal, surfViewDir, pixelShadow);
            } else if (cineNoise || object.wetness > 0.0) {
              // Flat colour still gets the world-space breakup (item 1)
              // and any authored wetness (item 3), re-shaded per pixel.
              Vec3 albedo = object.color;
              rough = object.roughness;
              if (object.wetness > 0.0) {
                const WetSurface wet = wetSurfaceAt(world.x, world.z, object.roughness, object.wetness);
                rough = wet.roughness;
                puddle = wet.puddle;
                const f64 darken = 1.0 - 0.18 * wet.puddle;
                albedo = Vec3{albedo.x * darken, albedo.y * darken, albedo.z * darken};
              }
              if (cineNoise) {
                Vec3 noiseWorld = world;
                if (object.reflectivity > 0.0 && scene.timeSeconds > 0.0) {
                  // Animated normals (doc 1.13): reflective water detail
                  // drifts with the render clock instead of sitting frozen.
                  noiseWorld.x += scene.timeSeconds * 0.35;
                  noiseWorld.z += scene.timeSeconds * 0.22;
                }
                const f64 factor = 1.0 + (proceduralDetailFactor(noiseWorld, normal) - 1.0) * scene.proceduralNoise;
                albedo = Vec3{albedo.x * factor, albedo.y * factor, albedo.z * factor};
              }
              const f64 pixelShadow = shadowOn ? shadowFactorAt(world, surfNormal) : 1.0;
              linear = lightSurface(albedo, rough, normal, viewDir, pixelShadow);
            } else {
              linear = flatRadiance;
            }
          // Planar reflection (item 8): project this fragment into
          // the mirrored render and blend it in, blurred by the
          // surface roughness and strengthened at grazing angles
          // and inside puddles.
          if (object.reflectivity > 0.0 && reflectionReady) {
            const Vec3 mirroredPoint = mirrorMatrix * world;
            const Vec4 clipM = scene.projection *
                               (scene.view * Vec4{mirroredPoint.x, mirroredPoint.y, mirroredPoint.z, 1.0});
            if (clipM.w > 1e-9) {
              const f64 ru = (clipM.x / clipM.w * 0.5 + 0.5) * static_cast<f64>(width);
              const f64 rv = (1.0 - (clipM.y / clipM.w * 0.5 + 0.5)) * static_cast<f64>(height);
              const f64 rad = rough * 9.0;
              f64 sr = 0.0;
              f64 sg = 0.0;
              f64 sb = 0.0;
              i32 taps = 0;
              const f64 offs[9][2] = {{0.0, 0.0}, {1.0, 0.0}, {-1.0, 0.0}, {0.0, 1.0}, {0.0, -1.0},
                                      {0.7, 0.7},  {-0.7, 0.7}, {0.7, -0.7}, {-0.7, -0.7}};
              for (const auto& off : offs) {
                f64 tr2 = 0.0;
                f64 tg2 = 0.0;
                f64 tb2 = 0.0;
                sampleImageBilinear(reflectionImage, ru + off[0] * rad, rv + off[1] * rad, tr2, tg2, tb2);
                sr += tr2;
                sg += tg2;
                sb += tb2;
                ++taps;
              }
              if (taps > 0) {
                const Vec3 refl{srgbDecode(sr / taps), srgbDecode(sg / taps), srgbDecode(sb / taps)};
                const f64 ndv = std::max(dot(surfNormal, surfViewDir), 0.0);
                const f64 fres = 0.30 + 0.70 * (1.0 - ndv) * (1.0 - ndv);
                f64 mixF = object.reflectivity * fres;
                // Outside the mirrored frame there is nothing to
                // reflect: leave the surface alone instead of
                // smearing the clamped edge texels across it.
                if (ru < -0.12 * static_cast<f64>(width) || ru > 1.12 * static_cast<f64>(width) ||
                    rv < -0.12 * static_cast<f64>(height) || rv > 1.12 * static_cast<f64>(height)) {
                  mixF = 0.0;
                }
                if (object.wetness > 0.0) mixF *= (0.45 + 0.55 * puddle);
                mixF = std::min(0.92, std::max(0.0, mixF));
                linear = Vec3{linear.x * (1.0 - mixF) + refl.x * mixF,
                              linear.y * (1.0 - mixF) + refl.y * mixF,
                              linear.z * (1.0 - mixF) + refl.z * mixF};
              }
            }
          }
            linear.x += emissive.x;
            linear.y += emissive.y;
            linear.z += emissive.z;
            if (fogEnabled) {
              const f64 fogDist = (world - scene.cameraPosition).length();
              Vec3 fogCol = scene.fogColor;
              f64 fogFactor;
              if (scene.fogHeightScale > 0.0) {
                // Height fog (item 9): murk hugs the ground, tinted by
                // forward-scattered sunlight.
                const f64 averageHeight = (world.y + scene.cameraPosition.y) * 0.5;
                fogFactor = heightFogFactor(fogDist, averageHeight, scene.fogDensity, scene.fogHeightScale);
                if (scene.fogSunTint > 0.0) {
                  const Vec3 viewDirF = (world - scene.cameraPosition).normalized();
                  const f64 scatter = sunForwardScatter(viewDirF, light * -1.0);
                  const f64 m = std::min(1.0, std::max(0.0, scatter * scene.fogSunTint));
                  const Vec3 sunTint{std::min(scene.lightColor.x, 1.6), std::min(scene.lightColor.y, 1.6),
                                     std::min(scene.lightColor.z, 1.6)};
                  fogCol = Vec3{fogCol.x * (1.0 - m) + sunTint.x * m, fogCol.y * (1.0 - m) + sunTint.y * m,
                                fogCol.z * (1.0 - m) + sunTint.z * m};
                }
              } else {
                const f64 fogK = scene.fogDensity * fogDist;
                fogFactor = std::exp(-fogK * fogK);
              }
              linear.x = fogCol.x + (linear.x - fogCol.x) * fogFactor;
              linear.y = fogCol.y + (linear.y - fogCol.y) * fogFactor;
              linear.z = fogCol.z + (linear.z - fogCol.z) * fogFactor;
            }
            if (scene.cineExposure != 1.0) {
              linear.x *= scene.cineExposure;
              linear.y *= scene.cineExposure;
              linear.z *= scene.cineExposure;
            }
            if (buf != nullptr && scene.bloom) {
              buf->excess[index] = Vec3{std::max(linear.x - 1.0, 0.0), std::max(linear.y - 1.0, 0.0),
                                        std::max(linear.z - 1.0, 0.0)};
            }
            if (buf != nullptr && scene.motionBlur && !blend) {
              // Screen velocity of this surface: its own motion minus
              // the camera's, projected between the two positions.
              const Vec3 relativeVelocity = object.velocity - scene.cameraVelocity;
              if (relativeVelocity.lengthSquared() > 1e-12) {
                const Vec3 moved{world.x + relativeVelocity.x * scene.motionBlurDt,
                                 world.y + relativeVelocity.y * scene.motionBlurDt,
                                 world.z + relativeVelocity.z * scene.motionBlurDt};
                const Vec4 clipA = scene.projection * (scene.view * Vec4{world.x, world.y, world.z, 1.0});
                const Vec4 clipB = scene.projection * (scene.view * Vec4{moved.x, moved.y, moved.z, 1.0});
                if (clipA.w > 1e-9 && clipB.w > 1e-9) {
                  const f64 ax = (clipA.x / clipA.w * 0.5 + 0.5) * static_cast<f64>(width);
                  const f64 ay = (1.0 - (clipA.y / clipA.w * 0.5 + 0.5)) * static_cast<f64>(height);
                  const f64 bx = (clipB.x / clipB.w * 0.5 + 0.5) * static_cast<f64>(width);
                  const f64 by = (1.0 - (clipB.y / clipB.w * 0.5 + 0.5)) * static_cast<f64>(height);
                  Vec2 screenVelocity{bx - ax, by - ay};
                  const f64 velLen = std::sqrt(screenVelocity.x * screenVelocity.x +
                                               screenVelocity.y * screenVelocity.y);
                  if (velLen > 8.0) screenVelocity = screenVelocity * (8.0 / velLen);
                  buf->velocity[index] = screenVelocity;
                }
              }
            }
            const u8 sr = unitToByte(srgbEncode(acesToneMap(linear.x)));
            const u8 sg = unitToByte(srgbEncode(acesToneMap(linear.y)));
            const u8 sb = unitToByte(srgbEncode(acesToneMap(linear.z)));
            if (!blend) {
              pixel[0] = sr;
              pixel[1] = sg;
              pixel[2] = sb;
              zBuffer[index] = depth;
              continue;
            }
            // Translucent: "over" blend, no depth write so later glass
            // stacks on top.
            const f64 a = object.alpha;
            pixel[0] = static_cast<u8>(
                std::lround(static_cast<f64>(sr) * a + static_cast<f64>(pixel[0]) * (1.0 - a)));
            pixel[1] = static_cast<u8>(
                std::lround(static_cast<f64>(sg) * a + static_cast<f64>(pixel[1]) * (1.0 - a)));
            pixel[2] = static_cast<u8>(
                std::lround(static_cast<f64>(sb) * a + static_cast<f64>(pixel[2]) * (1.0 - a)));
          }
        }
      }
    }
  };

  // Opaque pass first (those own the depth buffer), then translucent
  // surfaces far-to-near so nearer glass blends over farther glass.
  for (const RenderObject& object : scene.objects) {
    if (object.alpha < 1.0) continue;
    rasterizeObject(object, false);
  }
  std::vector<const RenderObject*> translucent;
  for (const RenderObject& object : scene.objects) {
    if (object.alpha < 1.0 && object.mesh != nullptr) translucent.push_back(&object);
  }
  std::stable_sort(translucent.begin(), translucent.end(), [&](const RenderObject* a, const RenderObject* b) {
    const Vec3 pa = a->model * Vec3{0.0, 0.0, 0.0};
    const Vec3 pb = b->model * Vec3{0.0, 0.0, 0.0};
    return (pa - scene.cameraPosition).lengthSquared() > (pb - scene.cameraPosition).lengthSquared();
  });
  for (const RenderObject* object : translucent) rasterizeObject(*object, true);

  // Cine post passes (items 10, 4, 11), in motion -> occlusion -> glow
  // order; each is a no-op unless the scene asked for it.
  if (buf != nullptr) buf->depth = zBuffer;
  if (scene.motionBlur && buf != nullptr) {
    applyMotionBlur(out, buf->depth, buf->velocity, 8);
  }
  if (scene.ssao && buf != nullptr) {
    const Mat4 viewProj = scene.projection * scene.view;
    applySsao(out, buf->depth, viewProj, viewProj.inverse(), scene.cameraPosition, scene.ssaoStrength,
              scene.ssaoRadius);
  }
  if (scene.bloom && buf != nullptr) {
    applyBloom(out, buf->excess, scene.bloomStrength);
  }
  if (scene.proceduralNoise > 0.0) {
    // The Brazil finishing stack (doc 10.3 grade, 7.4 flare, 7.7 colour
    // split, 8.5 vignette, 8.6 grain, 10.8 dither): display-space, after
    // bloom, gated by the cine preset that turns the noise on.
    applyColorGrade(out);
    const Vec3 toSun = (scene.lightDirection * -1.0).normalized();
    const Mat4 sunViewProj = scene.projection * scene.view;
    const Vec4 sunClip = sunViewProj * Vec4{scene.cameraPosition + toSun * 250.0, 1.0};
    if (sunClip.w > 0.0) {
      applyLensFlare(out, Vec2{sunClip.x / sunClip.w, sunClip.y / sunClip.w});
    }
    applyChromaticAberration(out);
    applyVignette(out);
    applyFilmGrain(out, static_cast<i32>(scene.timeSeconds * 24.0) + 1);
    applyDither(out);
  }

  return true;
}

bool renderSoftware(const RenderScene& scene, i32 width, i32 height, const Vec3& clearColor, Image& out,
                    SoftwareFrameBuffers* buffers) {
  return renderSoftwareImpl(scene, width, height, clearColor, out, buffers, false);
}

}  // namespace kimia
