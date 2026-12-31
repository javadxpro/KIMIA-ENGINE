#pragma once

// The D3D11 constant-buffer contract, factored out of D3D11Renderer.cpp so
// it can be unit-tested on hosts without Windows or a GPU (the same reason
// SoftwareClip.h lives next to the software rasteriser). The struct layout
// must match the HLSL cbuffer declaration in D3D11Renderer.cpp member for
// member: four column-major matrices, twelve float4 rows, then the two
// 8-light arrays — 704 bytes total, every member 16-byte aligned.

#include <kimia/Mat4.h>
#include <kimia/Renderer.h>
#include <kimia/Types.h>
#include <kimia/Vec.h>

namespace kimia {

// RenderScene uses the legacy OpenGL-style depth range [-1, 1]; D3D11 clip
// depth is [0, 1]. This matrix converts both view projections once per
// frame so game cameras never know which backend is active.
inline Mat4 d3d11DepthRemap() {
  Mat4 remap{};
  remap.at(2, 2) = 0.5;
  remap.at(3, 2) = 0.5;
  return remap;
}

// The shadow map resolution, shared by the depth target creation and the
// PCF texel size packed into the frame constants.
inline constexpr i32 kD3D11ShadowMapSize = 1024;

struct D3D11FrameConstants {
  f32 viewProjection[16]{};
  f32 model[16]{};
  f32 normalMatrix[16]{};
  f32 lightViewProjection[16]{};
  f32 color[4]{};            // object colour, rgb (w pinned to 1)
  f32 emissive[4]{};         // self-illumination, linear HDR rgb
  f32 lightDirection[4]{};   // key light direction (toward the light's origin)
  f32 lightColor[4]{};       // key light irradiance, linear
  f32 ambientGround[4]{};    // hemisphere ground bounce (zero = flat ambient)
  f32 cameraPosition[4]{};
  f32 fogColor[4]{};
  f32 material[4]{};         // x roughness, y metallic, z alpha, w hasTexture
  f32 cine[4]{};             // x clearcoat, y sheen, z subsurface, w wetness
  f32 misc[4]{};             // x fog density, y fog height scale, z fog sun tint, w exposure
  f32 misc2[4]{};            // x ambient, y procedural noise, z normal detail, w point light count
  f32 windTime[4]{};         // x wind sway, y time, z shadow on, w shadow texel size
  f32 pointLightPos[kMaxPointLights][4]{};    // xyz position, w radius
  f32 pointLightColor[kMaxPointLights][4]{};  // rgb
};

inline void copyMat4ColumnMajor(f32 (&destination)[16], const Mat4& source) {
  for (i32 column = 0; column < 4; ++column) {
    for (i32 row = 0; row < 4; ++row) {
      destination[column * 4 + row] = static_cast<f32>(source.at(column, row));
    }
  }
}

// Fills one object's constants. `viewProjection` and `lightViewProjection`
// are the frame's matrices AFTER d3d11DepthRemap() (render() computes them
// once per frame); everything else comes straight from the scene/object,
// with point lights clamped to the renderer's fixed budget — exactly the
// values the GL and software paths shade with.
inline void packD3D11FrameConstants(D3D11FrameConstants& out, const RenderScene& scene,
                                    const RenderObject& object, bool hasTexture,
                                    const Mat4& viewProjection, const Mat4& lightViewProjection,
                                    bool shadowOn) {
  copyMat4ColumnMajor(out.viewProjection, viewProjection);
  copyMat4ColumnMajor(out.model, object.model);
  copyMat4ColumnMajor(out.normalMatrix, object.model.inverseTranspose());
  copyMat4ColumnMajor(out.lightViewProjection, lightViewProjection);

  const auto fillVec4 = [](f32 (&target)[4], const Vec3& value, f32 w) {
    target[0] = static_cast<f32>(value.x);
    target[1] = static_cast<f32>(value.y);
    target[2] = static_cast<f32>(value.z);
    target[3] = w;
  };
  fillVec4(out.color, object.color, 1.0F);
  fillVec4(out.emissive, object.emissive, 0.0F);
  fillVec4(out.lightDirection, scene.lightDirection.normalized(), 0.0F);
  fillVec4(out.lightColor, scene.lightColor, 0.0F);
  fillVec4(out.ambientGround, scene.ambientGround, 0.0F);
  fillVec4(out.cameraPosition, scene.cameraPosition, 0.0F);
  fillVec4(out.fogColor, scene.fogColor, 0.0F);

  out.material[0] = static_cast<f32>(object.roughness);
  out.material[1] = static_cast<f32>(object.metallic);
  out.material[2] = static_cast<f32>(object.alpha);
  out.material[3] = hasTexture ? 1.0F : 0.0F;

  out.cine[0] = static_cast<f32>(object.clearcoat);
  out.cine[1] = static_cast<f32>(object.sheen);
  out.cine[2] = static_cast<f32>(object.subsurface);
  out.cine[3] = static_cast<f32>(object.wetness);

  out.misc[0] = static_cast<f32>(scene.fogDensity);
  out.misc[1] = static_cast<f32>(scene.fogHeightScale);
  out.misc[2] = static_cast<f32>(scene.fogSunTint);
  out.misc[3] = static_cast<f32>(scene.cineExposure);

  const usize lightCount =
      scene.pointLights.size() < kMaxPointLights ? scene.pointLights.size() : kMaxPointLights;
  out.misc2[0] = static_cast<f32>(scene.ambient);
  out.misc2[1] = static_cast<f32>(scene.proceduralNoise);
  out.misc2[2] = static_cast<f32>(scene.normalDetail);
  out.misc2[3] = static_cast<f32>(static_cast<i32>(lightCount));

  out.windTime[0] = static_cast<f32>(object.wind);
  out.windTime[1] = static_cast<f32>(scene.timeSeconds);
  out.windTime[2] = shadowOn ? 1.0F : 0.0F;
  out.windTime[3] = 1.0F / static_cast<f32>(kD3D11ShadowMapSize);

  for (usize i = 0; i < kMaxPointLights; ++i) {
    if (i < lightCount) {
      const PointLight& lamp = scene.pointLights[i];
      fillVec4(out.pointLightPos[i], lamp.position, static_cast<f32>(lamp.radius));
      fillVec4(out.pointLightColor[i], lamp.color, 0.0F);
    } else {
      for (i32 component = 0; component < 4; ++component) {
        out.pointLightPos[i][component] = 0.0F;
        out.pointLightColor[i][component] = 0.0F;
      }
    }
  }
}

}  // namespace kimia
