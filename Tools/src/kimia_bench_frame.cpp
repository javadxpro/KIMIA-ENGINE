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
// cost. One thing to read carefully: the bench draws the world as the editor
// holds it, so `posed characters` is 0 unless a match is running, and the
// per-frame skinning cost (the dynamic-mesh re-upload) is therefore NOT in the
// build row here. Start a game in kimia_world and compare, or measure the
// simulation itself with kimia_bench_physics.
//
// Usage: kimia_bench_frame [world] [width] [height] [frames] [jpgQuality]
//   world       *.kimia to load (default Worlds/street_iran.kimia)
//   width/height  frame size (default 640 480 — what kimia_world defaults to)
//   frames      frames to average (default 30; the first five are dropped)
//   jpgQuality  10..100 (default 80)
//
// The `texture bookkeeping` block is the Stage-0 baseline of the GPU-native
// texture work. It is measured, not modelled: the bench calls the very inline
// function `Renderer::textureFor` calls, over the images the world really
// loaded, and weights them by how many objects share each one. That is what
// makes the number available on a machine with no GL at all (this box prints
// `gl: no`), and it is the number the revision-keyed cache has to move.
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
  usize textured = 0U;   // draw objects carrying an image (frame 0)
  usize texBytes = 0U;   // their pixels, counted once per reference
};

}  // namespace

int main(int argc, char** argv) {
  const std::string worldPath = argc > 1 ? argv[1] : "Worlds/street_iran.kimia";
  const i32 width = argc > 2 ? std::atoi(argv[2]) : 640;
  const i32 height = argc > 3 ? std::atoi(argv[3]) : 480;
  const i32 frames = argc > 4 ? std::atoi(argv[4]) : 30;
  const i32 quality = argc > 5 ? std::atoi(argv[5]) : 80;
  if (width <= 0 || height <= 0 || frames <= 0) {
    std::printf("width, height and frames must all be positive\n");
    return 1;
  }

  WorldEditor editor;
  std::string error;
  if (!editor.loadWorld(worldPath, error)) {
    std::printf("cannot load %s: %s\n", worldPath.c_str(), error.c_str());
    return 1;
  }
  // The same directory the app hands the editor: models and textures are read
  // through the asset manager, so the frame the bench measures is the frame the
  // app would draw.
  editor.setImportDirectory("assets");

  RenderSceneBuilder sceneBuilder(editor.assetManager());
  CameraController camera;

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
    camera.applyTo(scene, width, height);
    f64 tBuild = elapsedMs(t0);

    if (frame == 0) {
      stages.firstBuild = tBuild;
      for (const RenderObject& object : scene.objects) {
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
    ++stages.frames;
  }

  if (stages.frames == 0U) {
    std::printf("no frames were measured (raise the frame count above the 5 warm-up frames)\n");
    return 1;
  }
  const f64 n = static_cast<f64>(stages.frames);
  const f64 total = (stages.update + stages.build + stages.software + stages.encode) / n;
  const f64 share = total > 0.0 ? total : 1e-9;  // never divide a 0 ms run
  std::printf("scene: %zu draw objects, %zu posed characters\n", stages.objects, stages.posed);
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
  std::printf("  = frame      %6.2f ms  -> %.1f fps ceiling, %.1f kB jpeg\n", total, 1000.0 / total,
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
  std::printf("     failures>0 means the world names an asset this checkout does not have.\n");
  std::printf("  first-frame build %6.2f ms  (the PNG decode lives in it)\n", stages.firstBuild);
  if (stages.textured == 0U) {
    std::printf("  draw objects with a texture: 0 of %zu -> this world never reaches the\n", stages.objects);
    std::printf("  GL texture cache at all, so a revision-keyed cache buys 0 ms here.\n");
    std::printf("  Worlds/kooche_abuzar.kimia is the textured case.\n");
  } else {
    f64 perFrame = 0.0;
    u64 sink = 0U;
    std::printf("  textured objects: %zu of %zu draw calls, %zu distinct images, %.1f MB hashed\n",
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
      std::printf("  %4dx%-4d %6.2f MB  one signature %5.2f ms  x%zu objects -> %6.2f ms\n", image->width,
                  image->height, static_cast<f64>(image->pixels.size()) / 1e6, best, texRefs[i], cost);
    }
    if (sink == 0x1ULL) std::printf(" ");  // keeps every signature call live
    std::printf("  = per frame    %6.2f ms of hashing, to decide nothing changed\n", perFrame);
    std::printf("    (%.1f%% of the %.2f ms frame above; a revision key makes it 0)\n",
                total > 0.0 ? 100.0 * perFrame / total : 0.0, total);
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
