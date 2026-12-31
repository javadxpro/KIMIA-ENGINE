#include <kimia/D3D11Renderer.h>

#include "D3D11FrameConstants.h"
#include "TextureSignature.h"

#include <algorithm>
#include <cstring>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(_WIN32) && defined(KIMIA_HAS_D3D11)

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi.h>
#include <wrl/client.h>

namespace kimia {

namespace {

using Microsoft::WRL::ComPtr;

struct Vertex {
  f32 position[3]{};
  f32 normal[3]{};
  f32 uv[2]{};
};

// Mat4 is column-major and the HLSL matrices below are explicitly
// column-major. Keeping the same convention avoids a transpose at every draw.
struct MeshGpu {
  ComPtr<ID3D11Buffer> vertexBuffer;
  ComPtr<ID3D11Buffer> indexBuffer;
  u32 indexCount = 0U;
};

struct TextureGpu {
  ComPtr<ID3D11ShaderResourceView> view;
  ComPtr<ID3D11SamplerState> sampler;
  u64 signature = 0U;
};

// The shadow pass packs only model + light projection; a separate small
// buffer keeps its layout trivially correct instead of depending on how a
// compiler packs unused members of the full frame layout.
struct ShadowConstants {
  f32 model[16]{};
  f32 lightViewProjection[16]{};
};

// The cbuffer declaration below is shared verbatim by the vertex and pixel
// shaders and must match kimia::D3D11FrameConstants (D3D11FrameConstants.h)
// member for member. The shading itself mirrors Engine/Renderer/src/
// Shaders.cpp line for line — the same formulas as Pbr.h, the same point
// light budget (8 = kMaxPointLights in Renderer.h; the pack step clamps),
// the same PCF shadow taps, fog, and exposure -> ACES -> sRGB display
// pipeline — so a Windows desktop frame matches the GL frame.
// Stage 53 replaced the original Lambert-only shader, which dropped
// metallic/roughness, emissive, alpha, point lights, fog, shadows and the
// display pipeline on the floor (the header documented it as a later
// phase; this is that phase).
constexpr char kSharedCbuffer[] = R"HLSL(
cbuffer Frame : register(b0) {
  column_major float4x4 viewProjection;
  column_major float4x4 model;
  column_major float4x4 normalMatrix;
  column_major float4x4 lightViewProjection;
  float4 color;
  float4 emissive;
  float4 lightDirection;
  float4 lightColor;
  float4 ambientGround;
  float4 cameraPosition;
  float4 fogColor;
  float4 material;
  float4 cine;
  float4 misc;
  float4 misc2;
  float4 windTime;
  float4 pointLightPos[8];
  float4 pointLightColor[8];
};
)HLSL";

constexpr char kVertexBody[] = R"HLSL(
struct VSIn {
  float3 position : POSITION;
  float3 normal : NORMAL;
  float2 uv : TEXCOORD0;
};
struct VSOut {
  float4 position : SV_POSITION;
  float3 worldPos : TEXCOORD0;
  float3 normal : NORMAL0;
  float2 uv : TEXCOORD1;
  float4 shadowCoord : TEXCOORD2;
};
VSOut main(VSIn input) {
  VSOut output;
  float4 world = mul(model, float4(input.position, 1.0));
  if (windTime.x > 0.0) {
    // Wind sway mirrors the GL vertex shader (flags, palm crowns).
    float hgt = clamp(world.y * 0.34, 0.0, 1.0);
    float gust = 0.65 + 0.35 * sin(windTime.y * 0.9 + world.x * 0.11 + world.z * 0.07);
    float sway = sin(windTime.y * 1.9 + world.x * 0.8 + world.z * 0.6) * 0.055 * windTime.x * hgt * gust;
    float lift = sin(windTime.y * 2.7 + world.x * 1.3) * 0.02 * windTime.x * hgt;
    world.x += sway;
    world.y += lift;
    world.z += sway * 0.6;
  }
  output.worldPos = world.xyz;
  output.normal = mul((float3x3)normalMatrix, input.normal);
  output.shadowCoord = mul(lightViewProjection, world);
  output.uv = input.uv;
  output.position = mul(viewProjection, world);
  return output;
}
)HLSL";

constexpr char kPixelBody[] = R"HLSL(
Texture2D baseTexture : register(t0);
SamplerState baseSampler : register(s0);
Texture2D shadowMap : register(t1);
SamplerComparisonState shadowSampler : register(s1);
struct PSIn {
  float4 position : SV_POSITION;
  float3 worldPos : TEXCOORD0;
  float3 normal : NORMAL0;
  float2 uv : TEXCOORD1;
  float4 shadowCoord : TEXCOORD2;
};
const float PI = 3.14159265358979323846;

float roughnessAlpha(float roughness) { return max(roughness * roughness, 0.02); }

float3 fresnelF0(float3 albedo, float metallic) {
  return lerp(float3(0.04, 0.04, 0.04), albedo, metallic);
}

