#include <kimia/Renderer.h>

#include <kimia/Image.h>
#include <kimia/Shaders.h>

#include "TextureSignature.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>

namespace kimia {

namespace {

constexpr i32 kShadowSize = 1024;

struct Bounds {
  Vec3 lo{1e30, 1e30, 1e30};
  Vec3 hi{-1e30, -1e30, -1e30};
};

Bounds sceneBounds(const RenderScene& scene) {
  Bounds bounds;
  for (const RenderObject& object : scene.objects) {
    if (object.mesh == nullptr) continue;
    for (const Vec3& vertex : object.mesh->positions) {
      const Vec3 world = object.model * vertex;
      bounds.lo.x = std::min(bounds.lo.x, world.x);
      bounds.lo.y = std::min(bounds.lo.y, world.y);
      bounds.lo.z = std::min(bounds.lo.z, world.z);
      bounds.hi.x = std::max(bounds.hi.x, world.x);
      bounds.hi.y = std::max(bounds.hi.y, world.y);
      bounds.hi.z = std::max(bounds.hi.z, world.z);
    }
  }
  return bounds;
}

}  // namespace

Renderer::~Renderer() { shutdown(); }

Mat4 Renderer::shadowViewProjection(const RenderScene& scene) {
  const Bounds bounds = sceneBounds(scene);
  const Vec3 center = (bounds.lo + bounds.hi) * 0.5;
  const Vec3 extent = bounds.hi - bounds.lo;
  const f64 radius = extent.length() * 0.5 + 0.1;
  const Vec3 light = scene.lightDirection.normalized();
  const Vec3 up = std::abs(light.y) < 0.9 ? Vec3{0.0, 1.0, 0.0} : Vec3{1.0, 0.0, 0.0};
  const Mat4 lightView = Mat4::lookAt(center - light * radius, center, up);
  f64 minX = 1e30, maxX = -1e30, minY = 1e30, maxY = -1e30, minZ = 1e30, maxZ = -1e30;
  for (i32 i = 0; i < 8; ++i) {
    const Vec3 corner{bounds.lo.x + (i & 1 ? extent.x : 0.0), bounds.lo.y + (i & 2 ? extent.y : 0.0),
                      bounds.lo.z + (i & 4 ? extent.z : 0.0)};
    const Vec3 view = lightView * corner;
    minX = std::min(minX, view.x);
    maxX = std::max(maxX, view.x);
    minY = std::min(minY, view.y);
    maxY = std::max(maxY, view.y);
    minZ = std::min(minZ, view.z);
    maxZ = std::max(maxZ, view.z);
  }
  const f64 margin = radius * 0.1 + 0.01;
  const f64 nearPlane = std::max(0.01, -maxZ - margin);
  const f64 farPlane = -minZ + margin;
  return Mat4::orthographic(minX - margin, maxX + margin, minY - margin, maxY + margin, nearPlane, farPlane) *
         lightView;
}

bool glRendererIsSoftware(const char* rendererString) {
  if (rendererString == nullptr) return false;  // no name, no claim either way
  static constexpr const char* kCpuOnlyDrivers[] = {
      "llvmpipe",             // Mesa's JIT CPU rasteriser, the one a chroot gets
      "softpipe",             // Mesa's unoptimised reference path
      "swrast",               // classic OSMesa / DRI software
      "lavapipe",             // the same thing wearing Vulkan
      "swiftshader",          // Chrome's CPU GL
      "basic render driver",  // the Windows display adapter with no driver
      "software rasterizer",  // and the one that says it out loud
  };
  std::string name(rendererString);
  std::transform(name.begin(), name.end(), name.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  for (const char* needle : kCpuOnlyDrivers) {
    if (name.find(needle) != std::string::npos) return true;
  }
  return false;
}

bool Renderer::initialize(std::string& error) {
  shutdown();
  GLFunctions& gl = GLFunctions::instance();
  if (!gl.loaded()) {
    error = "no OpenGL available (GLFunctions not loaded)";
    return false;
  }
  if (!phong_.compile(shaders::phongVertex, shaders::phongFragment, error)) return false;
  if (!depth_.compile(shaders::depthVertex, shaders::depthFragment, error)) return false;

  gl.genTextures(1, &shadowTexture_);
  gl.bindTexture(GL_TEXTURE_2D, shadowTexture_);
  gl.texImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, kShadowSize, kShadowSize, 0, GL_DEPTH_COMPONENT,
                GL_UNSIGNED_INT, nullptr);
  gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
  gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
  gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
  gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
  gl.bindTexture(GL_TEXTURE_2D, 0);

  gl.genFramebuffers(1, &shadowFbo_);
  gl.bindFramebuffer(GL_FRAMEBUFFER, shadowFbo_);
  gl.framebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shadowTexture_, 0);
  const GLenum status = gl.checkFramebufferStatus(GL_FRAMEBUFFER);
  gl.bindFramebuffer(GL_FRAMEBUFFER, 0);
  if (status != GL_FRAMEBUFFER_COMPLETE) {
    error = "shadow framebuffer incomplete (status " + std::to_string(status) + ")";
    shutdown();
    return false;
  }
  ready_ = true;
  return true;
}

