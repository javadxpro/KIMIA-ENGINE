// kimia_raytrace — offline path-traced render preview for KIMIA worlds.
//
// Usage:
//   kimia_raytrace <world.kimia> <out.png> [--width N] [--height N]
//                  [--spp N] [--bounces N] [--eye x y z] [--target x y z]
//                  [--sun x y z] [--intensity F] [--sky F] [--exposure F]
//
// Renders the world with PBR direct light (Cook-Torrance GGX), soft sun
// shadows and path-traced global illumination. Pure CPU, deterministic:
// the same input produces a byte-identical PNG on any platform.

#include <kimia/AssetPipeline.h>
#include <kimia/ImagePipeline.h>
#include <kimia/Raytracer.h>
#include <kimia/Renderer.h>
#include <kimia/RenderSceneBuilder.h>
#include <kimia/World.h>
#include <kimia/WorldIO.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

namespace {

bool parseF64(const char* text, kimia::f64& out) {
  if (text == nullptr || *text == '\0') return false;
  char* end = nullptr;
  out = std::strtod(text, &end);
  return end != text && *end == '\0';
}

// Nearest texel in linear light, wrapping UVs — the same convention the
// software renderer samples with (SoftwareRenderer.cpp), so a posed frame
// wears the same textures as the live one.
kimia::Vec3 sampleTextureLinear(const kimia::Image& tex, kimia::f64 u, kimia::f64 v) {
  if (tex.width <= 0 || tex.height <= 0 || tex.channels < 3 || tex.pixels.empty()) {
    return kimia::Vec3{1.0, 1.0, 1.0};
  }
  const kimia::f64 wrappedU = u - std::floor(u);
  const kimia::f64 wrappedV = v - std::floor(v);
  kimia::i32 x = static_cast<kimia::i32>(wrappedU * static_cast<kimia::f64>(tex.width));
  kimia::i32 y = static_cast<kimia::i32>(wrappedV * static_cast<kimia::f64>(tex.height));
  if (x < 0) x = 0;
  if (y < 0) y = 0;
  if (x >= tex.width) x = tex.width - 1;
  if (y >= tex.height) y = tex.height - 1;
  const kimia::usize index = (static_cast<kimia::usize>(y) * static_cast<kimia::usize>(tex.width) +
                              static_cast<kimia::usize>(x)) *
                             static_cast<kimia::usize>(tex.channels);
  if (index + 2U >= tex.pixels.size()) return kimia::Vec3{1.0, 1.0, 1.0};
  return kimia::Vec3{kimia::srgbByteToLinear(tex.pixels[index]),
                     kimia::srgbByteToLinear(tex.pixels[index + 1U]),
                     kimia::srgbByteToLinear(tex.pixels[index + 2U])};
}

// Posed scene: opens the world as the published game does, steps the
// simulation so clips play and players run, then converts the exact render
// scene the live game draws (posed meshes, characters, ball) into ray-trace
// triangles, sampling each object's texture per vertex. Unlike
// buildFromWorld this never shows a bind-pose figure.
bool buildPosedScene(const std::string& worldPath, const std::string& assetsDir,
                     const std::string& profilesDir, kimia::i32 steps,
                     kimia::raytrace::RaytraceSettings& settings, bool applySky,
                     kimia::raytrace::RaytraceScene& out, std::string& error) {
  std::string profiles = profilesDir;
  std::error_code ec;
  if (profiles == "profiles" && !std::filesystem::is_directory("profiles", ec) &&
      std::filesystem::is_directory("Profiles", ec)) {
    profiles = "Profiles";
  }
  kimia::WorldEditor editor;
  editor.setImportDirectory(assetsDir);
  editor.setProfileDirectory(profiles);
  if (!editor.startPublished(worldPath, error)) return false;
  for (kimia::i32 i = 0; i < steps; ++i) editor.update(1.0 / 60.0);
  // The world's own weather and hour, while the editor is still alive.
  if (applySky) kimia::raytrace::applyWorldSky(editor.world(), settings);

  kimia::RenderSceneBuilder builder(editor.assetManager());
  kimia::RenderScene scene;
  builder.build(editor, scene);

  out = kimia::raytrace::RaytraceScene{};
  for (const kimia::RenderObject& object : scene.objects) {
    if (object.mesh == nullptr || object.alpha < 0.5) continue;
    const kimia::MeshData& mesh = *object.mesh;
    if (mesh.positions.empty() || mesh.indices.size() < 3U || mesh.indices.size() % 3U != 0U) continue;
    const bool hasUv = object.texture != nullptr && mesh.uvs.size() == mesh.positions.size();
    std::vector<kimia::Vec3> worldPos(mesh.positions.size());
    std::vector<kimia::Vec3> vertColor(mesh.positions.size());
    for (kimia::usize i = 0; i < mesh.positions.size(); ++i) {
      worldPos[i] = object.model * mesh.positions[i];
      kimia::Vec3 c = object.color;
      if (hasUv) {
        const kimia::Vec3 texel = sampleTextureLinear(*object.texture, mesh.uvs[i].x, mesh.uvs[i].y);
        c = kimia::Vec3{c.x * texel.x, c.y * texel.y, c.z * texel.z};
      }
      vertColor[i] = c;
    }
    for (kimia::usize t = 0; t + 2U < mesh.indices.size(); t += 3U) {
      const kimia::usize i0 = static_cast<kimia::usize>(mesh.indices[t]);
      const kimia::usize i1 = static_cast<kimia::usize>(mesh.indices[t + 1U]);
      const kimia::usize i2 = static_cast<kimia::usize>(mesh.indices[t + 2U]);
      if (i0 >= worldPos.size() || i1 >= worldPos.size() || i2 >= worldPos.size()) continue;
      const kimia::Vec3 avg{(vertColor[i0].x + vertColor[i1].x + vertColor[i2].x) / 3.0,
                            (vertColor[i0].y + vertColor[i1].y + vertColor[i2].y) / 3.0,
                            (vertColor[i0].z + vertColor[i1].z + vertColor[i2].z) / 3.0};
      out.addTriangle(worldPos[i0], worldPos[i1], worldPos[i2], avg, object.roughness, object.metallic,
                      object.emissive);
    }
  }
  if (out.triangleCount() == 0U) {
    error = "posed scene produced no triangles";
    return false;
  }
  return true;
}

void printUsage() {
  std::printf("usage: kimia_raytrace <world.kimia> <out.png> [options]\n");
  std::printf("  --width N      output width (default 480)\n");
  std::printf("  --height N     output height (default 360)\n");
  std::printf("  --spp N        samples per pixel (default 32)\n");
  std::printf("  --bounces N    indirect bounces (default 3)\n");
  std::printf("  --eye x y z    camera position\n");
  std::printf("  --target x y z camera look-at\n");
  std::printf("  --up x y z     camera up vector\n");
  std::printf("  --sun x y z    sun direction (overrides the world's own hour/weather)\n");
  std::printf("  --intensity F  sun intensity (default 2.2)\n");
  std::printf("  --sky F        sky environment intensity (default 0.6)\n");
  std::printf("  --exposure F   exposure multiplier (default 1.0)\n");
  std::printf("  --brute        skip the BVH (test hook)\n");
  std::printf("  --posed        play the world (clips animate, players run) and ray-trace that\n");
  std::printf("  --assets DIR   asset root for --posed (default assets)\n");
  std::printf("  --profiles DIR profile directory for --posed (default profiles)\n");
  std::printf("  --steps N      simulation steps of 1/60 s before a --posed frame (default 120)\n");
  std::printf("  --denoise N    denoiser iterations 0..6 (default 0)\n");
}

}  // namespace