float3 fresnelSchlick(float vDotH, float3 f0) {
  float k = pow(max(1.0 - vDotH, 0.0), 5.0);
  return f0 + (1.0 - f0) * k;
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
float3 cookTorrance(float3 albedo, float roughness, float metallic, float3 N, float3 V, float3 L,
                    float3 lightCol) {
  float nDotL = max(dot(N, L), 0.0);
  if (nDotL <= 0.0) return float3(0.0, 0.0, 0.0);
  float nDotV = max(dot(N, V), 0.0);
  float3 H = normalize(V + L);
  float nDotH = max(dot(N, H), 0.0);
  float vDotH = max(dot(V, H), 0.0);
  float alpha = roughnessAlpha(roughness);
  float3 f0 = fresnelF0(albedo, metallic);
  float3 f = fresnelSchlick(vDotH, f0);
  float3 kd = (1.0 - f) * (1.0 - metallic);
  float d = ggxDistribution(nDotH, alpha);
  float g = smithG1(nDotL, alpha) * smithG1(nDotV, alpha);
  float3 specular = f * (d * g / max(4.0 * nDotL * nDotV, 1e-4));
  float3 radiance = lightCol * PI;
  return (kd * albedo / PI + specular) * radiance * nDotL;
}

// Cine helpers: the same structures as CinePost.h and the GL shader (float
// hash here — same masks, same thresholds, same wet/dry/puddle numbers).
float cineHash(float2 p) {
  float3 p3 = frac(float3(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return frac((p3.x + p3.y) * p3.z);
}

float cineNoise(float2 p) {
  float2 i = floor(p);
  float2 f = frac(p);
  float2 u = f * f * (3.0 - 2.0 * f);
  float a = cineHash(i);
  float b = cineHash(i + float2(1.0, 0.0));
  float c = cineHash(i + float2(0.0, 1.0));
  float d = cineHash(i + float2(1.0, 1.0));
  return lerp(lerp(a, b, u.x), lerp(c, d, u.x), u.y);
}

float cineFbm(float2 p) {
  float s = 0.0;
  float a = 0.5;
  for (int i = 0; i < 3; ++i) {
    s += a * cineNoise(p);
    p = p * 2.03 + float2(11.3, 7.9);
    a *= 0.5;
  }
  return s / 0.875;
}

float procFactor(float3 wp, float3 n) {
  float2 p = wp.xz;
  if (abs(n.x) >= abs(n.y) && abs(n.x) >= abs(n.z)) p = wp.zy;
  else if (abs(n.z) >= abs(n.x) && abs(n.z) >= abs(n.y)) p = wp.xy;
  float big = cineFbm(p * 0.22 + float2(13.7, 7.3));
  float fine = cineNoise(p * 5.0 + float2(3.1, 9.4));
  return clamp(1.0 + (big - 0.5) * 0.6 + (fine - 0.5) * 0.28, 0.6, 1.45);
}

float3 clearcoatLobe(float amount, float roughness, float3 N, float3 V, float3 L, float3 lightCol) {
  if (amount <= 0.0) return float3(0.0, 0.0, 0.0);
  float nDotL = max(dot(N, L), 0.0);
  if (nDotL <= 0.0) return float3(0.0, 0.0, 0.0);
  float nDotV = max(dot(N, V), 0.0);
  float3 H = normalize(V + L);
  float nDotH = max(dot(N, H), 0.0);
  float vDotH = max(dot(V, H), 0.0);
  float alpha = roughnessAlpha(0.03 + 0.12 * clamp(roughness, 0.0, 1.0));
  float3 f = fresnelSchlick(vDotH, float3(0.04, 0.04, 0.04));
  float d = ggxDistribution(nDotH, alpha);
  float g = smithG1(nDotL, alpha) * smithG1(nDotV, alpha);
  float spec = f.x * (d * g / max(4.0 * nDotL * nDotV, 1e-4)) * amount;
  return float3(spec, spec, spec) * lightCol * PI * nDotL;
}

// Fabric sheen + subsurface wrap: HLSL mirrors of Pbr.h sheenRadiance /
// sssRadiance (same formulas, same thresholds).
float3 sheenLobe(float amount, float3 albedo, float3 N, float3 V, float3 L, float3 lightCol) {
  if (amount <= 0.0) return float3(0.0, 0.0, 0.0);
  float nDotL = max(dot(N, L), 0.0);
  if (nDotL <= 0.0) return float3(0.0, 0.0, 0.0);
  float3 H = normalize(V + L);
  float rim = 1.0 - max(dot(V, H), 0.0);
  float rim2 = rim * rim;
  float k = amount * nDotL * (rim2 * rim2 * rim * 1.8 + rim2 * 0.18);
  return albedo * lightCol * k;
}

float3 sssDiffuse(float amount, float3 albedo, float metallic, float3 N, float3 V, float3 L,
                  float3 lightCol) {
  if (amount <= 0.0 || metallic >= 0.999) return float3(0.0, 0.0, 0.0);
  float w = 0.85 * amount;
  float nDotLraw = dot(N, L);
  float wrapped = clamp((nDotLraw + w) / (1.0 + w), 0.0, 1.0);
  float missed = max(0.0, wrapped - max(nDotLraw, 0.0));
  float back = pow(max(dot(V, -L), 0.0), 3.0);
  float k = amount * (1.0 - metallic) * (missed * 1.45 + back * 0.35);
  return albedo * lightCol * k;
}

// Mikkelsen's derivative-based normal perturbation: tilts surfNorm by
// the screen-space gradient of a height field without a tangent basis.
float3 perturbNormalArb(float3 surfPos, float3 surfNorm, float2 dHdxy) {
  float3 vSigmaX = ddx(surfPos);
  float3 vSigmaY = ddy(surfPos);
  float3 R1 = cross(vSigmaY, surfNorm);
  float3 R2 = cross(surfNorm, vSigmaX);
  float fDet = dot(vSigmaX, R1);
  if (abs(fDet) < 1e-12) return surfNorm;
  float3 vGrad = sign(fDet) * (dHdxy.x * R1 + dHdxy.y * R2);
  return normalize(abs(fDet) * surfNorm - vGrad);
}

float4 main(PSIn input) : SV_TARGET {
  float3 N = normalize(input.normal);
  float3 V = normalize(cameraPosition.xyz - input.worldPos);
  float3 L = normalize(-lightDirection.xyz);
  float3 albedo = color.rgb;
  float3 texRgb = float3(1.0, 1.0, 1.0);
  if (material.w > 0.5) {
    texRgb = baseTexture.Sample(baseSampler, input.uv).rgb;
    albedo *= texRgb;
  }
  float rough = material.x;
  float puddle = 0.0;
  if (cine.w > 0.0) {
    float wn = cineFbm(input.worldPos.xz * 0.09 + float2(31.0, 17.0));
    float wetm = smoothstep(0.40, 0.56, wn);
    float pud = smoothstep(0.58, 0.74, wn);
    float wr = rough * (1.0 - wetm) + 0.20 * wetm;
    wr = wr * (1.0 - pud) + 0.10 * pud;
    rough = clamp(rough * (1.0 - cine.w) + wr * cine.w, 0.05, 1.0);
    puddle = pud * cine.w;
    albedo *= 1.0 - 0.45 * puddle;
  }
  if (misc2.y > 0.0) {
    albedo *= 1.0 + (procFactor(input.worldPos, N) - 1.0) * misc2.y;
  }
  float3 Np = N;
  if (misc2.z > 0.0 && material.w > 0.5) {
    float hgt = dot(texRgb, float3(0.299, 0.587, 0.114));
    float2 dH = float2(ddx(hgt), ddy(hgt)) * misc2.z * 3.0;
    Np = perturbNormalArb(input.worldPos, N, dH);
  }

  // Key light (shadowed below) + additive point lights + ambient fill.
  float3 key = cookTorrance(albedo, rough, material.y, Np, V, L, lightColor.rgb);
  float3 coat = clearcoatLobe(cine.x, rough, Np, V, L, lightColor.rgb);
  float3 sheen = sheenLobe(cine.y, albedo, Np, V, L, lightColor.rgb);
  float3 sss = sssDiffuse(cine.z, albedo, material.y, Np, V, L, lightColor.rgb);
  float3 points = float3(0.0, 0.0, 0.0);
  for (int i = 0; i < 8; ++i) {
    if (float(i) >= misc2.w) break;
    float3 toLight = pointLightPos[i].xyz - input.worldPos;
    float dist = length(toLight);
    if (dist >= pointLightPos[i].w) continue;
    float falloff = 1.0 - dist / max(pointLightPos[i].w, 1e-4);
    float attenuation = falloff * falloff;
    float3 lampColor = pointLightColor[i].rgb * attenuation;
    float3 ldir = toLight / max(dist, 1e-4);
    points += cookTorrance(albedo, rough, material.y, Np, V, ldir, lampColor);
    points += clearcoatLobe(cine.x, rough, Np, V, ldir, lampColor);
    points += sheenLobe(cine.y, albedo, Np, V, ldir, lampColor);
    points += sssDiffuse(cine.z, albedo, material.y, Np, V, ldir, lampColor);
  }

  // 3x3 PCF against the shadow map (the light view-projection arrives
  // z-remapped to [0, 1] on the CPU side, and the map is sampled with the
  // D3D11 v axis: NDC y +1 is texture row 0).
  float shadow = 1.0;
  if (windTime.z > 0.5) {
    float3 shadowProj = input.shadowCoord.xyz / input.shadowCoord.w;
    float2 shadowUV = float2(shadowProj.x * 0.5 + 0.5, 0.5 - 0.5 * shadowProj.y);
    if (shadowUV.x >= 0.0 && shadowUV.x <= 1.0 && shadowUV.y >= 0.0 && shadowUV.y <= 1.0) {
      shadow = 0.0;
      for (int x = -1; x <= 1; ++x) {
        for (int y = -1; y <= 1; ++y) {
          shadow += shadowMap.SampleCmp(shadowSampler,
                                          shadowUV + float2(float(x), float(y)) * windTime.w,
                                          shadowProj.z);
        }
      }
      shadow /= 9.0;
    }
  }

  // Shadow falls on the key light only; ambient and point lights are free.
  // Emissive is self-illumination, independent of every light.
  float3 amb = float3(misc2.x, misc2.x, misc2.x);
  if (dot(ambientGround.rgb, ambientGround.rgb) > 0.0) {
    amb = lerp(ambientGround.rgb, amb, 0.5 + 0.5 * Np.y);
  }
  float3 finalColor = albedo * amb + (key + coat + sheen + sss) * shadow + points + emissive.rgb;

  // Exponential-squared distance fog, linear space (matches the GL and
  // software paths). misc.x == 0 -> factor 1 -> no fog.
  float dist = length(cameraPosition.xyz - input.worldPos);
  float3 fogCol = fogColor.rgb;
  float fogFactor;
  if (misc.y > 0.0) {
    float avgH = (input.worldPos.y + cameraPosition.y) * 0.5;
    float eff = misc.x * exp(-max(avgH, 0.0) / misc.y);
    float fk = eff * dist;
    fogFactor = exp(-fk * fk);
    if (misc.z > 0.0) {
      float scatter = pow(max(dot(normalize(input.worldPos - cameraPosition.xyz), -lightDirection.xyz), 0.0), 3.0);
      float m = clamp(scatter * misc.z, 0.0, 1.0);
      float3 sunTint = min(lightColor.rgb, float3(1.6, 1.6, 1.6));
      fogCol = lerp(fogCol, sunTint, m);
    }
  } else {
    float fogK = misc.x * dist;
    fogFactor = exp(-fogK * fogK);
  }
  finalColor = lerp(fogCol, finalColor, fogFactor);
  finalColor *= misc.w;

  // Display pipeline, identical to the GL and software paths: filmic tone
  // map (ACES fit) then the sRGB transfer function.
  finalColor = max(finalColor, float3(0.0, 0.0, 0.0));
  finalColor = (finalColor * (2.51 * finalColor + 0.03)) / (finalColor * (2.43 * finalColor + 0.59) + 0.14);
  finalColor = lerp(finalColor * 12.92, 1.055 * pow(finalColor, 1.0 / 2.4) - 0.055, step(0.0031308, finalColor));
  return float4(finalColor, material.z);
}
)HLSL";

constexpr char kDepthVertexShader[] = R"HLSL(
cbuffer ShadowFrame : register(b0) {
  column_major float4x4 model;
  column_major float4x4 lightViewProjection;
};
struct VSIn {
  float3 position : POSITION;
  float3 normal : NORMAL;
  float2 uv : TEXCOORD0;
};
struct VSOut {
  float4 position : SV_POSITION;
};
VSOut main(VSIn input) {
  VSOut output;
  float4 world = mul(model, float4(input.position, 1.0));
  float4 clip = mul(lightViewProjection, world);
  clip.z -= 0.001 * clip.w;  // depth bias against shadow acne (GL: -= 0.002 in [-1, 1] NDC)
  output.position = clip;
  return output;
}
)HLSL";

bool compileShader(const char* source, const char* entry, const char* target, ComPtr<ID3DBlob>& bytecode,
                   std::string& error) {
  ComPtr<ID3DBlob> diagnostics;
  const HRESULT result = D3DCompile(source, std::strlen(source), nullptr, nullptr, nullptr, entry, target,
                                    D3DCOMPILE_ENABLE_STRICTNESS, 0, &bytecode, &diagnostics);
  if (SUCCEEDED(result)) return true;
  if (diagnostics != nullptr) {
    error.assign(static_cast<const char*>(diagnostics->GetBufferPointer()), diagnostics->GetBufferSize());
  } else {
    error = "D3DCompile failed";
  }
  return false;
}

const char* featureLevelString(D3D_FEATURE_LEVEL level) {
  switch (level) {
    case D3D_FEATURE_LEVEL_11_1: return "11_1";
    case D3D_FEATURE_LEVEL_11_0: return "11_0";
    default: return "unknown";
  }
}

std::string narrowAdapterName(const DXGI_ADAPTER_DESC& description) {
  if (description.Description[0] == L'\0') return "D3D11 hardware adapter";
  const int length =
      WideCharToMultiByte(CP_UTF8, 0, description.Description, -1, nullptr, 0, nullptr, nullptr);
  if (length <= 1) return "D3D11 hardware adapter";
  std::string result(static_cast<usize>(length), '\0');
  WideCharToMultiByte(CP_UTF8, 0, description.Description, -1, result.data(), length, nullptr, nullptr);
  if (!result.empty() && result.back() == '\0') result.pop_back();
  return result;
}

}  // namespace