void Renderer::shutdown() {
  GLFunctions& gl = GLFunctions::instance();
  for (const auto& entry : gpuTextures_) {
    if (entry.second.texture != 0U) gl.deleteTextures(1, &entry.second.texture);
  }
  gpuTextures_.clear();
  frameTextures_.clear();
  gpuMeshes_.clear();
  dynamicMeshes_.clear();
  dynamicCursor_ = 0U;
  phong_.destroy();
  depth_.destroy();
  if (shadowFbo_ != 0) {
    gl.deleteFramebuffers(1, &shadowFbo_);
    shadowFbo_ = 0;
  }
  if (shadowTexture_ != 0) {
    gl.deleteTextures(1, &shadowTexture_);
    shadowTexture_ = 0;
  }
  ready_ = false;
}

void Renderer::render(const RenderScene& scene, i32 width, i32 height) {
  if (!ready_ || width <= 0 || height <= 0) return;
  GLFunctions& gl = GLFunctions::instance();
  frameTextures_.clear();
  const Mat4 viewProjection = scene.projection * scene.view;
  const Mat4 lightViewProjection = shadowViewProjection(scene);
  const Vec3 lightDirection = scene.lightDirection.normalized();

  // Every object's upload is resolved ONCE here and shared by the shadow pass
  // and the colour pass. A dynamic mesh is re-uploaded on this resolve (and
  // only here), so both passes draw the same, current, vertices.
  dynamicCursor_ = 0U;
  // Reserve BEFORE storing slot addresses: later growth would dangle uploads.
  const usize dynamicCount = static_cast<usize>(std::count_if(
      scene.objects.begin(), scene.objects.end(),
      [](const RenderObject& object) { return object.mesh != nullptr && object.dynamic; }));
  dynamicMeshes_.reserve(dynamicCount);
  std::vector<const GpuMesh*> uploads;
  uploads.reserve(scene.objects.size());
  for (const RenderObject& object : scene.objects) {
    uploads.push_back(object.mesh == nullptr ? nullptr : &meshFor(object));
  }

  if (shadowEnabled_) {
    gl.bindFramebuffer(GL_FRAMEBUFFER, shadowFbo_);
    gl.viewport(0, 0, kShadowSize, kShadowSize);
    gl.clear(GL_DEPTH_BUFFER_BIT);
    depth_.use();
    for (usize i = 0; i < scene.objects.size(); ++i) {
      if (uploads[i] == nullptr) continue;
      depth_.setMat4("uModel", scene.objects[i].model);
      depth_.setMat4("uLightViewProj", lightViewProjection);
      uploads[i]->draw();
    }
    gl.bindFramebuffer(GL_FRAMEBUFFER, 0);
  }

  gl.viewport(0, 0, width, height);
  gl.clearColor(0.05f, 0.05f, 0.06f, 1.0f);
  gl.clear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  gl.enable(GL_DEPTH_TEST);
  gl.depthFunc(GL_LEQUAL);
  gl.enable(GL_CULL_FACE);
  gl.cullFace(GL_BACK);
  gl.frontFace(GL_CCW);

  phong_.use();
  phong_.setMat4("uViewProj", viewProjection);
  phong_.setMat4("uLightViewProj", lightViewProjection);
  phong_.setVec3("uLightDir", lightDirection);
  phong_.setVec3("uLightColor", scene.lightColor);
  phong_.setVec3("uAmbient", Vec3{scene.ambient, scene.ambient, scene.ambient});
  phong_.setVec3("uAmbientGround", scene.ambientGround);
  phong_.setVec3("uCameraPos", scene.cameraPosition);
  phong_.setVec3("uFogColor", scene.fogColor);
  phong_.setFloat("uFogDensity", scene.fogDensity);
  phong_.setFloat("uProceduralNoise", static_cast<GLfloat>(scene.proceduralNoise));
  phong_.setFloat("uNormalDetail", static_cast<GLfloat>(scene.normalDetail));
  phong_.setFloat("uFogHeightScale", static_cast<GLfloat>(scene.fogHeightScale));
  phong_.setFloat("uFogSunTint", static_cast<GLfloat>(scene.fogSunTint));
  phong_.setFloat("uExposure", static_cast<GLfloat>(scene.cineExposure));
  phong_.setFloat("uShadowRadius", scene.softwareShadows ? static_cast<GLfloat>(scene.shadowSoftness) : 1.0f);
  gl.activeTexture(GL_TEXTURE0 + 1);
  gl.bindTexture(GL_TEXTURE_2D, shadowTexture_);
  phong_.setInt("uShadowMap", 1);
  phong_.setInt("uBaseTexture", 0);
  const usize lightCount =
      scene.pointLights.size() < kMaxPointLights ? scene.pointLights.size() : kMaxPointLights;
  phong_.setInt("uPointLightCount", static_cast<i32>(lightCount));
  for (usize i = 0; i < lightCount; ++i) {
    const PointLight& lamp = scene.pointLights[i];
    char name[40];
    std::snprintf(name, sizeof(name), "uPointLightPos[%zu]", i);
    phong_.setVec3(name, lamp.position);
    std::snprintf(name, sizeof(name), "uPointLightColor[%zu]", i);
    phong_.setVec3(name, lamp.color);
    std::snprintf(name, sizeof(name), "uPointLightRadius[%zu]", i);
    phong_.setFloat(name, lamp.radius);
  }
  auto drawObject = [&](usize index) {
    const RenderObject& object = scene.objects[index];
    phong_.setMat4("uModel", object.model);
    phong_.setMat4("uNormalMat", object.model.inverseTranspose());
    phong_.setVec3("uColor", object.color);
    phong_.setFloat("uRoughness", object.roughness);
    phong_.setFloat("uMetallic", object.metallic);
    phong_.setVec3("uEmissive", object.emissive);
    phong_.setFloat("uAlpha", object.alpha);
    phong_.setFloat("uClearcoat", static_cast<GLfloat>(object.clearcoat));
    phong_.setFloat("uSheen", static_cast<GLfloat>(object.sheen));
    phong_.setFloat("uSss", static_cast<GLfloat>(object.subsurface));
    phong_.setFloat("uWind", static_cast<GLfloat>(object.wind));
    phong_.setFloat("uTime", static_cast<GLfloat>(scene.timeSeconds));
    phong_.setFloat("uWetness", static_cast<GLfloat>(object.wetness));
    const GLuint texture = textureFor(object.texture);
    gl.activeTexture(GL_TEXTURE0);
    gl.bindTexture(GL_TEXTURE_2D, texture);
    phong_.setFloat("uHasTexture", texture != 0U ? 1.0 : 0.0);
    uploads[index]->draw();
  };

  // Opaque first (they own the depth buffer), then translucent surfaces
  // far-to-near with alpha blending and no depth write, exactly like the
  // software rasteriser.
  for (usize i = 0; i < scene.objects.size(); ++i) {
    if (uploads[i] == nullptr || scene.objects[i].alpha < 1.0) continue;
    drawObject(i);
  }
  std::vector<usize> translucent;
  for (usize i = 0; i < scene.objects.size(); ++i) {
    if (uploads[i] != nullptr && scene.objects[i].alpha < 1.0) translucent.push_back(i);
  }
  if (!translucent.empty()) {
    std::stable_sort(translucent.begin(), translucent.end(), [&](usize a, usize b) {
      const Vec3 pa = scene.objects[a].model * Vec3{0.0, 0.0, 0.0};
      const Vec3 pb = scene.objects[b].model * Vec3{0.0, 0.0, 0.0};
      return (pa - scene.cameraPosition).lengthSquared() > (pb - scene.cameraPosition).lengthSquared();
    });
    gl.enable(GL_BLEND);
    gl.blendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    gl.depthMask(false);
    for (const usize index : translucent) drawObject(index);
    gl.depthMask(true);
    gl.disable(GL_BLEND);
  }

  gl.activeTexture(GL_TEXTURE0);
  gl.bindTexture(GL_TEXTURE_2D, 0);
  gl.activeTexture(GL_TEXTURE0 + 1);
  gl.bindTexture(GL_TEXTURE_2D, 0);
  gl.disable(GL_CULL_FACE);
  gl.disable(GL_DEPTH_TEST);
}

