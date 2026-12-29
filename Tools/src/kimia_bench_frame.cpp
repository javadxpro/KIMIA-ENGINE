// kimia_bench_frame — where one frame of a real world actually goes.
//
// "Put more of the work on the GPU" is a decision about a budget, so it is
// asked with numbers: this tool runs the same three stages the frame loop runs
// (build the draw list, which is also where characters get posed; rasterise;
// encode the picture for the web client) and prints the milliseconds each one
// took, per frame. If a GL renderer can come up on this machine, the GPU
// variant of the middle stage is timed too — render + `glReadPixels` of the
// frame — so "is hardware GL worth it here?" is answered by the same table
// instead of by an opinion. On a machine whose only GL is Mesa's llvmpipe that
// column is the interesting one: it is a CPU rasteriser with a driver and a
// readback in front of it, and the number says whether that is a win or a loss.
//
// It is a benchmark, not a test: nothing asserts a wall-clock time, so a slow
// CI machine or a phone under thermal pressure can never fail the build over
// it. The tests pin the properties (RendererTests, ViewTests); this prints the
// cost. By default it measures the editor. --play starts the published
// match (including CPU skinning), and --move drives the local player. The
// measured fixed-step loop is not the browser/network or actual device FPS.
//
// Usage: kimia_bench_frame [world] [width] [height] [frames] [jpgQuality]
//                          [--play] [--move] [--assets directory]
//   world         *.kimia to load (default Worlds/street_iran.kimia)
//   width/height  frame size (default 640 480)
//   frames        total frames including five warm-ups (default 30)
//   jpgQuality    10..100 (default 80)
//   --play        run the world as a published match, rather than editor
//   --move        hold forward during --play
//   --assets      root for world-relative assets (default assets)
//
// The `texture bookkeeping` block is the Stage-0 baseline of the GPU-native
// texture work. It is measured, not modelled: the bench calls the very inline
// function `Renderer::textureFor` calls, over the images the world really
// loaded, and reports both the old per-object estimate and the present
// per-distinct-image estimate. It can be measured even without a GL context;
// actual GL stats are shown separately when a context exists.
#include <kimia/CameraController.h>
#include <kimia/EGL.h>
#include <kimia/Image.h>
#include <kimia/RenderSceneBuilder.h>
#include <kimia/Renderer.h>
#include <kimia/Vec.h>
#include <kimia/World.h>

// Private to the renderer on purpose: the bench measures the same signature
// function the GL cache uses, so it cannot drift from it. CMake adds
// Engine/Renderer/src to this target's include path for exactly that reason.
#include "TextureSignature.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace kimia;

namespace {

using Clock = std::chrono::steady_clock;

f64 elapsedMs(Clock::time_point start) {
  return std::chrono::duration<f64, std::milli>(Clock::now() - start).count();
}

// One sample per stage, summed over the measured frames.
struct Stages {
  f64 update = 0.0;
  f64 build = 0.0;
  f64 software = 0.0;
  f64 encode = 0.0;
  f64 gpu = 0.0;
  f64 firstBuild = 0.0;  // frame 0's build: where the asset decode lives
  usize frames = 0U;
  usize bytes = 0U;
  usize objects = 0U;
  usize posed = 0U;
  usize reused = 0U;
  u64 lastImageHash = 0U;
  u64 imageSequenceHash = 14695981039346656037ULL;
  usize textured = 0U;   // draw objects carrying an image (frame 0)
  usize texBytes = 0U;   // their pixels, counted once per reference
  usize triangles = 0U;  // summed over frame 0's draw objects
  usize vertices = 0U;
  f64 cineMs = 0.0;      // finishing flags' share is inside `software`
};

}  // namespace

