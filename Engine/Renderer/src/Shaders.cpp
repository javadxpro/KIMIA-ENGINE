#include <kimia/Shaders.h>

namespace kimia {
namespace shaders {

// The shader body is written once and shared by desktop GL, Android GLES3
// and WebGL2: only the version line and the mandatory fragment precision
// differ. Emscripten and Android compile GLSL ES 3.00, native desktop GL
// wants 330 core.
#if defined(__EMSCRIPTEN__) || defined(__ANDROID__)
#define KIMIA_GLSL_VERSION "#version 300 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2DShadow;\n"
#else
#define KIMIA_GLSL_VERSION "#version 330 core\n"
#endif

const char* phongVertex = KIMIA_GLSL_VERSION R"GLSL(
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUV;
uniform mat4 uModel;
uniform mat4 uViewProj;
uniform mat4 uLightViewProj;
uniform mat4 uNormalMat;
uniform float uWind;
uniform float uTime;
out vec3 vWorldPos;
out vec3 vNormal;
out vec4 vShadowCoord;
out vec2 vUV;
void main() {
  vec4 world = uModel * vec4(aPos, 1.0);
  if (uWind > 0.0) {
    // Wind sway mirrors CinePost.h windOffsetAt (flags, palm crowns).
    float hgt = clamp(world.y * 0.34, 0.0, 1.0);
    float gust = 0.65 + 0.35 * sin(uTime * 0.9 + world.x * 0.11 + world.z * 0.07);
    float sway = sin(uTime * 1.9 + world.x * 0.8 + world.z * 0.6) * 0.055 * uWind * hgt * gust;
    float lift = sin(uTime * 2.7 + world.x * 1.3) * 0.02 * uWind * hgt;
    world.x += sway;
    world.y += lift;
    world.z += sway * 0.6;
  }
  vWorldPos = world.xyz;
  vNormal = mat3(uNormalMat) * aNormal;
  vShadowCoord = uLightViewProj * world;
  vUV = aUV;
  gl_Position = uViewProj * world;
}
)GLSL";

const char* phongFragment = KIMIA_GLSL_VERSION R"GLSL(
in vec3 vWorldPos;
in vec3 vNormal;
in vec4 vShadowCoord;
in vec2 vUV;
uniform vec3 uColor;
uniform float uRoughness;
uniform float uMetallic;
uniform vec3 uEmissive;
uniform float uAlpha;
uniform vec3 uLightDir;
uniform vec3 uLightColor;
uniform vec3 uAmbient;
uniform vec3 uAmbientGround;
uniform vec3 uCameraPos;
uniform sampler2DShadow uShadowMap;
uniform sampler2D uBaseTexture;
uniform float uHasTexture;
uniform int uPointLightCount;
uniform vec3 uPointLightPos[8];
uniform vec3 uPointLightColor[8];
uniform float uPointLightRadius[8];
uniform vec3 uFogColor;
uniform float uFogDensity;
// Cine pass (all default off: uProceduralNoise/uNormalDetail/uWetness/
// uClearcoat = 0, uFogHeightScale = 0, uExposure = 1, uShadowRadius = 1).
uniform float uClearcoat;
uniform float uWetness;
uniform float uSheen;
uniform float uSss;
uniform float uProceduralNoise;
uniform float uNormalDetail;
uniform float uFogHeightScale;
uniform float uFogSunTint;
uniform float uExposure;
uniform float uShadowRadius;
out vec4 fragColor;

const float PI = 3.14159265358979323846;

// Mirrors Engine/Math/include/kimia/Pbr.h (single source of truth for
// the BRDF) so GL and the software rasteriser render the same frame.
float roughnessAlpha(float roughness) { return max(roughness * roughness, 0.02); }

vec3 fresnelF0(vec3 albedo, float metallic) { return mix(vec3(0.04), albedo, metallic); }

vec3 fresnelSchlick(float vDotH, vec3 f0) {
  float k = pow(max(1.0 - vDotH, 0.0), 5.0);
  return f0 + (vec3(1.0) - f0) * k;
}

float ggxDistribution(float nDotH, float alpha) {
  float a2 = alpha * alpha;
  float denom = nDotH * nDotH * (a2 - 1.0) + 1.0;
  return a2 / (PI * denom * denom);
}

float smithG1(float nDotV, float alpha) {
  float a2 = alpha * alpha;
  return (2.0 * nDotV) / (nDotV + sqrt(a2 + (1.0 - a2) * nDotV * nDotV));
}

// LINEAR outgoing radiance of the Cook-Torrance BRDF for one light. The
// light radiance is color * PI, which cancels the diffuse 1/PI (see Pbr.h).
vec3 cookTorrance(vec3 albedo, float roughness, float metallic, vec3 N, vec3 V, vec3 L,
                  vec3 lightColor) {
  float nDotL = max(dot(N, L), 0.0);
  if (nDotL <= 0.0) return vec3(0.0);
  float nDotV = max(dot(N, V), 0.0);
  vec3 H = normalize(V + L);
  float nDotH = max(dot(N, H), 0.0);
  float vDotH = max(dot(V, H), 0.0);
  float alpha = roughnessAlpha(roughness);

  vec3 f0 = fresnelF0(albedo, metallic);
  vec3 f = fresnelSchlick(vDotH, f0);
  vec3 kd = (vec3(1.0) - f) * (1.0 - metallic);

  float d = ggxDistribution(nDotH, alpha);
  float g = smithG1(nDotL, alpha) * smithG1(nDotV, alpha);
  vec3 specular = f * (d * g / max(4.0 * nDotL * nDotV, 1e-4));

  vec3 radiance = lightColor * PI;
  return (kd * albedo / PI + specular) * radiance * nDotL;
}

// Cine helpers: the same structures as Engine/Renderer/include/kimia/
// CinePost.h (float hash here, integer hash there — same masks, same
// thresholds, same wet/dry/puddle numbers; the grain itself differs).
float cineHash(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.x + p3.y) * p3.z);
}

