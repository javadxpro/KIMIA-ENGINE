// D3D11 frame constants (stage 53): the host-side half of the Windows
// backend's scene-contract parity. The HLSL itself needs a Windows GPU
// and is validated by cross-compilation, not here; what CAN be pinned on
// every host is the constant-buffer layout the shaders declare, the
// depth-remap the pack relies on, the field-for-field values copied from
// RenderScene/RenderObject (the same values the GL path uploads), the
// point-light clamp, and the unavailable backend's soft failure.
#include <kimia/D3D11Renderer.h>
#include <kimia_test.h>

#include "../../Engine/Renderer/src/D3D11FrameConstants.h"

#include <cmath>
#include <string>
#include <vector>

namespace {

using kimia::Mat4;
using kimia::PointLight;
using kimia::RenderObject;
using kimia::RenderScene;
using kimia::Vec3;
using kimia::f32;

bool nearF(f32 a, f32 b) { return std::abs(a - b) <= 1e-6F; }

bool near3(const f32 (&v)[4], f32 x, f32 y, f32 z) {
  return nearF(v[0], x) && nearF(v[1], y) && nearF(v[2], z);
}

}  // namespace

KIMIA_TEST(d3d11_frame_constants_layout_matches_the_hlsl_cbuffer) {
  // 4 matrices (256 B) + 12 float4 rows (192 B) + 2x8 light rows (256 B).
  // If this ever changes, the matching declaration in D3D11Renderer.cpp's
  // shared cbuffer must change in the same commit.
  static_assert(sizeof(kimia::D3D11FrameConstants) == 704U, "cbuffer layout drift");
  KIMIA_REQUIRE(kimia::kD3D11ShadowMapSize == 1024);
  KIMIA_REQUIRE(kimia::kMaxPointLights == 8U);
}

KIMIA_TEST(d3d11_depth_remap_maps_clip_z_into_01) {
  const Mat4 remap = kimia::d3d11DepthRemap();
  const kimia::Vec4 nearPoint = remap * kimia::Vec4{0.25, -0.5, -1.0, 1.0};
  const kimia::Vec4 farPoint = remap * kimia::Vec4{0.25, -0.5, 1.0, 1.0};
  const kimia::Vec4 widePoint = remap * kimia::Vec4{0.5, 0.5, 0.0, 2.0};
  KIMIA_REQUIRE(nearF(static_cast<f32>(nearPoint.z), 0.0F));
  KIMIA_REQUIRE(nearF(static_cast<f32>(farPoint.z), 1.0F));
  KIMIA_REQUIRE(nearF(static_cast<f32>(widePoint.z), 1.0F));  // 0.5*0 + 0.5*2
  KIMIA_REQUIRE(nearF(static_cast<f32>(widePoint.w), 2.0F));
  KIMIA_REQUIRE(nearF(static_cast<f32>(widePoint.x), 0.5F));
}