int main(int argc, char** argv) {
  std::string worldPath = "Worlds/street_iran.kimia";
  std::string assetRoot = "assets";
  i32 width = 640, height = 480, frames = 30, quality = 80;
  bool play = false, move = false;
  std::string dumpDir;
  std::string triggerName;
  std::vector<std::string> positional;
  for (i32 i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--help") {
      std::printf("Usage: kimia_bench_frame [world] [width] [height] [frames] [quality] "
                  "[--play] [--move] [--assets directory] [--dump directory]\n");
      return 0;
    }
    if (arg == "--play") play = true;
    else if (arg == "--move") move = true;
    else if (arg == "--dump" && i + 1 < argc && argv[i + 1][0] != '\0' &&
             std::string(argv[i + 1]).rfind("--", 0U) != 0U) dumpDir = argv[++i];
    else if (arg == "--trigger" && i + 1 < argc && argv[i + 1][0] != '\0' &&
             std::string(argv[i + 1]).rfind("--", 0U) != 0U) triggerName = argv[++i];
    else if (arg == "--assets" && i + 1 < argc && argv[i + 1][0] != '\0' &&
             std::string(argv[i + 1]).rfind("--", 0U) != 0U) assetRoot = argv[++i];
    else if (arg.rfind("--", 0U) == 0U) {
      std::printf("unknown or incomplete option: %s\n", arg.c_str());
      return 1;
    } else positional.push_back(arg);
  }
  if (positional.size() > 5U || (move && !play)) {
    std::printf("too many arguments or --move without --play\n");
    return 1;
  }
  if (!positional.empty()) worldPath = positional[0];
  const auto number = [](const std::string& text, i32& value) {
    char* end = nullptr;
    const long parsed = std::strtol(text.c_str(), &end, 10);
    if (end == text.c_str() || *end != '\0' || parsed <= 0 || parsed > 1000000L) return false;
    value = static_cast<i32>(parsed);
    return true;
  };
  if ((positional.size() > 1U && !number(positional[1], width)) ||
      (positional.size() > 2U && !number(positional[2], height)) ||
      (positional.size() > 3U && !number(positional[3], frames)) ||
      (positional.size() > 4U && !number(positional[4], quality)) || width > 4096 || height > 4096) {
    std::printf("invalid width, height, frames or quality\n");
    return 1;
  }

  WorldEditor editor;
  editor.setImportDirectory(assetRoot);
  std::string error;
  const bool loaded = play ? editor.startPublished(worldPath, error) : editor.loadWorld(worldPath, error);
  if (!loaded) {
    std::printf("cannot load %s: %s\n", worldPath.c_str(), error.c_str());
    return 1;
  }
  if (move) editor.setMoveInput(0.0, -1.0);
  if (!triggerName.empty()) {
    // Trigger clocks only advance in Play time (see WorldEditor::update), so
    // a posed capture enters play mode first, editor-loaded or not.
    if (!play) editor.enterPlayMode();
    const u32 fired = editor.fireTrigger(triggerName);
    std::printf("trigger '%s' fired on %u binding(s)\n", triggerName.c_str(), fired);
  }

  RenderSceneBuilder sceneBuilder(editor.assetManager());
  CameraController camera;

  // Optional deterministic camera pin for framing captures (env-gated, off by
  // default): KIMIA_BENCH_YAW / KIMIA_BENCH_PITCH (radians) and
  // KIMIA_BENCH_DIST (metres) are re-applied after every camera update, so a
  // still can be composed exactly instead of being left to the home ease.
  const auto benchEnvOr = [](const char* name, f64 fallback) {
    const char* text = std::getenv(name);
    if (text == nullptr || *text == '\0') return fallback;
    char* end = nullptr;
    const f64 value = std::strtod(text, &end);
    return (end != text && *end == '\0') ? value : fallback;
  };
  const f64 benchYaw = benchEnvOr("KIMIA_BENCH_YAW", 0.0);
  const f64 benchPitch = benchEnvOr("KIMIA_BENCH_PITCH", -1.0);
  const f64 benchDist = benchEnvOr("KIMIA_BENCH_DIST", 0.0);
  const bool benchPinCamera = benchPitch >= 0.0 || benchDist > 0.0 || benchYaw != 0.0;
  // KIMIA_CINE=1 applies the same finishing flags as the app's capture path
  // (Examples/WorldEditorApp.cpp) so benchmark stills can be composed with
  // the full software cine stack: soft shadows, height fog, SSAO, bloom,
  // planar reflection, procedural/normal detail and the ACES exposure.
  const bool benchCine = benchEnvOr("KIMIA_CINE", 0.0) != 0.0;

  // The GL stage is only timed if a context comes up — which on a chroot with
  // no GPU driver means llvmpipe, and the table then shows what that costs.
  Renderer renderer;
  std::string glError;
  if (!GLFunctions::instance().loaded()) GLFunctions::instance().load();
  EGLContext egl;
  const bool haveGl = GLFunctions::instance().loaded() && egl.create(width, height);
  if (haveGl && !renderer.initialize(glError)) {
    std::printf("gl renderer unavailable: %s\n", glError.c_str());
  }
  const bool timeGpu = renderer.ready();
  const kimia::GLchar* glName =
      timeGpu ? GLFunctions::instance().getString(kimia::GL_RENDERER) : nullptr;

  std::printf("frame bench | world=%s | %dx%d | %d frames | jpg quality %d\n", worldPath.c_str(), width, height,
              frames, quality);
  std::printf("mode: %s | assets=%s | movement=%s\n", play ? "published match" : "editor",
              assetRoot.c_str(), move ? "forward" : "none");
  std::printf("gl: %s\n", timeGpu ? (glName != nullptr ? glName : "yes") : "no (software rasteriser only)");

  Stages stages;
  // The distinct images frame 0 drew, and how many objects referenced each.
  // `textureFor` is called per object, so the reference count is the
  // multiplier on the cost — the same shape the cache is keyed on.
  std::vector<const Image*> texImages;
  std::vector<usize> texRefs;
  for (i32 frame = 0; frame < frames; ++frame) {
    const f64 dt = 1.0 / 60.0;
    Clock::time_point t0 = Clock::now();
    camera.update(editor, dt);
    editor.setViewport(camera.viewport(width, height));
    editor.update(dt);
    f64 tUpdate = elapsedMs(t0);

    t0 = Clock::now();
    RenderScene scene;
    sceneBuilder.build(editor, scene);
    if (benchPinCamera) {
      CameraInput pin;
      pin.yawDelta = benchYaw - camera.rig().yaw;
      if (benchPitch >= 0.0) pin.pitchDelta = benchPitch - camera.rig().pitch;
      if (benchDist > 0.0) pin.zoom(benchDist / camera.distance());
      camera.applyInput(pin);
    }
    camera.applyTo(scene, width, height);
    if (benchCine) {
      Vec3 travel = scene.lightDirection.normalized();
      f64 horizLen = std::sqrt(travel.x * travel.x + travel.z * travel.z);
      if (horizLen < 1e-6) {
        travel.x = 0.6;
        travel.z = -0.35;
        horizLen = std::sqrt(travel.x * travel.x + travel.z * travel.z);
      }
      const f64 elev = 14.0 * 3.141592653589793 / 180.0;
      const f64 cosE = std::cos(elev);
      scene.lightDirection =
          Vec3{travel.x / horizLen * cosE, -std::sin(elev), travel.z / horizLen * cosE};
      scene.lightColor =
          Vec3{scene.lightColor.x * 4.2, scene.lightColor.y * 2.6, scene.lightColor.z * 1.35};
      scene.ambient = std::max(scene.ambient, 0.34);
      scene.ambientGround = Vec3{0.22, 0.155, 0.08};
      scene.proceduralNoise = 0.22;
      scene.normalDetail = 0.12;
      scene.softwareShadows = true;
      scene.shadowSoftness = 2.5;
      scene.fogColor = Vec3{0.55, 0.40, 0.25};
      scene.fogDensity = 0.008;
      scene.fogHeightScale = 3.0;
      scene.fogSunTint = 0.75;
      scene.ssao = true;
      scene.bloom = true;
      scene.motionBlur = true;
      scene.planarReflection = true;
      scene.reflectionPlaneY = 0.0;
      scene.cineExposure = 1.35;
    }
    f64 tBuild = elapsedMs(t0);

    if (frame == 0) {
      stages.firstBuild = tBuild;
      for (const RenderObject& object : scene.objects) {
        if (object.mesh != nullptr) {
          stages.triangles += object.mesh->indices.size() / 3U;
          stages.vertices += object.mesh->positions.size();
        }
        if (object.texture == nullptr) continue;
        ++stages.textured;
        stages.texBytes += static_cast<usize>(object.texture->pixels.size());
        const auto seen = std::find(texImages.begin(), texImages.end(), object.texture);
        if (seen == texImages.end()) {
          texImages.push_back(object.texture);
          texRefs.push_back(1U);
        } else {
          ++texRefs[static_cast<usize>(seen - texImages.begin())];
        }
      }
    }

    t0 = Clock::now();
    Image image;
    renderSoftware(scene, width, height, Vec3{0.05, 0.05, 0.06}, image);
    f64 tSoftware = elapsedMs(t0);

    f64 tGpu = 0.0;
    if (timeGpu) {
      t0 = Clock::now();
      renderer.render(scene, width, height);
      Image gpuImage;
      if (renderer.captureImage(width, height, gpuImage)) image = gpuImage;
      tGpu = elapsedMs(t0);
    }

    t0 = Clock::now();
    const std::vector<u8> jpg = image.encodeJPG(quality);
    f64 tEncode = elapsedMs(t0);

    // --dump directory: write every frame as frame_%03d.jpg so a human (or an
    // agent) can LOOK at the match, not just at its timings. The directory is
    // made by the caller; a missing one is silently skipped.
    if (!dumpDir.empty()) {
      char num[16];
      std::snprintf(num, sizeof(num), "%03d", frame);
      const std::string name = dumpDir + "/frame_" + num + ".jpg";
      if (std::FILE* f = std::fopen(name.c_str(), "wb")) {
        std::fwrite(jpg.data(), 1, jpg.size(), f);
        std::fclose(f);
      }
    }

    // The first frames warm the caches (asset reads, the first pose of every
    // character, the encoder's tables); they are not part of the average.
    if (frame < 5) continue;
    stages.update += tUpdate;
    stages.build += tBuild;
    stages.software += tSoftware;
    stages.encode += tEncode;
    stages.gpu += tGpu;
    stages.bytes += jpg.size();
    stages.objects = sceneBuilder.report().objects;
    stages.posed = sceneBuilder.report().posedCharacters;
    stages.reused = sceneBuilder.report().reusedMaterialPoses;
    // A deterministic frame checksum allows local before/after comparison;
    // it is outside the timed frame stages, and may vary across platforms.
    u64 hash = 14695981039346656037ULL;
    for (const u8 pixel : image.pixels) { hash ^= pixel; hash *= 1099511628211ULL; }
    stages.lastImageHash = hash;
    stages.imageSequenceHash ^= hash;
    stages.imageSequenceHash *= 1099511628211ULL;
    ++stages.frames;
  }

  if (stages.frames == 0U) {
    std::printf("no frames were measured (raise the frame count above the 5 warm-up frames)\n");
    return 1;
  }
  const f64 n = static_cast<f64>(stages.frames);
  const f64 total = (stages.update + stages.build + stages.software + stages.encode) / n;
  const f64 share = total > 0.0 ? total : 1e-9;  // never divide a 0 ms run
  std::printf("scene: %zu draw objects, %zu posed characters, %zu single-material poses reused\n",
              stages.objects, stages.posed, stages.reused);
  std::printf("geometry: %zu triangles, %zu vertices (frame-0 draw list) | cine: %s\n",
              stages.triangles, stages.vertices, benchCine ? "on (KIMIA_CINE=1)" : "off");
  std::printf("last measured image FNV-1a: %016llx (outside timing)\n",
              static_cast<unsigned long long>(stages.lastImageHash));
  std::printf("measured image sequence checksum (folded FNV-1a frame hashes): %016llx (outside timing)\n",
              static_cast<unsigned long long>(stages.imageSequenceHash));
  std::printf("  per frame    ms      share\n");
  std::printf("  world+camera %6.2f   %5.1f%%\n", stages.update / n, 100.0 * (stages.update / n) / share);
  std::printf("  scene build  %6.2f   %5.1f%%\n", stages.build / n, 100.0 * (stages.build / n) / share);
  std::printf("  software     %6.2f   %5.1f%%\n", stages.software / n, 100.0 * (stages.software / n) / share);
  std::printf("  jpg encode   %6.2f   %5.1f%%\n", stages.encode / n, 100.0 * (stages.encode / n) / share);
  if (timeGpu) {
    // Not added into `total`: it replaces the software row, it does not follow
    // it. This is the row that answers "is the GPU path worth switching to".
    std::printf("  gpu+reread   %6.2f   (replaces the software row: %.1fx of it)\n", stages.gpu / n,
                stages.software > 0.0 ? stages.gpu / stages.software : 0.0);
  }
  std::printf("  = frame      %6.2f ms  -> %.1f fps ceiling, %.1f kB jpeg\n", total, 1000.0 / share,
              static_cast<f64>(stages.bytes) / static_cast<f64>(stages.frames) / 1024.0);

  // --- Stage 0: what one frame pays for texture bookkeeping ----------------
  //
  // `textureFor` signs a whole image before it consults the cache, once per
  // textured object. That is the cost a revision key removes, and it is
  // invisible in every row above when there is no GL context — so it is
  // measured here, against the same inline function, instead of argued about.
  const AssetManager::Stats& assets = sceneBuilder.report().assets;
  std::printf("\ntexture bookkeeping (measured on this machine, not modelled)\n");
  std::printf("  assets: requests=%llu hits=%llu loads=%llu failures=%llu",
              static_cast<unsigned long long>(assets.requests), static_cast<unsigned long long>(assets.hits),
              static_cast<unsigned long long>(assets.loads), static_cast<unsigned long long>(assets.failures));
  std::printf("  -> %zu image(s) in frame 0, read through the cache; `loads` counts every\n", texImages.size());
  std::printf("     asset kind, and a file that was read once is never decoded twice.\n");
  const auto missing = editor.assetManager().missingAssets();
  const auto failedModels = sceneBuilder.failedAssets();
  std::printf("     failures include unsupported requests; %zu missing paths, %zu failed model paths.\n",
              missing.size(), failedModels.size());
  for (const auto& path : missing) std::printf("     missing: %s\n", path.c_str());
  for (const auto& failed : failedModels)
    std::printf("     failed model: %s: %s\n", failed.first.c_str(), failed.second.c_str());
  std::printf("  first-frame build %6.2f ms  (includes cold asset loads and decode)\n", stages.firstBuild);
  if (stages.textured == 0U) {
    std::printf("  draw objects with a texture: 0 of %zu -> this world never reaches the\n", stages.objects);
    std::printf("  GL texture cache at all, so a revision-keyed cache buys 0 ms here.\n");
    std::printf("  Worlds/kooche_abuzar.kimia is the textured case.\n");
  } else {
    f64 perFrame = 0.0, uniquePerFrame = 0.0;
    u64 sink = 0U;
    std::printf("  textured objects: %zu of %zu draw calls, %zu distinct images, %.1f MB per-reference\n",
                stages.textured, stages.objects, texImages.size(), static_cast<f64>(stages.texBytes) / 1e6);
    for (usize i = 0; i < texImages.size(); ++i) {
      const Image* image = texImages[i];
      f64 best = 1e30;
      for (i32 rep = 0; rep < 3; ++rep) {  // best of 3: a single pass is noise-
        const Clock::time_point t = Clock::now();  // sensitive, not variance-prone
        const u64 signature = textureSignature(*image);
        const f64 ms = elapsedMs(t);
        sink += signature;
        if (ms < best) best = ms;
      }
      const f64 cost = best * static_cast<f64>(texRefs[i]);
      perFrame += cost;
      uniquePerFrame += best;
      std::printf("  %4dx%-4d %6.2f MB  one signature %5.2f ms  x%zu objects -> %6.2f ms\n", image->width,
                  image->height, static_cast<f64>(image->pixels.size()) / 1e6, best, texRefs[i], cost);
    }
    if (sink == 0x1ULL) std::printf(" ");  // keeps every signature call live
    std::printf("  = legacy per-reference estimate %6.2f ms; per-distinct-image %6.2f ms\n",
                perFrame, uniquePerFrame);
    std::printf("    Renderer memoizes each image once per frame, not once per object.\n");
    std::printf("    These isolated estimates are NOT included in the software frame above.\n");
  }
  if (timeGpu) {
    const Renderer::TextureStats& stats = renderer.textureStats();
    const f64 all = static_cast<f64>(frames);  // every frame ran, warm-up included
    std::printf("  gl cache, over all frames: lookups=%llu hits=%llu hashes=%llu uploads=%llu\n",
                static_cast<unsigned long long>(stats.lookups), static_cast<unsigned long long>(stats.hits),
                static_cast<unsigned long long>(stats.hashes), static_cast<unsigned long long>(stats.uploads));
    std::printf("             per frame: %5.1f hashes  %7.1f MB hashed  %4.2f uploads  %6.1f MB uploaded\n",
                static_cast<f64>(stats.hashes) / all, static_cast<f64>(stats.bytesHashed) / all / 1e6,
                static_cast<f64>(stats.uploads) / all, static_cast<f64>(stats.bytesUploaded) / all / 1e6);
  }
  std::printf("note: this is one thread on this machine; kimia_world also caps the\n");
  std::printf("      loop (--fps, max 60) and draws the HUD on top of what is measured here.\n");
  egl.destroy();
  return 0;
}