struct D3D11Renderer::Impl {
  D3D11Options options;
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  ComPtr<IDXGISwapChain> swapChain;
  ComPtr<ID3D11RenderTargetView> renderTarget;
  ComPtr<ID3D11Texture2D> depthTexture;
  ComPtr<ID3D11DepthStencilView> depthView;
  ComPtr<ID3D11VertexShader> vertexShader;
  ComPtr<ID3D11PixelShader> pixelShader;
  ComPtr<ID3D11VertexShader> depthVertexShader;
  ComPtr<ID3D11InputLayout> inputLayout;
  ComPtr<ID3D11Buffer> constantBuffer;
  ComPtr<ID3D11Buffer> shadowConstantBuffer;
  // 1024x24-bit depth shadow map (typeless texture: DSV + compare SRV),
  // created once at initialize; the colour pass samples it at t1/s1.
  ComPtr<ID3D11Texture2D> shadowTexture;
  ComPtr<ID3D11DepthStencilView> shadowDepthView;
  ComPtr<ID3D11ShaderResourceView> shadowView;
  ComPtr<ID3D11SamplerState> shadowSampler;
  ComPtr<ID3D11BlendState> blendState;
  ComPtr<ID3D11DepthStencilState> opaqueDepthState;
  ComPtr<ID3D11DepthStencilState> translucentDepthState;
  ComPtr<ID3D11RasterizerState> rasterizerState;
  ComPtr<ID3D11RasterizerState> shadowRasterizerState;
  bool shadowEnabled = true;
  std::unordered_map<const MeshData*, MeshGpu> meshes;
  // Per-frame slots for dynamic meshes (RenderObject::dynamic): slot i is the
  // i-th dynamic object of the frame being drawn. A posed character is
  // rebuilt at the same address every frame, so it must never be looked up
  // in the pointer cache above; it is re-uploaded here instead. The vector
  // only grows, so a steady frame creates no new slots.
  std::vector<MeshGpu> dynamicMeshes;
  std::unordered_map<const Image*, TextureGpu> textures;
  std::string adapter;
  std::string featureLevel = "D3D_FEATURE_LEVEL_11_0";
  u64 dedicatedVideoMemory = 0U;
  bool initialized = false;

