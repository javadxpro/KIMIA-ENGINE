// First3DScene — lit cube+plane+sphere with an orbiting camera.
//
//   kimia_first3d [--frames N] [--capture path.png|path.jpg] [--web] [--port N] [--window]
//
// Renders with GL when available, otherwise with the software rasterizer.
// With --web the frames are served by the WebViewer on the given port.
#include <kimia/Engine.h>
#include <kimia/Image.h>
#include <kimia/MathUtils.h>
#include <kimia/Mesh.h>
#include <kimia/Renderer.h>
#include <kimia/WebViewer.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

using kimia::Engine;
using kimia::EngineOptions;
using kimia::Image;
using kimia::Mat4;
using kimia::MeshData;
using kimia::RenderScene;
using kimia::Renderer;
using kimia::Vec3;
using kimia::f64;
using kimia::i32;
using kimia::u8;
using kimia::usize;

namespace {

std::atomic<bool> running{true};

void onSignal(int) { running.store(false); }

bool writeFile(const std::string& path, const std::vector<u8>& data) {
  if (data.empty()) return false;
  std::FILE* file = std::fopen(path.c_str(), "wb");
  if (file == nullptr) return false;
  const usize written = std::fwrite(data.data(), 1, data.size(), file);
  const int closed = std::fclose(file);
  return written == data.size() && closed == 0;
}

enum class CaptureFormat { None, Png, Jpeg, Invalid };

CaptureFormat captureFormat(const std::string& path) {
  if (path.empty()) return CaptureFormat::None;
  const auto dot = path.find_last_of('.');
  const auto slash = path.find_last_of("/\\");
  if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) return CaptureFormat::Invalid;
  std::string extension = path.substr(dot);
  for (char& c : extension) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  if (extension == ".png") return CaptureFormat::Png;
  if (extension == ".jpg" || extension == ".jpeg") return CaptureFormat::Jpeg;
  return CaptureFormat::Invalid;
}

kimia::RenderScene buildScene(f64 time, f64 orbitOffset, f64 cameraHeight) {
  const f64 yaw = time * 0.5 + orbitOffset;
  const f64 radius = 4.5;
  kimia::RenderScene scene;
  scene.cameraPosition = kimia::Vec3{std::cos(yaw) * radius, cameraHeight, std::sin(yaw) * radius};
  scene.view =
      kimia::Mat4::lookAt(scene.cameraPosition, kimia::Vec3{0.0, 0.0, 0.0}, kimia::Vec3{0.0, 1.0, 0.0});
  scene.projection = kimia::Mat4::perspective(kimia::radians(60.0), 4.0 / 3.0, 0.1, 100.0);
  scene.lightDirection = kimia::Vec3{-0.4, -0.8, -0.4};
  scene.ambient = 0.25;
  return scene;
}

}  // namespace

