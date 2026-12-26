#pragma once

#include <kimia/MathUtils.h>
#include <kimia/Vec.h>

#include <algorithm>
#include <cmath>

namespace kimia {

// Physically-based shading (Cook-Torrance micro-facet model). This header is
// the single source of truth for the software rasteriser and the photon
// raytracer; the GL fragment shader mirrors the same formulas line for line.
// Sharing the math is NOT the same as an identical picture: the software
// rasteriser shades flat (one sample per triangle at its centroid, no shadow
// map) while GL/GLES3/WebGL2 evaluate per pixel with PCF, and no test compares
// their pixels. So this header guarantees that a material means the same thing
// everywhere, and nothing more. It lives in Math because it is pure arithmetic
// on Vec3 — no renderer may be linked to use it.
//
// Light colour convention: a light's `color` is the LINEAR irradiance a
// perfectly white, Lambertian surface facing the light receives — colour 1.0
// means "full light", exactly like the engine's previous Lambert model, so
// existing scenes and authoring habits keep working. Internally the light's
// radiance is color * PI, which cancels the 1/PI carried by the diffuse
// BRDF; the specular lobe gets the same PI so metal and dielectric stay in
// balance.

// Perceptually-linear roughness to GGX alpha, clamped so a mirror-smooth
// surface cannot produce a NaN hotspot.
inline f64 roughnessAlpha(f64 roughness) { return std::max(roughness * roughness, 0.02); }

// Fresnel reflectance at normal incidence: 4% for a dielectric, the tinted
// albedo for a full metal, blended by `metallic` in 0..1.
inline Vec3 fresnelF0(const Vec3& albedo, f64 metallic) {
  return Vec3{0.04 + (albedo.x - 0.04) * metallic, 0.04 + (albedo.y - 0.04) * metallic,
              0.04 + (albedo.z - 0.04) * metallic};
}

// Schlick's Fresnel approximation.
inline Vec3 fresnelSchlick(f64 vDotH, const Vec3& f0) {
  const f64 c = std::max(1.0 - vDotH, 0.0);
  const f64 k = c * c * c * c * c;
  return Vec3{f0.x + (1.0 - f0.x) * k, f0.y + (1.0 - f0.y) * k, f0.z + (1.0 - f0.z) * k};
}

// GGX (Trowbridge-Reitz) normal distribution.
inline f64 ggxDistribution(f64 nDotH, f64 alpha) {
  const f64 a2 = alpha * alpha;
  const f64 denom = nDotH * nDotH * (a2 - 1.0) + 1.0;
  return a2 / (kPi * denom * denom);
}

// One Smith masking/shadowing factor.
inline f64 smithG1(f64 nDotV, f64 alpha) {
  const f64 a2 = alpha * alpha;
  const f64 denom = nDotV + std::sqrt(a2 + (1.0 - a2) * nDotV * nDotV);
  return (2.0 * nDotV) / denom;
}

// The LINEAR outgoing radiance of a Cook-Torrance surface for one light
// (HDR — the caller tone-maps). `normal`, `viewDir` (surface -> camera) and
// `lightDir` (surface -> light) are unit vectors.
inline Vec3 cookTorrance(const Vec3& albedo, f64 roughness, f64 metallic, const Vec3& normal,
                         const Vec3& viewDir, const Vec3& lightDir, const Vec3& lightColor) {
  const f64 nDotL = std::max(dot(normal, lightDir), 0.0);
  if (nDotL <= 0.0) return Vec3{0.0, 0.0, 0.0};
  const f64 nDotV = std::max(dot(normal, viewDir), 0.0);
  const Vec3 halfVec = (viewDir + lightDir).normalized();
  const f64 nDotH = std::max(dot(normal, halfVec), 0.0);
  const f64 vDotH = std::max(dot(viewDir, halfVec), 0.0);
  const f64 alpha = roughnessAlpha(roughness);

  const Vec3 f0 = fresnelF0(albedo, metallic);
  const Vec3 f = fresnelSchlick(vDotH, f0);
  const Vec3 kd{(1.0 - f.x) * (1.0 - metallic), (1.0 - f.y) * (1.0 - metallic),
                (1.0 - f.z) * (1.0 - metallic)};

  const f64 d = ggxDistribution(nDotH, alpha);
  const f64 g = smithG1(nDotL, alpha) * smithG1(nDotV, alpha);
  const f64 specScale = d * g / std::max(4.0 * nDotL * nDotV, 1e-4);
  const Vec3 specular{f.x * specScale, f.y * specScale, f.z * specScale};

  // radiance = color * PI cancels the diffuse 1/PI (see the convention note).
  const Vec3 radiance{lightColor.x * kPi, lightColor.y * kPi, lightColor.z * kPi};
  return Vec3{(kd.x * albedo.x * (1.0 / kPi) + specular.x) * radiance.x * nDotL,
              (kd.y * albedo.y * (1.0 / kPi) + specular.y) * radiance.y * nDotL,
              (kd.z * albedo.z * (1.0 / kPi) + specular.z) * radiance.z * nDotL};
}

// The clearcoat layer of a physical material (item 7 of the cine pass):
// a second, almost-mirror GGX lobe with the dielectric F0 of a transparent
// lacquer (4%), riding on top of the base BRDF. `amount` is the coat
// weight 0..1 and its roughness follows the base roughness down (a coat
// over rough paint is still polished). The base is NOT attenuated here —
// callers that want the physical energy split scale the base by
// (1 - amount * F) themselves; the additive lobe alone already reads as
// lacquered paint because Fresnel keeps it faint face-on and strong at
// grazing angles. Same light convention as cookTorrance.
inline Vec3 clearcoatRadiance(f64 amount, f64 roughness, const Vec3& normal,
                              const Vec3& viewDir, const Vec3& lightDir,
                              const Vec3& lightColor) {
  if (amount <= 0.0) return Vec3{0.0, 0.0, 0.0};
  const f64 nDotL = std::max(dot(normal, lightDir), 0.0);
  if (nDotL <= 0.0) return Vec3{0.0, 0.0, 0.0};
  const f64 nDotV = std::max(dot(normal, viewDir), 0.0);
  const Vec3 halfVec = (viewDir + lightDir).normalized();
  const f64 nDotH = std::max(dot(normal, halfVec), 0.0);
  const f64 vDotH = std::max(dot(viewDir, halfVec), 0.0);
  const f64 alpha = roughnessAlpha(0.03 + 0.12 * std::min(std::max(roughness, 0.0), 1.0));

  const Vec3 f = fresnelSchlick(vDotH, Vec3{0.04, 0.04, 0.04});
  const f64 d = ggxDistribution(nDotH, alpha);
  const f64 g = smithG1(nDotL, alpha) * smithG1(nDotV, alpha);
  const f64 specScale = d * g / std::max(4.0 * nDotL * nDotV, 1e-4) * amount;

  // radiance = color * PI, the same convention note as cookTorrance.
  return Vec3{f.x * specScale * lightColor.x * kPi * nDotL,
              f.y * specScale * lightColor.y * kPi * nDotL,
              f.z * specScale * lightColor.z * kPi * nDotL};
}


// Fabric sheen (advanced-materials doc 1.10): the soft velvet rim of
// cloth — a retroreflective grazing highlight weighted by the albedo,
// strongest where the surface turns edge-on to the view (kit shoulders,
// jersey folds). `amount` 0..1. Same light convention as cookTorrance:
// at full facing it adds nothing; the rim glow is the whole effect.
inline Vec3 sheenRadiance(f64 amount, const Vec3& albedo, const Vec3& normal,
                          const Vec3& viewDir, const Vec3& lightDir,
                          const Vec3& lightColor) {
  if (amount <= 0.0) return Vec3{0.0, 0.0, 0.0};
  const f64 nDotL = std::max(dot(normal, lightDir), 0.0);
  if (nDotL <= 0.0) return Vec3{0.0, 0.0, 0.0};
  const Vec3 halfVec = (viewDir + lightDir).normalized();
  const f64 rim = 1.0 - std::max(dot(viewDir, halfVec), 0.0);
  const f64 rim2 = rim * rim;
  const f64 k = amount * nDotL * (rim2 * rim2 * rim * 1.8 + rim2 * 0.18);
  return Vec3{albedo.x * lightColor.x * k, albedo.y * lightColor.y * k,
              albedo.z * lightColor.z * k};
}

// Subsurface wrap (doc 1.8): light wraps around the terminator so skin
// and leaves glow softly on the shadow side instead of cutting to black,
// plus a back-scatter term for light seen THROUGH the surface (ears
// against the sun, palm leaves over the light). Only the part of the
// wrap the base diffuse missed is added, so a face-on surface gains
// nothing. `amount` 0..1 (skin ~0.55, leaves ~0.7).
inline Vec3 sssRadiance(f64 amount, const Vec3& albedo, f64 metallic,
                        const Vec3& normal, const Vec3& viewDir,
                        const Vec3& lightDir, const Vec3& lightColor) {
  if (amount <= 0.0 || metallic >= 0.999) return Vec3{0.0, 0.0, 0.0};
  const f64 w = 0.85 * amount;
  const f64 nDotLraw = dot(normal, lightDir);
  const f64 wrapped = std::min(1.0, std::max(0.0, (nDotLraw + w) / (1.0 + w)));
  const f64 missed = std::max(0.0, wrapped - std::max(nDotLraw, 0.0));
  const f64 back = std::pow(std::max(0.0, dot(viewDir, lightDir * -1.0)), 3.0);
  const f64 k = amount * (1.0 - metallic) * (missed * 1.45 + back * 0.35);
  return Vec3{albedo.x * lightColor.x * k, albedo.y * lightColor.y * k,
              albedo.z * lightColor.z * k};
}

}  // namespace kimia