  bool createTargets(i32 width, i32 height, std::string& error) {
    if (width <= 0 || height <= 0) {
      error = "D3D11 target size must be positive";
      return false;
    }
    renderTarget.Reset();
    depthTexture.Reset();
    depthView.Reset();

    ComPtr<ID3D11Texture2D> backBuffer;
    HRESULT result = swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
    if (FAILED(result)) {
      error = "IDXGISwapChain::GetBuffer failed";
      return false;
    }
    result = device->CreateRenderTargetView(backBuffer.Get(), nullptr, &renderTarget);
    if (FAILED(result)) {
      error = "CreateRenderTargetView failed";
      return false;
    }

    D3D11_TEXTURE2D_DESC depthDescription{};
    depthDescription.Width = static_cast<UINT>(width);
    depthDescription.Height = static_cast<UINT>(height);
    depthDescription.MipLevels = 1;
    depthDescription.ArraySize = 1;
    depthDescription.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    depthDescription.SampleDesc.Count = 1;
    depthDescription.Usage = D3D11_USAGE_DEFAULT;
    depthDescription.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    result = device->CreateTexture2D(&depthDescription, nullptr, &depthTexture);
    if (FAILED(result)) {
      error = "CreateTexture2D(depth) failed";
      return false;
    }
    result = device->CreateDepthStencilView(depthTexture.Get(), nullptr, &depthView);
    if (FAILED(result)) {
      error = "CreateDepthStencilView failed";
      return false;
    }
    return true;
  }

  bool uploadMesh(const MeshData& mesh, MeshGpu& destination, std::string& error) {
    if (!mesh.isValid()) {
      error = "cannot upload invalid mesh to D3D11";
      return false;
    }
    for (const u32 index : mesh.indices) {
      if (static_cast<usize>(index) >= mesh.positions.size()) {
        error = "mesh index is outside the D3D11 vertex buffer";
        return false;
      }
    }
    std::vector<Vertex> vertices;
    vertices.reserve(mesh.positions.size());
    for (usize i = 0; i < mesh.positions.size(); ++i) {
      Vertex vertex{};
      vertex.position[0] = static_cast<f32>(mesh.positions[i].x);
      vertex.position[1] = static_cast<f32>(mesh.positions[i].y);
      vertex.position[2] = static_cast<f32>(mesh.positions[i].z);
      vertex.normal[0] = static_cast<f32>(mesh.normals[i].x);
      vertex.normal[1] = static_cast<f32>(mesh.normals[i].y);
      vertex.normal[2] = static_cast<f32>(mesh.normals[i].z);
      if (!mesh.uvs.empty()) {
        vertex.uv[0] = static_cast<f32>(mesh.uvs[i].x);
        vertex.uv[1] = static_cast<f32>(mesh.uvs[i].y);
      }
      vertices.push_back(vertex);
    }

    D3D11_BUFFER_DESC vertexDescription{};
    vertexDescription.ByteWidth = static_cast<UINT>(vertices.size() * sizeof(Vertex));
    vertexDescription.Usage = D3D11_USAGE_DEFAULT;
    vertexDescription.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    D3D11_SUBRESOURCE_DATA vertexData{};
    vertexData.pSysMem = vertices.data();
    HRESULT result = device->CreateBuffer(&vertexDescription, &vertexData, &destination.vertexBuffer);
    if (FAILED(result)) {
      error = "CreateBuffer(vertex) failed";
      return false;
    }

    D3D11_BUFFER_DESC indexDescription{};
    indexDescription.ByteWidth = static_cast<UINT>(mesh.indices.size() * sizeof(u32));
    indexDescription.Usage = D3D11_USAGE_DEFAULT;
    indexDescription.BindFlags = D3D11_BIND_INDEX_BUFFER;
    D3D11_SUBRESOURCE_DATA indexData{};
    indexData.pSysMem = mesh.indices.data();
    result = device->CreateBuffer(&indexDescription, &indexData, &destination.indexBuffer);
    if (FAILED(result)) {
      error = "CreateBuffer(index) failed";
      destination.vertexBuffer.Reset();
      return false;
    }
    destination.indexCount = static_cast<u32>(mesh.indices.size());
    return true;
  }

  bool uploadTexture(const Image& image, TextureGpu& destination, std::string& error) {
    if (image.isEmpty() || image.width <= 0 || image.height <= 0 ||
        (image.channels != 3 && image.channels != 4)) {
      error = "cannot upload invalid D3D11 texture";
      return false;
    }
    const usize pixelCount = static_cast<usize>(image.width) * static_cast<usize>(image.height);
    const usize requiredBytes = pixelCount * static_cast<usize>(image.channels);
    if (image.pixels.size() < requiredBytes) {
      error = "D3D11 texture pixel buffer is truncated";
      return false;
    }
    std::vector<u8> rgba(pixelCount * 4U);
    for (usize i = 0; i < pixelCount; ++i) {
      const usize source = i * static_cast<usize>(image.channels);
      const usize target = i * 4U;
      rgba[target] = image.pixels[source];
      rgba[target + 1U] = image.pixels[source + 1U];
      rgba[target + 2U] = image.pixels[source + 2U];
      rgba[target + 3U] = image.channels == 4 ? image.pixels[source + 3U] : 255U;
    }

    D3D11_TEXTURE2D_DESC description{};
    description.Width = static_cast<UINT>(image.width);
    description.Height = static_cast<UINT>(image.height);
    description.MipLevels = 1;
    description.ArraySize = 1;
    description.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    description.SampleDesc.Count = 1;
    description.Usage = D3D11_USAGE_DEFAULT;
    description.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA data{};
    data.pSysMem = rgba.data();
    data.SysMemPitch = static_cast<UINT>(image.width * 4);
    ComPtr<ID3D11Texture2D> texture;
    HRESULT result = device->CreateTexture2D(&description, &data, &texture);
    if (FAILED(result)) {
      error = "CreateTexture2D(texture) failed";
      return false;
    }
    result = device->CreateShaderResourceView(texture.Get(), nullptr, &destination.view);
    if (FAILED(result)) {
      error = "CreateShaderResourceView failed";
      return false;
    }
    D3D11_SAMPLER_DESC samplerDescription{};
    samplerDescription.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    samplerDescription.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
    samplerDescription.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
    samplerDescription.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    samplerDescription.MaxLOD = D3D11_FLOAT32_MAX;
    result = device->CreateSamplerState(&samplerDescription, &destination.sampler);
    if (FAILED(result)) {
      error = "CreateSamplerState failed";
      destination.view.Reset();
      return false;
    }
    destination.signature = textureSignature(image);
    return true;
  }
};