int main(int argc, char** argv) {
  std::string worldPath;
  std::string outPath;
  kimia::raytrace::RaytraceSettings settings;
  kimia::raytrace::RaytraceCamera camera;
  bool bruteForce = false;
  bool sunOverridden = false;
  bool posed = false;
  std::string assetsDir = "assets";
  std::string profilesDir = "profiles";
  kimia::i32 posedSteps = 120;

  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    auto nextF64 = [&](kimia::f64& out) -> bool {
      if (i + 1 >= argc) return false;
      return parseF64(argv[++i], out);
    };
    auto nextVec3 = [&](kimia::Vec3& out) -> bool {
      kimia::f64 x = 0.0, y = 0.0, z = 0.0;
      if (i + 3 >= argc) return false;
      if (!parseF64(argv[++i], x) || !parseF64(argv[++i], y) || !parseF64(argv[++i], z)) return false;
      out = kimia::Vec3{x, y, z};
      return true;
    };
    auto nextStr = [&](std::string& out) -> bool {
      if (i + 1 >= argc) return false;
      out = argv[++i];
      return true;
    };
    kimia::f64 scalar = 0.0;
    if (arg == "--help" || arg == "-h") {
      printUsage();
      return 0;
    } else if (arg == "--width" && nextF64(scalar)) {
      settings.width = static_cast<kimia::i32>(scalar);
    } else if (arg == "--height" && nextF64(scalar)) {
      settings.height = static_cast<kimia::i32>(scalar);
    } else if (arg == "--spp" && nextF64(scalar)) {
      settings.samplesPerPixel = static_cast<kimia::i32>(scalar);
    } else if (arg == "--bounces" && nextF64(scalar)) {
      settings.maxBounces = static_cast<kimia::i32>(scalar);
    } else if (arg == "--eye" && nextVec3(camera.eye)) {
    } else if (arg == "--target" && nextVec3(camera.target)) {
    } else if (arg == "--up" && nextVec3(camera.up)) {
    } else if (arg == "--sun" && nextVec3(settings.sunDirection)) {
      sunOverridden = true;
    } else if (arg == "--intensity" && nextF64(settings.sunIntensity)) {
    } else if (arg == "--sky" && nextF64(settings.skyIntensity)) {
    } else if (arg == "--exposure" && nextF64(settings.exposure)) {
    } else if (arg == "--posed") {
      posed = true;
    } else if (arg == "--assets" && nextStr(assetsDir)) {
    } else if (arg == "--profiles" && nextStr(profilesDir)) {
    } else if (arg == "--steps" && nextF64(scalar)) {
      posedSteps = static_cast<kimia::i32>(scalar);
    } else if (arg == "--denoise" && nextF64(scalar)) {
      const kimia::i32 levels = static_cast<kimia::i32>(scalar);
      settings.denoiseIterations = levels < 0 ? 0U : (levels > 6 ? 6U : static_cast<unsigned>(levels));
    } else if (arg == "--brute") {
      bruteForce = true;
    } else if (!arg.empty() && arg[0] == '-') {
      std::fprintf(stderr, "unknown option: %s\n", arg.c_str());
      printUsage();
      return 1;
    } else if (worldPath.empty()) {
      worldPath = arg;
    } else if (outPath.empty()) {
      outPath = arg;
    } else {
      std::fprintf(stderr, "unexpected argument: %s\n", arg.c_str());
      printUsage();
      return 1;
    }
  }
  if (worldPath.empty() || outPath.empty()) {
    printUsage();
    return 1;
  }

  kimia::WorldData world;
  std::string error;
  kimia::raytrace::RaytraceScene scene;
  if (posed) {
    // Play the world first: animated clips and running players, exactly as
    // the live game draws them (buildFromWorld would show bind poses).
    if (!buildPosedScene(worldPath, assetsDir, profilesDir, posedSteps, settings, !sunOverridden, scene, error)) {
      std::fprintf(stderr, "ERROR building posed scene: %s\n", error.c_str());
      return 1;
    }
  } else {
    if (!kimia::WorldIO::loadFromFile(worldPath, world, error)) {
      std::fprintf(stderr, "ERROR %s: %s\n", worldPath.c_str(), error.c_str());
      return 1;
    }
    if (!kimia::raytrace::buildFromWorld(world, scene, error)) {
      std::fprintf(stderr, "ERROR building scene: %s\n", error.c_str());
      return 1;
    }
    if (!error.empty()) std::printf("note: %s\n", error.c_str());
  }

  // The world's own weather and hour light the render, unless the caller
  // overrode the sun on the command line.
  if (!sunOverridden) kimia::raytrace::applyWorldSky(world, settings);

  kimia::Image image;
  const auto started = std::chrono::steady_clock::now();
  if (!kimia::raytrace::render(scene, settings, camera, bruteForce, image)) {
    std::fprintf(stderr, "ERROR: render failed (empty scene or bad settings)\n");
    return 1;
  }
  const auto ended = std::chrono::steady_clock::now();
  const kimia::f64 seconds =
      static_cast<kimia::f64>(
          std::chrono::duration_cast<std::chrono::microseconds>(ended - started).count()) /
      1000000.0;

  if (!image.writePNG(outPath)) {
    std::fprintf(stderr, "ERROR: cannot write %s\n", outPath.c_str());
    return 1;
  }

  std::printf("RENDER %s -> %s | %dx%d | %d spp | %d bounces | %.2f s | %zu triangles\n", worldPath.c_str(),
              outPath.c_str(), settings.width, settings.height, settings.samplesPerPixel, settings.maxBounces,
              seconds, scene.triangleCount());
  return 0;
}