KIMIA_TEST(d3d11_pack_fills_material_and_scene_fields) {
  RenderScene scene;
  scene.lightDirection = Vec3{0.0, -2.0, 0.0};  // packed normalized, like GL uploads
  scene.lightColor = Vec3{1.2, 1.0, 0.8};
  scene.ambient = 0.3;
  scene.ambientGround = Vec3{0.1, 0.2, 0.3};
  scene.cameraPosition = Vec3{1.0, 2.0, 3.0};
  scene.fogColor = Vec3{0.5, 0.6, 0.7};
  scene.fogDensity = 0.02;
  scene.fogHeightScale = 12.0;
  scene.fogSunTint = 0.4;
  scene.cineExposure = 1.1;
  scene.proceduralNoise = 0.7;
  scene.normalDetail = 2.5;
  scene.timeSeconds = 4.25;

  RenderObject object;
  object.model = Mat4::translation(Vec3{5.0, 6.0, 7.0});
  object.color = Vec3{0.9, 0.8, 0.7};
  object.roughness = 0.35;
  object.metallic = 0.85;
  object.alpha = 0.6;
  object.emissive = Vec3{2.0, 0.5, 0.25};
  object.clearcoat = 0.9;
  object.sheen = 0.4;
  object.subsurface = 0.55;
  object.wetness = 0.8;
  object.wind = 1.5;

  kimia::D3D11FrameConstants packed{};
  const Mat4 identity{};
  const Mat4 lightVp = Mat4::translation(Vec3{-1.0, -2.0, -3.0});
  kimia::packD3D11FrameConstants(packed, scene, object, true, identity, lightVp, true);

  // Matrices land column-major: identity VP, translated light VP, and the
  // object's translation in the translation column of `model`.
  KIMIA_REQUIRE(nearF(packed.viewProjection[0], 1.0F) && nearF(packed.viewProjection[5], 1.0F));
  KIMIA_REQUIRE(nearF(packed.viewProjection[10], 1.0F) && nearF(packed.viewProjection[15], 1.0F));
  KIMIA_REQUIRE(nearF(packed.lightViewProjection[12], -1.0F));
  KIMIA_REQUIRE(nearF(packed.lightViewProjection[13], -2.0F));
  KIMIA_REQUIRE(nearF(packed.lightViewProjection[14], -3.0F));
  KIMIA_REQUIRE(nearF(packed.model[12], 5.0F) && nearF(packed.model[14], 7.0F));
  // Normal matrix of a pure translation is the identity rotation block.
  KIMIA_REQUIRE(nearF(packed.normalMatrix[0], 1.0F) && nearF(packed.normalMatrix[12], 0.0F));

  KIMIA_REQUIRE(near3(packed.color, 0.9F, 0.8F, 0.7F) && nearF(packed.color[3], 1.0F));
  KIMIA_REQUIRE(near3(packed.emissive, 2.0F, 0.5F, 0.25F));
  KIMIA_REQUIRE(near3(packed.lightDirection, 0.0F, -1.0F, 0.0F));
  KIMIA_REQUIRE(near3(packed.lightColor, 1.2F, 1.0F, 0.8F));
  KIMIA_REQUIRE(near3(packed.ambientGround, 0.1F, 0.2F, 0.3F));
  KIMIA_REQUIRE(near3(packed.cameraPosition, 1.0F, 2.0F, 3.0F));
  KIMIA_REQUIRE(near3(packed.fogColor, 0.5F, 0.6F, 0.7F));
  KIMIA_REQUIRE(nearF(packed.material[0], 0.35F));
  KIMIA_REQUIRE(nearF(packed.material[1], 0.85F));
  KIMIA_REQUIRE(nearF(packed.material[2], 0.6F));
  KIMIA_REQUIRE(nearF(packed.material[3], 1.0F));  // hasTexture
  KIMIA_REQUIRE(nearF(packed.cine[0], 0.9F) && nearF(packed.cine[1], 0.4F));
  KIMIA_REQUIRE(nearF(packed.cine[2], 0.55F) && nearF(packed.cine[3], 0.8F));
  KIMIA_REQUIRE(nearF(packed.misc[0], 0.02F) && nearF(packed.misc[1], 12.0F));
  KIMIA_REQUIRE(nearF(packed.misc[2], 0.4F) && nearF(packed.misc[3], 1.1F));
  KIMIA_REQUIRE(nearF(packed.misc2[0], 0.3F) && nearF(packed.misc2[1], 0.7F));
  KIMIA_REQUIRE(nearF(packed.misc2[2], 2.5F) && nearF(packed.misc2[3], 0.0F));  // no lamps yet
  KIMIA_REQUIRE(nearF(packed.windTime[0], 1.5F) && nearF(packed.windTime[1], 4.25F));
  KIMIA_REQUIRE(nearF(packed.windTime[2], 1.0F));  // shadow on
  KIMIA_REQUIRE(nearF(packed.windTime[3], 1.0F / 1024.0F));

  // Without a texture the flag drops; with shadows off the gate drops.
  kimia::packD3D11FrameConstants(packed, scene, object, false, identity, lightVp, false);
  KIMIA_REQUIRE(nearF(packed.material[3], 0.0F));
  KIMIA_REQUIRE(nearF(packed.windTime[2], 0.0F));
}

KIMIA_TEST(d3d11_pack_clamps_point_lights_to_the_budget) {
  RenderScene scene;
  const RenderObject object{};
  for (kimia::i32 i = 0; i < 20; ++i) {
    scene.pointLights.push_back(PointLight{Vec3{static_cast<kimia::f64>(i), 1.0, 2.0},
                                           Vec3{0.5, 0.25, 0.125}, 3.0 + static_cast<kimia::f64>(i)});
  }
  kimia::D3D11FrameConstants packed{};
  const Mat4 identity{};
  kimia::packD3D11FrameConstants(packed, scene, object, false, identity, identity, false);
  KIMIA_REQUIRE(nearF(packed.misc2[3], 8.0F));  // kMaxPointLights, like GL's uniform array
  KIMIA_REQUIRE(near3(packed.pointLightPos[0], 0.0F, 1.0F, 2.0F));
  KIMIA_REQUIRE(nearF(packed.pointLightPos[0][3], 3.0F));   // radius rides in w
  KIMIA_REQUIRE(near3(packed.pointLightPos[7], 7.0F, 1.0F, 2.0F));
  KIMIA_REQUIRE(nearF(packed.pointLightPos[7][3], 10.0F));
  KIMIA_REQUIRE(near3(packed.pointLightColor[7], 0.5F, 0.25F, 0.125F));

  // Fewer lamps than the budget: the count says so and the tail is zeroed
  // (the shader loop breaks at the count, but zeroed rows stay harmless).
  scene.pointLights.resize(2);
  packed.pointLightPos[5][0] = 99.0F;
  kimia::packD3D11FrameConstants(packed, scene, object, false, identity, identity, false);
  KIMIA_REQUIRE(nearF(packed.misc2[3], 2.0F));
  KIMIA_REQUIRE(nearF(packed.pointLightPos[5][0], 0.0F));
  KIMIA_REQUIRE(nearF(packed.pointLightColor[5][0], 0.0F));
}

KIMIA_TEST(d3d11_unavailable_backend_fails_softly) {
  // On this host (and on any Windows host without an HWND) initialize must
  // refuse politely, ready() must say so, and the shadow toggle default
  // must match the GL renderer's (on).
  kimia::D3D11Renderer renderer;
  std::string error;
  KIMIA_REQUIRE(!renderer.initialize(kimia::D3D11Options{}, error));
  KIMIA_REQUIRE(!error.empty());
  KIMIA_REQUIRE(!renderer.ready());
  KIMIA_REQUIRE(renderer.shadowEnabled());
  renderer.setShadowEnabled(false);
  KIMIA_REQUIRE(!renderer.shadowEnabled());
  renderer.setShadowEnabled(true);
  KIMIA_REQUIRE(renderer.shadowEnabled());
  renderer.setVsync(false);
  KIMIA_REQUIRE(!renderer.vsync());
}