D3D11Renderer::D3D11Renderer() : impl_(new Impl()) {}
D3D11Renderer::~D3D11Renderer() { shutdown(); }

bool D3D11Renderer::initialize(const D3D11Options& options, std::string& error) {
  shutdown();
  impl_->options = options;
  if (options.nativeWindow == nullptr) {
    error = "D3D11 requires a native HWND";
    return false;
  }
  if (options.width <= 0 || options.height <= 0) {
    error = "D3D11 target size must be positive";
    return false;
  }

  UINT flags = 0U;
  if (options.debugLayer) flags |= D3D11_CREATE_DEVICE_DEBUG;
  const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
  DXGI_SWAP_CHAIN_DESC swapDescription{};
  swapDescription.BufferCount = 2;
  swapDescription.BufferDesc.Width = static_cast<UINT>(options.width);
  swapDescription.BufferDesc.Height = static_cast<UINT>(options.height);
  swapDescription.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  swapDescription.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  swapDescription.OutputWindow = static_cast<HWND>(options.nativeWindow);
  swapDescription.SampleDesc.Count = 1;
  swapDescription.Windowed = TRUE;
  swapDescription.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;

  D3D_FEATURE_LEVEL selected{};
  HRESULT result = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels,
                                                 static_cast<UINT>(sizeof(levels) / sizeof(levels[0])),
                                                 D3D11_SDK_VERSION, &swapDescription, &impl_->swapChain,
                                                 &impl_->device, &selected, &impl_->context);
  if (FAILED(result)) {
    // Some older Windows installations reject flip-discard even though the
    // GPU supports D3D11. Retry with the conservative discard swap effect.
    swapDescription.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    result = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels,
                                           static_cast<UINT>(sizeof(levels) / sizeof(levels[0])),
                                           D3D11_SDK_VERSION, &swapDescription, &impl_->swapChain,
                                           &impl_->device, &selected, &impl_->context);
  }
  if (FAILED(result)) {
    // A stripped-down Windows image may expose the 11.0 runtime but not the
    // 11.1 feature-level entry point. Keep the hardware path usable there.
    const D3D_FEATURE_LEVEL fallbackLevels[] = {D3D_FEATURE_LEVEL_11_0};
    result = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, fallbackLevels,
        static_cast<UINT>(sizeof(fallbackLevels) / sizeof(fallbackLevels[0])), D3D11_SDK_VERSION,
        &swapDescription, &impl_->swapChain, &impl_->device, &selected, &impl_->context);
  }
  if (FAILED(result)) {
    error = "D3D11CreateDeviceAndSwapChain failed";
    shutdown();
    return false;
  }
  impl_->featureLevel = std::string("D3D_FEATURE_LEVEL_") + featureLevelString(selected);

  ComPtr<IDXGIDevice> dxgiDevice;
  ComPtr<IDXGIAdapter> adapter;
  DXGI_ADAPTER_DESC adapterDescription{};
  if (SUCCEEDED(impl_->device.As(&dxgiDevice)) && SUCCEEDED(dxgiDevice->GetAdapter(&adapter)) &&
      SUCCEEDED(adapter->GetDesc(&adapterDescription))) {
    impl_->adapter = narrowAdapterName(adapterDescription);
    impl_->dedicatedVideoMemory = static_cast<u64>(adapterDescription.DedicatedVideoMemory);
  } else {
    impl_->adapter = "D3D11 hardware adapter";
  }

  ComPtr<ID3DBlob> vertexBytecode;
  ComPtr<ID3DBlob> pixelBytecode;
  ComPtr<ID3DBlob> depthVertexBytecode;
  const std::string vertexSource = std::string(kSharedCbuffer) + kVertexBody;
  const std::string pixelSource = std::string(kSharedCbuffer) + kPixelBody;
  if (!compileShader(vertexSource.c_str(), "main", "vs_5_0", vertexBytecode, error) ||
      !compileShader(pixelSource.c_str(), "main", "ps_5_0", pixelBytecode, error) ||
      !compileShader(kDepthVertexShader, "main", "vs_5_0", depthVertexBytecode, error)) {
    shutdown();
    return false;
  }
  result = impl_->device->CreateVertexShader(vertexBytecode->GetBufferPointer(),
                                             vertexBytecode->GetBufferSize(), nullptr, &impl_->vertexShader);
  if (FAILED(result)) {
    error = "CreateVertexShader failed";
    shutdown();
    return false;
  }
  result = impl_->device->CreatePixelShader(pixelBytecode->GetBufferPointer(), pixelBytecode->GetBufferSize(),
                                            nullptr, &impl_->pixelShader);
  if (FAILED(result)) {
    error = "CreatePixelShader failed";
    shutdown();
    return false;
  }
  result = impl_->device->CreateVertexShader(depthVertexBytecode->GetBufferPointer(),
                                             depthVertexBytecode->GetBufferSize(), nullptr,
                                             &impl_->depthVertexShader);
  if (FAILED(result)) {
    error = "CreateVertexShader(depth) failed";
    shutdown();
    return false;
  }

  const D3D11_INPUT_ELEMENT_DESC inputDescription[] = {
      {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
  };
  result = impl_->device->CreateInputLayout(
      inputDescription, static_cast<UINT>(sizeof(inputDescription) / sizeof(inputDescription[0])),
      vertexBytecode->GetBufferPointer(), vertexBytecode->GetBufferSize(), &impl_->inputLayout);
  if (FAILED(result)) {
    error = "CreateInputLayout failed";
    shutdown();
    return false;
  }

  D3D11_BUFFER_DESC constantDescription{};
  constantDescription.ByteWidth = sizeof(D3D11FrameConstants);
  constantDescription.Usage = D3D11_USAGE_DYNAMIC;
  constantDescription.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
  constantDescription.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
  result = impl_->device->CreateBuffer(&constantDescription, nullptr, &impl_->constantBuffer);
  if (FAILED(result)) {
    error = "CreateBuffer(constants) failed";
    shutdown();
    return false;
  }

  D3D11_BUFFER_DESC shadowConstantDescription{};
  shadowConstantDescription.ByteWidth = sizeof(ShadowConstants);
  shadowConstantDescription.Usage = D3D11_USAGE_DYNAMIC;
  shadowConstantDescription.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
  shadowConstantDescription.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
  result = impl_->device->CreateBuffer(&shadowConstantDescription, nullptr, &impl_->shadowConstantBuffer);
  if (FAILED(result)) {
    error = "CreateBuffer(shadow constants) failed";
    shutdown();
    return false;
  }

  // The shadow map (stage 53): a typeless depth texture viewed both as a
  // depth-stencil target (the depth-only pass) and as a comparison SRV
  // (the PCF taps), mirroring the GL backend's 1024^2 DEPTH24 + LEQUAL
  // compare setup. The comparison sampler borders white, so fragments
  // outside the light frustum sample as fully lit — the same answer the
  // shader's shadow=1 default gives (GL wraps instead; border is the
  // deliberate, better-behaved deviation at the frustum edge).
  D3D11_TEXTURE2D_DESC shadowDescription{};
  shadowDescription.Width = static_cast<UINT>(kD3D11ShadowMapSize);
  shadowDescription.Height = static_cast<UINT>(kD3D11ShadowMapSize);
  shadowDescription.MipLevels = 1;
  shadowDescription.ArraySize = 1;
  shadowDescription.Format = DXGI_FORMAT_R24G8_TYPELESS;
  shadowDescription.SampleDesc.Count = 1;
  shadowDescription.Usage = D3D11_USAGE_DEFAULT;
  shadowDescription.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
  result = impl_->device->CreateTexture2D(&shadowDescription, nullptr, &impl_->shadowTexture);
  if (FAILED(result)) {
    error = "CreateTexture2D(shadow) failed";
    shutdown();
    return false;
  }
  result = impl_->device->CreateDepthStencilView(impl_->shadowTexture.Get(), nullptr, &impl_->shadowDepthView);
  if (FAILED(result)) {
    error = "CreateDepthStencilView(shadow) failed";
    shutdown();
    return false;
  }
  D3D11_SHADER_RESOURCE_VIEW_DESC shadowViewDescription{};
  shadowViewDescription.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
  shadowViewDescription.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
  shadowViewDescription.Texture2D.MipLevels = 1;
  result = impl_->device->CreateShaderResourceView(impl_->shadowTexture.Get(), &shadowViewDescription,
                                                   &impl_->shadowView);
  if (FAILED(result)) {
    error = "CreateShaderResourceView(shadow) failed";
    shutdown();
    return false;
  }
  D3D11_SAMPLER_DESC shadowSamplerDescription{};
  shadowSamplerDescription.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
  shadowSamplerDescription.AddressU = D3D11_TEXTURE_ADDRESS_BORDER;
  shadowSamplerDescription.AddressV = D3D11_TEXTURE_ADDRESS_BORDER;
  shadowSamplerDescription.AddressW = D3D11_TEXTURE_ADDRESS_BORDER;
  shadowSamplerDescription.BorderColor[0] = 1.0F;
  shadowSamplerDescription.BorderColor[1] = 1.0F;
  shadowSamplerDescription.BorderColor[2] = 1.0F;
  shadowSamplerDescription.BorderColor[3] = 1.0F;
  shadowSamplerDescription.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
  shadowSamplerDescription.MaxLOD = 0.0F;
  result = impl_->device->CreateSamplerState(&shadowSamplerDescription, &impl_->shadowSampler);
  if (FAILED(result)) {
    error = "CreateSamplerState(shadow) failed";
    shutdown();
    return false;
  }

  // Pipeline states the colour pass switches between (stage 53):
  // blending only for the translucent pass (src-alpha over), depth writes
  // only for opaque geometry — the GL path's blendFunc + depthMask dance,
  // as explicit states.
  D3D11_BLEND_DESC blendDescription{};
  blendDescription.RenderTarget[0].BlendEnable = TRUE;
  blendDescription.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
  blendDescription.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
  blendDescription.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
  blendDescription.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_SRC_ALPHA;
  blendDescription.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
  blendDescription.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
  blendDescription.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
  result = impl_->device->CreateBlendState(&blendDescription, &impl_->blendState);
  if (FAILED(result)) {
    error = "CreateBlendState failed";
    shutdown();
    return false;
  }
  D3D11_DEPTH_STENCIL_DESC depthStateDescription{};
  depthStateDescription.DepthEnable = TRUE;
  depthStateDescription.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
  depthStateDescription.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
  result = impl_->device->CreateDepthStencilState(&depthStateDescription, &impl_->opaqueDepthState);
  if (FAILED(result)) {
    error = "CreateDepthStencilState(opaque) failed";
    shutdown();
    return false;
  }
  depthStateDescription.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
  result = impl_->device->CreateDepthStencilState(&depthStateDescription, &impl_->translucentDepthState);
  if (FAILED(result)) {
    error = "CreateDepthStencilState(translucent) failed";
    shutdown();
    return false;
  }
  D3D11_RASTERIZER_DESC rasterizerDescription{};
  rasterizerDescription.FillMode = D3D11_FILL_SOLID;
  rasterizerDescription.CullMode = D3D11_CULL_BACK;
  // FALSE (the D3D11 default) is the GL-equivalent choice, not an oversight:
  // D3D11's y-down viewport mirrors GL's y-up window space, so clockwise
  // winding here classifies the same triangles GL's CCW front face does.
  rasterizerDescription.FrontCounterClockwise = FALSE;
  rasterizerDescription.DepthClipEnable = TRUE;
  result = impl_->device->CreateRasterizerState(&rasterizerDescription, &impl_->rasterizerState);
  if (FAILED(result)) {
    error = "CreateRasterizerState failed";
    shutdown();
    return false;
  }
  rasterizerDescription.CullMode = D3D11_CULL_NONE;  // the depth pass draws both sides, like GL
  result = impl_->device->CreateRasterizerState(&rasterizerDescription, &impl_->shadowRasterizerState);
  if (FAILED(result)) {
    error = "CreateRasterizerState(shadow) failed";
    shutdown();
    return false;
  }
  if (!impl_->createTargets(options.width, options.height, error)) {
    shutdown();
    return false;
  }
  impl_->initialized = true;
  return true;
}