const GpuMesh& Renderer::meshFor(const MeshData* mesh) {
  auto found = gpuMeshes_.find(mesh);
  if (found != gpuMeshes_.end()) return found->second;
  auto inserted = gpuMeshes_.emplace(mesh, GpuMesh{});
  inserted.first->second.upload(*mesh);
  return inserted.first->second;
}

const GpuMesh& Renderer::meshFor(const RenderObject& object) {
  if (!object.dynamic) return meshFor(object.mesh);
  // A dynamic mesh never enters the pointer cache: its address is the same
  // every frame while its vertices are not, which is exactly the case a
  // pointer key cannot tell apart. It takes the next per-frame slot instead.
  if (dynamicCursor_ >= dynamicMeshes_.size()) dynamicMeshes_.emplace_back();
  GpuMesh& slot = dynamicMeshes_[dynamicCursor_++];
  slot.upload(*object.mesh);
  return slot;
}

GLuint Renderer::textureFor(const Image* image) {
  if (image == nullptr || image->isEmpty() || image->width <= 0 || image->height <= 0 ||
      (image->channels != 3 && image->channels != 4)) {
    return 0U;
  }
  const usize pixelCount = static_cast<usize>(image->width) * static_cast<usize>(image->height);
  const usize required = pixelCount * static_cast<usize>(image->channels);
  if (image->pixels.size() < required) return 0U;

  ++textureStats_.lookups;
  const auto current = frameTextures_.find(image);
  if (current != frameTextures_.end()) {
    ++textureStats_.hits;
    return current->second;
  }

  GLFunctions& gl = GLFunctions::instance();
  const u64 signature = textureSignature(*image);
  ++textureStats_.hashes;
  textureStats_.bytesHashed += static_cast<u64>(image->pixels.size());
  auto found = gpuTextures_.find(image);
  if (found != gpuTextures_.end() && found->second.signature == signature) {
    ++textureStats_.hits;
    frameTextures_[image] = found->second.texture;
    return found->second.texture;
  }
  if (found != gpuTextures_.end() && found->second.texture != 0U) {
    gl.deleteTextures(1, &found->second.texture);
    found->second.texture = 0U;
  }

  std::vector<u8> rgba(pixelCount * 4U);
  for (usize i = 0; i < pixelCount; ++i) {
    const usize source = i * static_cast<usize>(image->channels);
    const usize destination = i * 4U;
    rgba[destination] = image->pixels[source];
    rgba[destination + 1U] = image->pixels[source + 1U];
    rgba[destination + 2U] = image->pixels[source + 2U];
    rgba[destination + 3U] = image->channels == 4 ? image->pixels[source + 3U] : 255U;
  }

  GLuint texture = 0U;
  gl.genTextures(1, &texture);
  if (texture == 0U) return 0U;
  gl.activeTexture(GL_TEXTURE0);
  gl.bindTexture(GL_TEXTURE_2D, texture);
  gl.pixelStorei(GL_UNPACK_ALIGNMENT, 1);
  gl.texImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(GL_RGBA), static_cast<GLsizei>(image->width),
                static_cast<GLsizei>(image->height), 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
  gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, static_cast<GLint>(GL_LINEAR_MIPMAP_LINEAR));
  gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, static_cast<GLint>(GL_LINEAR));
  gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, static_cast<GLint>(GL_REPEAT));
  gl.texParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, static_cast<GLint>(GL_REPEAT));
  gl.generateMipmap(GL_TEXTURE_2D);
  gl.bindTexture(GL_TEXTURE_2D, 0U);
  ++textureStats_.uploads;
  textureStats_.bytesUploaded += static_cast<u64>(rgba.size());

  TextureGpu& stored = gpuTextures_[image];
  stored.texture = texture;
  stored.signature = signature;
  frameTextures_[image] = texture;
  return texture;
}

bool Renderer::captureImage(i32 width, i32 height, Image& outImage) const {
  if (!ready_ || width <= 0 || height <= 0) return false;
  GLFunctions& gl = GLFunctions::instance();
  std::vector<u8> rgba(static_cast<usize>(width) * static_cast<usize>(height) * 4U);
  gl.pixelStorei(GL_PACK_ALIGNMENT, 1);
  gl.readPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
  outImage.width = width;
  outImage.height = height;
  outImage.channels = 4;
  outImage.pixels.resize(rgba.size());
  const usize rowBytes = static_cast<usize>(width) * 4U;
  for (i32 y = 0; y < height; ++y) {
    const usize src = static_cast<usize>(height - 1 - y) * rowBytes;
    const usize dst = static_cast<usize>(y) * rowBytes;
    for (usize i = 0; i < rowBytes; ++i) outImage.pixels[dst + i] = rgba[src + i];
  }
  return true;
}

bool Renderer::capturePNG(i32 width, i32 height, std::vector<u8>& outPng) const {
  Image image;
  if (!captureImage(width, height, image)) return false;
  outPng = image.encodePNG();
  return !outPng.empty();
}

}  // namespace kimia