int main(int argc, char** argv) {
  i32 frameCount = 120;
  std::string capturePath;
  bool enableWeb = false;
  int port = 8080;
  bool windowMode = false;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--frames" && i + 1 < argc) {
      frameCount = std::atoi(argv[++i]);
    } else if (arg == "--capture" && i + 1 < argc) {
      capturePath = argv[++i];
    } else if (arg == "--web") {
      enableWeb = true;
    } else if (arg == "--port" && i + 1 < argc) {
      port = std::atoi(argv[++i]);
    } else if (arg == "--window") {
      windowMode = true;
    }
  }

  const CaptureFormat format = captureFormat(capturePath);
  if (format == CaptureFormat::Invalid || (format != CaptureFormat::None && frameCount < 1)) {
    std::fprintf(stderr, "capture requires a .png, .jpg or .jpeg path and a positive frame count\n");
    return 1;
  }

  kimia::EngineOptions options;
  options.headless = !windowMode;
  options.enableWeb = enableWeb;
  options.webPort = static_cast<kimia::u16>(port);
  kimia::Engine engine;
  engine.initialize(options);
  if (enableWeb && engine.server() == nullptr) {
    std::fprintf(stderr, "failed to start the First3DScene server on port %d\n", port);
    return 1;
  }

  const kimia::MeshData plane = kimia::makePlane(6.0, 6.0);
  const kimia::MeshData cube = kimia::makeCube(1.0);
  const kimia::MeshData sphere = kimia::makeSphere(16, 8);

  kimia::Renderer renderer;
  std::string error;
  if (engine.glAvailable() && !renderer.initialize(error)) {
    std::printf("renderer init failed: %s\n", error.c_str());
  }

  std::printf("KIMIA First3DScene | GL: %s | window: %s | web: %s\n", engine.glAvailable() ? "yes" : "no",
              engine.window() != nullptr ? "yes" : "no", engine.server() != nullptr ? "yes" : "no");

  std::signal(SIGINT, onSignal);
  const i32 width = 640;
  const i32 height = 480;
  i32 frame = 0;
  f64 orbitOffset = 0.0;
  f64 cameraHeight = 1.8;
  int result = 0;
  std::vector<kimia::web::PadButton> pad = {
      {"left", "a", true},
      {"right", "d", true},
      {"reset", "r", false},
  };
  // The WebViewer's pad sends the same key names as the native window.
  // Physical keyboard input in the page also needs this bridge.
  const char* keymapJs =
      "(function(){var held={a:false,d:false};"
      "window.addEventListener('keydown',function(e){var k=e.key.toLowerCase();"
      "if(k==='r'){if(!e.repeat)post('tap=r');e.preventDefault();return;}"
      "if(k==='a'||k==='d'){if(!held[k]){held[k]=true;post('key='+k+'&down=1');}e.preventDefault();}});"
      "window.addEventListener('keyup',function(e){var k=e.key.toLowerCase();"
      "if(k==='a'||k==='d'){held[k]=false;post('key='+k+'&down=0');e.preventDefault();}});"
      "window.addEventListener('blur',function(){for(var k in held){if(held[k]){"
      "held[k]=false;post('key='+k+'&down=0');}}});})();";
  std::string page = kimia::web::makePageHtml("KIMIA First3DScene", pad, keymapJs,
                                              "orbit with the pad; a/d rotate, r resets the adjustment");
  if (engine.server() != nullptr) {
    // Re-serve the configured page (server started with a default page).
    engine.server()->stop();
    if (!engine.server()->start(options.webPort, page)) {
      std::fprintf(stderr, "failed to restart the First3DScene server on port %d\n", port);
      return 1;
    }
  }

  while (running.load() && (enableWeb || frame < frameCount)) {
    if (!engine.poll()) break;

    const f64 time = static_cast<f64>(frame) * 0.03;
    const kimia::InputState& input = engine.input();
    if (input.pressed(kimia::Key::R)) {
      orbitOffset = 0.0;
      cameraHeight = 1.8;
    } else {
      if (input.down(kimia::Key::A)) orbitOffset -= 0.04;
      if (input.down(kimia::Key::D)) orbitOffset += 0.04;
      if (std::isfinite(input.lookX)) orbitOffset += std::clamp(input.lookX, -1000.0, 1000.0) * 0.006;
      if (std::isfinite(input.lookY))
        cameraHeight = std::clamp(cameraHeight - std::clamp(input.lookY, -1000.0, 1000.0) * 0.006, 0.2, 5.0);
    }
    kimia::RenderScene scene = buildScene(time, orbitOffset, cameraHeight);
    scene.objects.push_back(
        {&plane, kimia::Mat4::translation(kimia::Vec3{0.0, -0.5, 0.0}), kimia::Vec3{0.22, 0.45, 0.24}, 0.95});
    scene.objects.push_back(
        {&cube, kimia::Mat4::translation(kimia::Vec3{0.0, 0.0, 0.0}) * kimia::Mat4::rotationY(time),
         kimia::Vec3{0.85, 0.2, 0.2}, 0.4});
    scene.objects.push_back({&sphere,
                             kimia::Mat4::translation(kimia::Vec3{1.4, -0.1, 0.8}) *
                                 kimia::Mat4::scaling(kimia::Vec3{0.6, 0.6, 0.6}),
                             kimia::Vec3{0.92, 0.92, 0.88}, 0.25});

    kimia::Image image;
    std::vector<u8> jpg;
    if (renderer.ready()) {
      renderer.render(scene, width, height);
      if (!renderer.captureImage(width, height, image)) image = kimia::Image{};
    }
    if (image.isEmpty()) {
      kimia::renderSoftware(scene, width, height, kimia::Vec3{0.05, 0.05, 0.06}, image);
    }
    if (engine.window() != nullptr && !image.isEmpty()) engine.window()->present(image);
    if (format != CaptureFormat::None && frame == frameCount - 1) {
      const std::vector<u8> capture = format == CaptureFormat::Png ? image.encodePNG() : image.encodeJPG();
      if (!writeFile(capturePath, capture)) {
        std::fprintf(stderr, "failed to capture %s\n", capturePath.c_str());
        result = 1;
        break;
      }
      std::printf("captured %s\n", capturePath.c_str());
    }
    if (engine.server() != nullptr) {
      jpg = image.encodeJPG();
      engine.server()->publishFrame(std::move(jpg), "KIMIA First3DScene | frame " + std::to_string(frame) +
                                                        " | GL " + (renderer.ready() ? "on" : "off") +
                                                        " | software " + (renderer.ready() ? "off" : "on") +
                                                        " | orbit_offset " + std::to_string(orbitOffset) +
                                                        " | camera_height " + std::to_string(cameraHeight));
    }
    ++frame;
    if (enableWeb) std::this_thread::sleep_for(std::chrono::milliseconds(33));
    engine.endFrame();
  }
  std::printf("done: %d frames\n", frame);
  engine.shutdown();
  return result;
}