void D3D11Renderer::shutdown() {
  if (impl_ == nullptr) return;
  impl_->initialized = false;
  impl_->meshes.clear();
  impl_->dynamicMeshes.clear();
  impl_->textures.clear();
  impl_->renderTarget.Reset();
  impl_->depthView.Reset();
  impl_->depthTexture.Reset();
  impl_->constantBuffer.Reset();
  impl_->shadowConstantBuffer.Reset();
  impl_->shadowTexture.Reset();
  impl_->shadowDepthView.Reset();
  impl_->shadowView.Reset();
  impl_->shadowSampler.Reset();
  impl_->blendState.Reset();
  impl_->opaqueDepthState.Reset();
  impl_->translucentDepthState.Reset();
  impl_->rasterizerState.Reset();
  impl_->shadowRasterizerState.Reset();
  impl_->depthVertexShader.Reset();
  impl_->inputLayout.Reset();
  impl_->vertexShader.Reset();
  impl_->pixelShader.Reset();
  impl_->swapChain.Reset();
  impl_->context.Reset();
  impl_->device.Reset();
  impl_->adapter.clear();
  impl_->featureLevel = "D3D_FEATURE_LEVEL_11_0";
  impl_->dedicatedVideoMemory = 0U;
}

bool D3D11Renderer::ready() const { return impl_ != nullptr && impl_->initialized; }

