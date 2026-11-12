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
#include <kimia/CameraController.h>
#include <kimia/EGL.h>
#include <kimia/Image.h>
#include <kimia/RenderSceneBuilder.h>
#include <kimia/Renderer.h>
#include <kimia/Vec.h>
#include <kimia/World.h>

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
  usize frames = 0U;
  usize bytes = 0U;
  usize objects = 0U;
  usize posed = 0U;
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
  std::printf("note: this is one thread on this machine; kimia_world also caps the\n");
  std::printf("      loop (--fps, max 60) and draws the HUD on top of what is measured here.\n");
  egl.destroy();
  return 0;
}
