#pragma once

#include <kimia/GpuMesh.h>
#include <kimia/GraphicsTypes.h>
#include <kimia/Image.h>
#include <kimia/Mat4.h>
#include <kimia/Shader.h>
#include <kimia/Types.h>
#include <kimia/Vec.h>

#include <map>
#include <string>
#include <vector>

namespace kimia {

// One drawable object: a mesh plus its model matrix and material.
struct RenderObject {
  const MeshData* mesh = nullptr;
  Mat4 model;
  Vec3 color{1.0, 1.0, 1.0};
  f64 roughness = 0.5;
  // Cook-Torrance metalness, 0..1: 0 = dielectric (4% Fresnel), 1 = full
  // metal (no diffuse, Fresnel tinted by `color`). Defaults to 0 so every
  // scene built before PBR keeps its Lambert look.
  f64 metallic = 0.0;
  // Optional texture (stage 34). When set, the mesh's UVs choose a pixel
  // from this image and `color` tints it. Null means a plain colour, which
  // is what everything drawn before this existed still gets.
  //
  // Not owned: the caller keeps the image alive for the frame.
  const Image* texture = nullptr;
  // Self-illumination, LINEAR and HDR: added to the lit colour before the
  // tone mapper, independent of every light. A bright emissive (say 3.0)
  // reads as a light itself after tone mapping.
  Vec3 emissive{0.0, 0.0, 0.0};
  // Opacity: 1.0 is opaque; anything below blends over the frame (drawn
  // after opaque geometry, back-to-front, without writing depth).
  f64 alpha = 1.0;
  // The mesh's CONTENTS change from frame to frame (a posed character, a
  // stick figure re-sampled from its clip). The GPU renderers cache uploads
  // by mesh address, and a per-frame mesh is rebuilt at the SAME address
  // every frame (a node-based map hands the freed node straight back) — so
  // without this flag the GL and D3D11 paths kept drawing the first pose for
  // ever while the software rasteriser, which reads the vertices directly,
  // animated. A dynamic object is re-uploaded every frame into a reused slot
  // and never enters the pointer cache. Static geometry (the default) keeps
  // the zero-cost cached path.
  bool dynamic = false;
  // --- Cine pass (opt-in per object; all default off) -----------------------
  // Clearcoat weight 0..1: a polished lacquer lobe over the base BRDF (car
  // paint). See Pbr.h clearcoatRadiance.
  f64 clearcoat = 0.0;
  // Tangent-space normal map (linear data, NOT sRGB-decoded). When set it
  // wins over the height-gradient perturbation of the albedo.
  const Image* normalTexture = nullptr;
  // Procedural wetness 0..1 for asphalt/stone: low-frequency world-space
  // patches drop the roughness from dry (~0.85) through wet (~0.2) to
  // puddles (~0.04) and darken the albedo where the puddles sit. See
  // CinePost.h wetSurfaceAt. Zero keeps the authored scalar roughness.
  f64 wetness = 0.0;
  // Planar-reflection strength 0..1 for ground surfaces: the mirrored
  // scene (rendered from the mirrored world) is projected onto the
  // fragment and blurred by its roughness. Needs scene.planarReflection.
  f64 reflectivity = 0.0;
  // Advanced materials (opt-in): subsurface wrap 0..1 (skin, leaves),
  // fabric sheen 0..1 (kits, cloth), wind sway strength (metres at the
  // crown). See Pbr.h and CinePost.h windOffsetAt.
  f64 subsurface = 0.0;
  f64 sheen = 0.0;
  f64 wind = 0.0;
  // World-space velocity (m/s) for per-object motion blur: the screen
  // motion is this MINUS the camera velocity, so a tracking shot keeps the
  // tracked car sharp while the road smears past it.
  Vec3 velocity{0.0, 0.0, 0.0};
};

// A local point light: a finite lamp in the world. `color` is LINEAR light
// colour (it may exceed 1.0 — the filmic tone mapper rolls the excess off)
// and `radius` is the distance at which the light has fully fallen off.
struct PointLight {
  Vec3 position{0.0, 0.0, 0.0};
  Vec3 color{1.0, 1.0, 1.0};
  f64 radius = 5.0;
};

// The renderer's fixed point-light budget. The GL shader declares the same
// number of array uniforms and the software rasteriser caps to it too, so a
// scene can hand over as many lights as it likes without breaking a frame.
inline constexpr usize kMaxPointLights = 8;

// Everything the renderer needs to draw a frame.
struct RenderScene {
  std::vector<RenderObject> objects;
  Mat4 view;
  Mat4 projection;
  Vec3 lightDirection{-0.4, -0.8, -0.4};  // directional key light (normalized on use)
  // Key-light colour: LINEAR irradiance at a facing surface (1.0 = full
  // light). See the convention note in Pbr.h.
  Vec3 lightColor{1.0, 1.0, 1.0};
  Vec3 cameraPosition{0.0, 0.0, 0.0};
  f64 ambient = 0.25;
  // Local lights on top of the key light, added additively (no shadows in
  // this pass). Empty for every scene built before they existed.
  std::vector<PointLight> pointLights;
  // Distance fog (exponential-squared), linear-space: final = lerp(fogColor,
  // colour, exp(-(density * dist)^2)). density 0 disables it, which is the
  // default so every scene built before fog keeps its look.
  Vec3 fogColor{0.55, 0.6, 0.68};
  f64 fogDensity = 0.0;