bool D3D11Renderer::resize(i32 width, i32 height, std::string& error) {
  if (!ready()) {
    error = "D3D11 renderer is not initialized";
    return false;
  }
  if (width <= 0 || height <= 0) {
    error = "D3D11 resize dimensions must be positive";
    return false;
  }
  impl_->context->OMSetRenderTargets(0, nullptr, nullptr);
  impl_->renderTarget.Reset();
  impl_->depthView.Reset();
  impl_->depthTexture.Reset();
  HRESULT result = impl_->swapChain->ResizeBuffers(0, static_cast<UINT>(width), static_cast<UINT>(height),
                                                   DXGI_FORMAT_UNKNOWN, 0);
  if (FAILED(result)) {
    error = "ResizeBuffers failed";
    return false;
  }
  impl_->options.width = width;
  impl_->options.height = height;
  return impl_->createTargets(width, height, error);
}

bool D3D11Renderer::render(const RenderScene& scene, i32 width, i32 height, std::string& error) {
  if (!ready()) {
    error = "D3D11 renderer is not initialized";
    return false;
  }
  if (width <= 0 || height <= 0) {
    error = "D3D11 render dimensions must be positive";
    return false;
  }
  if (width != impl_->options.width || height != impl_->options.height) {
    if (!resize(width, height, error)) return false;
  }

  // Resolve every object's GPU upload ONCE, shared by the shadow pass and
  // the colour pass — the GL path's structure (stage 53). A dynamic mesh
  // is re-uploaded here and only here, so both passes draw the same,
  // current vertices; static geometry keeps the pointer cache.
  std::unordered_map<const Image*, u64> frameTextureSignatures;
  const usize dynamicCount = static_cast<usize>(std::count_if(
      scene.objects.begin(), scene.objects.end(),
      [](const RenderObject& object) { return object.mesh != nullptr && object.dynamic; }));
  impl_->dynamicMeshes.reserve(dynamicCount);  // before storing slot addresses
  std::vector<const MeshGpu*> uploads;
  uploads.reserve(scene.objects.size());
  usize dynamicCursor = 0U;
  for (const RenderObject& object : scene.objects) {
    if (object.mesh == nullptr) {
      uploads.push_back(nullptr);
      continue;
    }
    if (object.dynamic) {
      if (dynamicCursor >= impl_->dynamicMeshes.size()) impl_->dynamicMeshes.emplace_back();
      MeshGpu& slot = impl_->dynamicMeshes[dynamicCursor++];
      slot.vertexBuffer.Reset();
      slot.indexBuffer.Reset();
      slot.indexCount = 0U;
      if (!impl_->uploadMesh(*object.mesh, slot, error)) return false;
      uploads.push_back(&slot);
    } else {
      auto found = impl_->meshes.find(object.mesh);
      if (found == impl_->meshes.end()) {
        MeshGpu gpu;
        if (!impl_->uploadMesh(*object.mesh, gpu, error)) return false;
        found = impl_->meshes.emplace(object.mesh, std::move(gpu)).first;
      }
      uploads.push_back(&found->second);
    }
  }

  // Both projections arrive z-remapped to D3D11's [0, 1] clip depth (the
  // scene contract uses GL's [-1, 1]); see d3d11DepthRemap().
  const Mat4 depthRemap = d3d11DepthRemap();
  const Mat4 viewProjection = depthRemap * scene.projection * scene.view;
  const Mat4 lightViewProjection = depthRemap * Renderer::shadowViewProjection(scene);

  const auto bindMesh = [&](const MeshGpu* mesh) {
    const UINT stride = sizeof(Vertex);
    const UINT offset = 0U;
    ID3D11Buffer* vertexBuffer = mesh->vertexBuffer.Get();
    impl_->context->IASetVertexBuffers(0, 1, &vertexBuffer, &stride, &offset);
    impl_->context->IASetIndexBuffer(mesh->indexBuffer.Get(), DXGI_FORMAT_R32_UINT, 0);
  };

  if (impl_->shadowEnabled) {
    impl_->context->OMSetRenderTargets(0, nullptr, impl_->shadowDepthView.Get());
    impl_->context->ClearDepthStencilView(impl_->shadowDepthView.Get(), D3D11_CLEAR_DEPTH, 1.0F, 0);
    const D3D11_VIEWPORT shadowViewport{0.0F, 0.0F, static_cast<float>(kD3D11ShadowMapSize),
                                        static_cast<float>(kD3D11ShadowMapSize), 0.0F, 1.0F};
    impl_->context->RSSetViewports(1, &shadowViewport);
    impl_->context->RSSetState(impl_->shadowRasterizerState.Get());
    impl_->context->OMSetDepthStencilState(impl_->opaqueDepthState.Get(), 0);
    impl_->context->IASetInputLayout(impl_->inputLayout.Get());
    impl_->context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    impl_->context->VSSetShader(impl_->depthVertexShader.Get(), nullptr, 0);
    impl_->context->PSSetShader(nullptr, nullptr, 0);
    impl_->context->VSSetConstantBuffers(0, 1, impl_->shadowConstantBuffer.GetAddressOf());
    for (usize i = 0; i < scene.objects.size(); ++i) {
      if (uploads[i] == nullptr) continue;
      D3D11_MAPPED_SUBRESOURCE mapped{};
      if (FAILED(impl_->context->Map(impl_->shadowConstantBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0,
                                     &mapped))) {
        error = "Map(shadow constants) failed";
        return false;
      }
      ShadowConstants constants{};
      copyMat4ColumnMajor(constants.model, scene.objects[i].model);
      copyMat4ColumnMajor(constants.lightViewProjection, lightViewProjection);
      std::memcpy(mapped.pData, &constants, sizeof(constants));
      impl_->context->Unmap(impl_->shadowConstantBuffer.Get(), 0);
      bindMesh(uploads[i]);
      impl_->context->DrawIndexed(uploads[i]->indexCount, 0, 0);
    }
  }

  const float clear[] = {0.05F, 0.05F, 0.06F, 1.0F};  // the GL path's clear colour
  ID3D11RenderTargetView* renderTargets[] = {impl_->renderTarget.Get()};
  impl_->context->OMSetRenderTargets(1, renderTargets, impl_->depthView.Get());
  impl_->context->ClearRenderTargetView(impl_->renderTarget.Get(), clear);
  impl_->context->ClearDepthStencilView(impl_->depthView.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0F,
                                        0);
  const D3D11_VIEWPORT viewport{0.0F, 0.0F, static_cast<float>(width), static_cast<float>(height), 0.0F, 1.0F};
  impl_->context->RSSetViewports(1, &viewport);
  impl_->context->RSSetState(impl_->rasterizerState.Get());
  impl_->context->IASetInputLayout(impl_->inputLayout.Get());
  impl_->context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  impl_->context->VSSetShader(impl_->vertexShader.Get(), nullptr, 0);
  impl_->context->PSSetShader(impl_->pixelShader.Get(), nullptr, 0);
  impl_->context->VSSetConstantBuffers(0, 1, impl_->constantBuffer.GetAddressOf());
  impl_->context->PSSetConstantBuffers(0, 1, impl_->constantBuffer.GetAddressOf());
  impl_->context->OMSetDepthStencilState(impl_->opaqueDepthState.Get(), 0);
  impl_->context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFFU);  // opaque: blending off
  ID3D11ShaderResourceView* shadowResource = impl_->shadowView.Get();
  impl_->context->PSSetShaderResources(1, 1, &shadowResource);
  impl_->context->PSSetSamplers(1, 1, impl_->shadowSampler.GetAddressOf());

  const auto drawObject = [&](usize index) -> bool {
    const RenderObject& object = scene.objects[index];

  TextureGpu* texture = nullptr;
  if (object.texture != nullptr) {
    auto textureFound = impl_->textures.find(object.texture);
    auto signatureFound = frameTextureSignatures.find(object.texture);
    if (signatureFound == frameTextureSignatures.end()) {
      signatureFound =
          frameTextureSignatures.emplace(object.texture, textureSignature(*object.texture)).first;
    }
    const u64 signature = signatureFound->second;
    if (textureFound == impl_->textures.end() || textureFound->second.signature != signature) {
      TextureGpu gpu;
      if (!impl_->uploadTexture(*object.texture, gpu, error)) return false;
      if (textureFound == impl_->textures.end()) {
        textureFound = impl_->textures.emplace(object.texture, std::move(gpu)).first;
      } else {
        textureFound->second = std::move(gpu);
      }
    }
    texture = &textureFound->second;
  }

    D3D11_MAPPED_SUBRESOURCE mapped{};
    const HRESULT mapResult =
        impl_->context->Map(impl_->constantBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped);
    if (FAILED(mapResult)) {
      error = "Map(frame constants) failed";
      return false;
    }
    D3D11FrameConstants constants{};
    packD3D11FrameConstants(constants, scene, object, texture != nullptr, viewProjection,
                            lightViewProjection, impl_->shadowEnabled);
    std::memcpy(mapped.pData, &constants, sizeof(constants));
    impl_->context->Unmap(impl_->constantBuffer.Get(), 0);

    ID3D11ShaderResourceView* shaderResource = texture != nullptr ? texture->view.Get() : nullptr;
    ID3D11SamplerState* sampler = texture != nullptr ? texture->sampler.Get() : nullptr;
    impl_->context->PSSetShaderResources(0, 1, &shaderResource);
    impl_->context->PSSetSamplers(0, 1, &sampler);

    bindMesh(uploads[index]);
    impl_->context->DrawIndexed(uploads[index]->indexCount, 0, 0);
    return true;
  };

  // Opaque first (they own the depth buffer), then translucent surfaces
  // far-to-near with alpha blending and no depth write — exactly like the
  // GL and software paths.
  for (usize i = 0; i < scene.objects.size(); ++i) {
    if (uploads[i] == nullptr || scene.objects[i].alpha < 1.0) continue;
    if (!drawObject(i)) return false;
  }
  std::vector<usize> translucent;
  for (usize i = 0; i < scene.objects.size(); ++i) {
    if (uploads[i] != nullptr && scene.objects[i].alpha < 1.0) translucent.push_back(i);
  }
  if (!translucent.empty()) {
    std::stable_sort(translucent.begin(), translucent.end(), [&](usize a, usize b) {
      const Vec3 pa = scene.objects[a].model * Vec3{0.0, 0.0, 0.0};
      const Vec3 pb = scene.objects[b].model * Vec3{0.0, 0.0, 0.0};
      return (pa - scene.cameraPosition).lengthSquared() >
             (pb - scene.cameraPosition).lengthSquared();
    });
    impl_->context->OMSetBlendState(impl_->blendState.Get(), nullptr, 0xFFFFFFFFU);
    impl_->context->OMSetDepthStencilState(impl_->translucentDepthState.Get(), 0);
    for (const usize index : translucent) {
      if (!drawObject(index)) return false;
    }
  }

  const HRESULT presentResult = impl_->swapChain->Present(impl_->options.vsync ? 1U : 0U, 0U);
  if (FAILED(presentResult)) {
    if (presentResult == DXGI_ERROR_DEVICE_REMOVED || presentResult == DXGI_ERROR_DEVICE_RESET) {
      error = "D3D11 device was removed or reset";
      shutdown();
    } else {
      error = "IDXGISwapChain::Present failed";
    }
    return false;
  }
  return true;
}