float cineNoise(vec2 p) {
  vec2 i = floor(p);
  vec2 f = fract(p);
  vec2 u = f * f * (3.0 - 2.0 * f);
  float a = cineHash(i);
  float b = cineHash(i + vec2(1.0, 0.0));
  float c = cineHash(i + vec2(0.0, 1.0));
  float d = cineHash(i + vec2(1.0, 1.0));
  return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

float cineFbm(vec2 p) {
  float s = 0.0;
  float a = 0.5;
  for (int i = 0; i < 3; ++i) {
    s += a * cineNoise(p);
    p = p * 2.03 + vec2(11.3, 7.9);
    a *= 0.5;
  }
  return s / 0.875;
}

float procFactor(vec3 wp, vec3 n) {
  vec2 p = wp.xz;
  if (abs(n.x) >= abs(n.y) && abs(n.x) >= abs(n.z)) p = wp.zy;
  else if (abs(n.z) >= abs(n.x) && abs(n.z) >= abs(n.y)) p = wp.xy;
  float big = cineFbm(p * 0.22 + vec2(13.7, 7.3));
  float fine = cineNoise(p * 5.0 + vec2(3.1, 9.4));
  return clamp(1.0 + (big - 0.5) * 0.6 + (fine - 0.5) * 0.28, 0.6, 1.45);
}

vec3 clearcoatLobe(float amount, float roughness, vec3 N, vec3 V, vec3 L, vec3 lightColor) {
  if (amount <= 0.0) return vec3(0.0);
  float nDotL = max(dot(N, L), 0.0);
  if (nDotL <= 0.0) return vec3(0.0);
  float nDotV = max(dot(N, V), 0.0);
  vec3 H = normalize(V + L);
  float nDotH = max(dot(N, H), 0.0);
  float vDotH = max(dot(V, H), 0.0);
  float alpha = roughnessAlpha(0.03 + 0.12 * clamp(roughness, 0.0, 1.0));
  vec3 f = fresnelSchlick(vDotH, vec3(0.04));
  float d = ggxDistribution(nDotH, alpha);
  float g = smithG1(nDotL, alpha) * smithG1(nDotV, alpha);
  float spec = f.x * (d * g / max(4.0 * nDotL * nDotV, 1e-4)) * amount;
  return vec3(spec) * lightColor * PI * nDotL;
}

// Fabric sheen + subsurface wrap: GLSL mirrors of Pbr.h sheenRadiance /
// sssRadiance (same formulas, same thresholds).
vec3 sheenLobe(float amount, vec3 albedo, vec3 N, vec3 V, vec3 L, vec3 lightColor) {
  if (amount <= 0.0) return vec3(0.0);
  float nDotL = max(dot(N, L), 0.0);
  if (nDotL <= 0.0) return vec3(0.0);
  vec3 H = normalize(V + L);
  float rim = 1.0 - max(dot(V, H), 0.0);
  float rim2 = rim * rim;
  float k = amount * nDotL * (rim2 * rim2 * rim * 1.8 + rim2 * 0.18);
  return albedo * lightColor * k;
}

vec3 sssDiffuse(float amount, vec3 albedo, float metallic, vec3 N, vec3 V, vec3 L, vec3 lightColor) {
  if (amount <= 0.0 || metallic >= 0.999) return vec3(0.0);
  float w = 0.85 * amount;
  float nDotLraw = dot(N, L);
  float wrapped = clamp((nDotLraw + w) / (1.0 + w), 0.0, 1.0);
  float missed = max(0.0, wrapped - max(nDotLraw, 0.0));
  float back = pow(max(dot(V, -L), 0.0), 3.0);
  float k = amount * (1.0 - metallic) * (missed * 1.45 + back * 0.35);
  return albedo * lightColor * k;
}

// Mikkelsen's derivative-based normal perturbation: tilts surfNorm by
// the screen-space gradient of a height field without a tangent basis.
vec3 perturbNormalArb(vec3 surfPos, vec3 surfNorm, vec2 dHdxy) {
  vec3 vSigmaX = dFdx(surfPos);
  vec3 vSigmaY = dFdy(surfPos);
  vec3 R1 = cross(vSigmaY, surfNorm);
  vec3 R2 = cross(surfNorm, vSigmaX);
  float fDet = dot(vSigmaX, R1);
  if (abs(fDet) < 1e-12) return surfNorm;
  vec3 vGrad = sign(fDet) * (dHdxy.x * R1 + dHdxy.y * R2);
  return normalize(abs(fDet) * surfNorm - vGrad);
}

void main() {
  vec3 N = normalize(vNormal);
  vec3 V = normalize(uCameraPos - vWorldPos);
  vec3 L = normalize(-uLightDir);
  vec3 albedo = uColor;
  vec3 texRgb = vec3(1.0);
  if (uHasTexture > 0.5) {
    texRgb = texture(uBaseTexture, vUV).rgb;
    albedo *= texRgb;
  }
  float rough = uRoughness;
  float puddle = 0.0;
  if (uWetness > 0.0) {
    float wn = cineFbm(vWorldPos.xz * 0.09 + vec2(31.0, 17.0));
    float wetm = smoothstep(0.40, 0.56, wn);
    float pud = smoothstep(0.58, 0.74, wn);
    float wr = rough * (1.0 - wetm) + 0.20 * wetm;
    wr = wr * (1.0 - pud) + 0.10 * pud;
    rough = clamp(rough * (1.0 - uWetness) + wr * uWetness, 0.05, 1.0);
    puddle = pud * uWetness;
    albedo *= 1.0 - 0.45 * puddle;
  }
  if (uProceduralNoise > 0.0) {
    albedo *= 1.0 + (procFactor(vWorldPos, N) - 1.0) * uProceduralNoise;
  }
  vec3 Np = N;
  if (uNormalDetail > 0.0 && uHasTexture > 0.5) {
    float hgt = dot(texRgb, vec3(0.299, 0.587, 0.114));
    vec2 dH = vec2(dFdx(hgt), dFdy(hgt)) * uNormalDetail * 3.0;
    Np = perturbNormalArb(vWorldPos, N, dH);
  }

  // Key light (shadowed below) + additive point lights + ambient fill.
  vec3 key = cookTorrance(albedo, rough, uMetallic, Np, V, L, uLightColor);
  vec3 coat = clearcoatLobe(uClearcoat, rough, Np, V, L, uLightColor);
  vec3 sheen = sheenLobe(uSheen, albedo, Np, V, L, uLightColor);
  vec3 sss = sssDiffuse(uSss, albedo, uMetallic, Np, V, L, uLightColor);
  vec3 points = vec3(0.0);
  for (int i = 0; i < uPointLightCount; ++i) {
    vec3 toLight = uPointLightPos[i] - vWorldPos;
    float dist = length(toLight);
    if (dist >= uPointLightRadius[i]) continue;
    float falloff = 1.0 - dist / max(uPointLightRadius[i], 1e-4);
    float attenuation = falloff * falloff;
    vec3 lampColor = uPointLightColor[i] * attenuation;
    vec3 ldir = toLight / max(dist, 1e-4);
    points += cookTorrance(albedo, rough, uMetallic, Np, V, ldir, lampColor);
    points += clearcoatLobe(uClearcoat, rough, Np, V, ldir, lampColor);
    points += sheenLobe(uSheen, albedo, Np, V, ldir, lampColor);
    points += sssDiffuse(uSss, albedo, uMetallic, Np, V, ldir, lampColor);
  }

  float shadow = 1.0;
  vec3 shadowProj = vShadowCoord.xyz / vShadowCoord.w;
  shadowProj = shadowProj * 0.5 + 0.5;
  if (shadowProj.x >= 0.0 && shadowProj.x <= 1.0 && shadowProj.y >= 0.0 && shadowProj.y <= 1.0) {
    vec2 texel = 1.0 / vec2(textureSize(uShadowMap, 0));
    shadow = 0.0;
    for (int x = -1; x <= 1; ++x) {
      for (int y = -1; y <= 1; ++y) {
        shadow += texture(uShadowMap, shadowProj.xyz + vec3(vec2(float(x), float(y)) * texel, 0.0));
      }
    }
    shadow /= 9.0;
  }

  // Shadow falls on the key light only; ambient and point lights are free.
  // Emissive is self-illumination, independent of every light.
  vec3 amb = uAmbient;
  if (dot(uAmbientGround, uAmbientGround) > 0.0) {
    amb = mix(uAmbientGround, uAmbient, 0.5 + 0.5 * Np.y);
  }
  vec3 color = albedo * amb + (key + coat + sheen + sss) * shadow + points + uEmissive;

  // Exponential-squared distance fog, linear space (matches the software
  // rasteriser). uFogDensity == 0 -> factor 1 -> no fog.
  float dist = distance(uCameraPos, vWorldPos);
  vec3 fogCol = uFogColor;
  float fogFactor;
  if (uFogHeightScale > 0.0) {
    float avgH = (vWorldPos.y + uCameraPos.y) * 0.5;
    float eff = uFogDensity * exp(-max(avgH, 0.0) / uFogHeightScale);
    float fk = eff * dist;
    fogFactor = exp(-fk * fk);
    if (uFogSunTint > 0.0) {
      float scatter = pow(max(dot(normalize(vWorldPos - uCameraPos), -uLightDir), 0.0), 3.0);
      float m = clamp(scatter * uFogSunTint, 0.0, 1.0);
      vec3 sunTint = min(uLightColor, vec3(1.6));
      fogCol = mix(fogCol, sunTint, m);
    }
  } else {
    float fogK = uFogDensity * dist;
    fogFactor = exp(-fogK * fogK);
  }
  color = mix(fogCol, color, fogFactor);
  color *= uExposure;

  // Display pipeline, identical to the software rasteriser: filmic tone
  // map (ACES fit) then the sRGB transfer function.
  color = max(color, vec3(0.0));
  color = (color * (2.51 * color + 0.03)) / (color * (2.43 * color + 0.59) + 0.14);
  color = mix(color * 12.92, 1.055 * pow(color, vec3(1.0 / 2.4)) - 0.055, step(0.0031308, color));
  fragColor = vec4(color, uAlpha);
}
)GLSL";

const char* depthVertex = KIMIA_GLSL_VERSION R"GLSL(
layout(location = 0) in vec3 aPos;
uniform mat4 uModel;
uniform mat4 uLightViewProj;
void main() {
  vec4 world = uModel * vec4(aPos, 1.0);
  gl_Position = uLightViewProj * world;
  gl_Position.z -= 0.002;  // depth bias against shadow acne
}
)GLSL";

const char* depthFragment = KIMIA_GLSL_VERSION R"GLSL(
void main() {
  // Depth-only pass; the depth value is written automatically.
}
)GLSL";

}  // namespace shaders
}  // namespace kimia