  // --- Cine pass (the twelve-item finishing track; every field defaults
  // to OFF, so a scene built before this existed renders byte-identically)
  // 1. World-space procedural noise breakup of flat colour (0..1).
  f64 proceduralNoise = 0.0;
  // 2. Normal detail strength: per-pixel perturbation of the shading
  //    normal from the albedo height gradient (0 = off). ~2-3 reads well.
  f64 normalDetail = 0.0;
  // 5. Software shadow map with PCF softness (texel radius). The GL path
  //    always had shadows; the software rasteriser gains them here and
  //    the scene builder drops its blob-disc stand-ins when they are on.
  bool softwareShadows = false;
  f64 shadowSoftness = 2.0;
  // 9. Height fog: >0 is the fog's vertical scale (metres); 0 keeps the
  //    legacy exp2 distance fog. fogSunTint adds forward-scatter sun
  //    glow to the fog colour (0..1).
  f64 fogHeightScale = 0.0;
  f64 fogSunTint = 0.0;
  // 4. Screen-space ambient occlusion from the depth buffer.
  bool ssao = false;
  f64 ssaoStrength = 0.55;
  f64 ssaoRadius = 0.6;
  // 11. Emissive bloom: only pixels whose LINEAR radiance exceeded 1.0
  //     before tone mapping feed the blurred halo.
  bool bloom = false;
  f64 bloomStrength = 0.8;
  // 10. Per-object motion blur from the velocity buffer.
  bool motionBlur = false;
  Vec3 cameraVelocity{0.0, 0.0, 0.0};
  f64 motionBlurDt = 1.0 / 30.0;
  // 8. Planar reflection (mirrored-world render, projective sampling).
  bool planarReflection = false;
  f64 reflectionPlaneY = 0.0;
  // 12. Exposure applied in linear light just before the ACES fit.
  f64 cineExposure = 1.0;
  // 13. Hemisphere ground bounce: warm uplight colour (linear) blended
  // under the scalar ambient by the normal's up-facing factor — sand and
  // painted walls bounce golden light onto shadow sides. Zero vector
  // keeps the flat scalar ambient exactly as before.
  Vec3 ambientGround{0.0, 0.0, 0.0};
  // Seconds on the render clock: drives wind sway and animated water
  // detail. The builder stamps the editor's clock here.
  f64 timeSeconds = 0.0;
};

// Auxiliary buffers the software rasteriser can hand back for post work:
// NDC depth (1 = sky), per-pixel screen velocity in pixels/frame, and
// the per-pixel HDR excess above 1.0 that feeds the bloom pass.
struct SoftwareFrameBuffers {
  std::vector<f64> depth;
  std::vector<Vec2> velocity;
  std::vector<Vec3> excess;
};

// OpenGL 3.3 renderer: Cook-Torrance PBR + filmic tone mapping + key-light
// shadow map pass, PNG capture. Matches the software rasteriser pixel for
// pixel (same BRDF and display pipeline).
// Requires a current GL context (EGL pbuffer or window); initialize() reports
// failure otherwise and every call becomes a no-op.
class Renderer {
 public:
  Renderer() = default;
  ~Renderer();
  Renderer(const Renderer&) = delete;
  Renderer& operator=(const Renderer&) = delete;