void D3D11Renderer::setShadowEnabled(bool enabled) {
  if (impl_ != nullptr) impl_->shadowEnabled = enabled;
}

bool D3D11Renderer::shadowEnabled() const { return impl_ != nullptr && impl_->shadowEnabled; }

void D3D11Renderer::setVsync(bool enabled) {
  if (impl_ != nullptr) impl_->options.vsync = enabled;
}

bool D3D11Renderer::vsync() const { return impl_ != nullptr && impl_->options.vsync; }

const std::string& D3D11Renderer::adapterName() const {
  static const std::string unavailable = "D3D11 unavailable";
  return impl_ != nullptr ? impl_->adapter : unavailable;
}

const std::string& D3D11Renderer::featureLevelName() const {
  static const std::string unavailable = "D3D11 unavailable";
  return impl_ != nullptr ? impl_->featureLevel : unavailable;
}

u64 D3D11Renderer::dedicatedVideoMemoryBytes() const {
  return impl_ != nullptr ? impl_->dedicatedVideoMemory : 0U;
}

}  // namespace kimia

#else

namespace kimia {

struct D3D11Renderer::Impl {
  bool shadowEnabled = true;
};

D3D11Renderer::D3D11Renderer() : impl_(new Impl()) {}
D3D11Renderer::~D3D11Renderer() = default;

bool D3D11Renderer::initialize(const D3D11Options&, std::string& error) {
  error = "D3D11 is only available on Windows";
  return false;
}

void D3D11Renderer::shutdown() {}
bool D3D11Renderer::ready() const { return false; }
bool D3D11Renderer::resize(i32, i32, std::string& error) {
  error = "D3D11 is only available on Windows";
  return false;
}
bool D3D11Renderer::render(const RenderScene&, i32, i32, std::string& error) {
  error = "D3D11 is only available on Windows";
  return false;
}
void D3D11Renderer::setShadowEnabled(bool enabled) {
  if (impl_ != nullptr) impl_->shadowEnabled = enabled;
}
bool D3D11Renderer::shadowEnabled() const { return impl_ != nullptr && impl_->shadowEnabled; }
void D3D11Renderer::setVsync(bool) {}
bool D3D11Renderer::vsync() const { return false; }
const std::string& D3D11Renderer::adapterName() const {
  static const std::string unavailable = "D3D11 unavailable";
  return unavailable;
}
const std::string& D3D11Renderer::featureLevelName() const {
  static const std::string unavailable = "D3D11 unavailable";
  return unavailable;
}
u64 D3D11Renderer::dedicatedVideoMemoryBytes() const { return 0U; }

}  // namespace kimia

#endif