  bool initialize(std::string& error);
  void shutdown();
  bool ready() const { return ready_; }

  void setShadowEnabled(bool enabled) { shadowEnabled_ = enabled; }
  bool shadowEnabled() const { return shadowEnabled_; }

  // --- Texture-cache counters (measurement only) ---------------------------
  //
  // A texture is signed at most once per frame, even when shared by many
  // objects. It is signed again on the next frame so edits remain visible.
  struct TextureStats {
    u64 lookups = 0U;        // textureFor() calls with a usable image
    u64 hits = 0U;           // answered from the cache, no upload
    u64 hashes = 0U;         // full-image signatures computed
    u64 bytesHashed = 0U;    // pixels those signatures walked over
    u64 uploads = 0U;        // textures actually (re)defined with texImage2D
    u64 bytesUploaded = 0U;  // RGBA bytes handed to the driver
  };
  const TextureStats& textureStats() const { return textureStats_; }
  void resetTextureStats() { textureStats_ = TextureStats{}; }

  void render(const RenderScene& scene, i32 width, i32 height);
  // Reads the framebuffer back as a top-down RGBA image (so a HUD can be
  // drawn on it before encoding); false when the renderer is not ready.
  bool captureImage(i32 width, i32 height, Image& outImage) const;
  bool capturePNG(i32 width, i32 height, std::vector<u8>& outPng) const;

  static Mat4 shadowViewProjection(const RenderScene& scene);

 private:
  struct TextureGpu {
    GLuint texture = 0;
    u64 signature = 0U;
  };

  const GpuMesh& meshFor(const MeshData* mesh);
  // The upload an object draws with this frame: the pointer cache for static
  // geometry, a freshly uploaded per-frame slot for a dynamic one (see
  // RenderObject::dynamic). Called once per object per frame by render().
  const GpuMesh& meshFor(const RenderObject& object);
  GLuint textureFor(const Image* image);

  Shader phong_;
  Shader depth_;
  std::map<const MeshData*, GpuMesh> gpuMeshes_;
  // Slots for dynamic meshes, reused frame after frame: slot i holds the i-th
  // dynamic object of the current frame. The vector only grows, so a steady
  // frame allocates no GL names and the count can never run away.
  std::vector<GpuMesh> dynamicMeshes_;
  usize dynamicCursor_ = 0U;
  std::map<const Image*, TextureGpu> gpuTextures_;
  std::map<const Image*, GLuint> frameTextures_;
  // Instrumentation for the cache above; see TextureStats.
  TextureStats textureStats_;
  GLuint shadowFbo_ = 0;
  GLuint shadowTexture_ = 0;
  bool ready_ = false;
  bool shadowEnabled_ = true;
};

// Is this GL_RENDERER string a driver that only ever rasterises on the CPU?
// Mesa hands out a working EGL context on machines with no GPU driver at all —
// llvmpipe answers `glGetString(GL_RENDERER)`, `glxinfo -B` says `Accelerated:
// no`, and the engine's GL path then does the same work the CPU rasteriser
// would, through a JIT and with a frame readback on top. So "GL: yes" is not
// the answer to "is the GPU being used?", and this is the one place that knows
// which names mean what. Matched case-insensitively and deliberately narrowly:
// a radeonsi string mentions LLVM too, and is hardware.
bool glRendererIsSoftware(const char* rendererString);

// CPU rasterizer: flat-shaded, z-buffered, perspective-correct. Runs anywhere
// (no GL needed) — this is the guaranteed display path on devices without a
// GPU driver (Termux software rendering).
bool renderSoftware(const RenderScene& scene, i32 width, i32 height, const Vec3& clearColor, Image& out,
                    SoftwareFrameBuffers* buffers = nullptr);

}  // namespace kimia
