// KIMIA's browser build runs the actual World simulation and renderer in WASM.
// The WebGL entry point deliberately loads the same self-contained Kooche
// Abuzar world used by the native apps; it is not a separate showcase scene.
#include <emscripten.h>
#include <emscripten/html5.h>

#include <kimia/CameraController.h>
#include <kimia/EGL.h>
#include <kimia/GLFunctions.h>
#include <kimia/InputRouter.h>
#include <kimia/InputState.h>
#include <kimia/RenderSceneBuilder.h>
#include <kimia/Renderer.h>
#include <kimia/RuntimeLoop.h>
#include <kimia/World.h>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace {

kimia::EGLContext gContext;
kimia::Renderer gRenderer;
kimia::InputState gInput;
kimia::RuntimeLoop gRuntime;
kimia::CameraController gCamera;
std::unique_ptr<kimia::WorldEditor> gEditor;
std::unique_ptr<kimia::RenderSceneBuilder> gSceneBuilder;
double gLastFrame = 0.0;
double gStatusTime = 0.0;

EM_JS(void, setStatusText, (const char* text), {
  const status = document.getElementById("game-status");
  if (status) status.textContent = UTF8ToString(text);
});

std::optional<kimia::Key> browserKey(const char* key) {
  if (key == nullptr) return std::nullopt;
  std::string name(key);
  if (name == "ArrowUp")
    name = "up";
  else if (name == "ArrowDown")
    name = "down";
  else if (name == "ArrowLeft")
    name = "left";
  else if (name == "ArrowRight")
    name = "right";
  else if (name == "Enter")
    name = "return";
  else if (name == " ")
    name = "space";
  else if (name == "Escape")
    name = "escape";
  else if (name == "Shift")
    name = "shift";
  return kimia::keyFromName(name);
}

EM_BOOL onKeyboard(int eventType, const EmscriptenKeyboardEvent* event, void*) {
  const std::optional<kimia::Key> key = browserKey(event->key);
  if (!key.has_value()) return EM_FALSE;
  gInput.setKeyDown(*key, eventType == EMSCRIPTEN_EVENT_KEYDOWN);
  // Prevent page scrolling for the movement pad and space-bar jump.
  return EM_TRUE;
}

void setVirtualKey(int id, bool down) {
  static constexpr kimia::Key keys[] = {
      kimia::Key::Up,    kimia::Key::Left,  kimia::Key::Down, kimia::Key::Right,
      kimia::Key::Space, kimia::Key::Shift, kimia::Key::C,    kimia::Key::P,
      kimia::Key::N,     kimia::Key::O,     kimia::Key::U,
  };
  if (id < 0 || static_cast<kimia::usize>(id) >= (sizeof(keys) / sizeof(keys[0]))) return;
  gInput.setKeyDown(keys[static_cast<kimia::usize>(id)], down);
}

EM_BOOL onWindowBlur(int, const EmscriptenFocusEvent*, void*) {
  gInput.clearHeld();
  return EM_FALSE;
}

bool boot() {
  gEditor = std::make_unique<kimia::WorldEditor>();
  std::string error;
  if (!gEditor->startPublished("/worlds/kooche_abuzar.kimia", error)) {
    const std::string message = "KIMIA could not load Kooche Abuzar: " + error;
    setStatusText(message.c_str());
    std::printf("[kimia] %s\n", message.c_str());
    return false;
  }

  if (!gContext.create(960, 600)) {
    setStatusText("WebGL2 is unavailable in this browser.");
    std::printf("[kimia] WebGL2 context creation failed\n");
    return false;
  }
  if (!kimia::GLFunctions::instance().loaded()) kimia::GLFunctions::instance().load();

  if (!gRenderer.initialize(error)) {
    const std::string message = "KIMIA renderer initialization failed: " + error;
    setStatusText(message.c_str());
    std::printf("[kimia] %s\n", message.c_str());
    return false;
  }

  gSceneBuilder = std::make_unique<kimia::RenderSceneBuilder>(gEditor->assetManager());
  emscripten_set_keydown_callback(EMSCRIPTEN_EVENT_TARGET_DOCUMENT, nullptr, true, onKeyboard);
  emscripten_set_keyup_callback(EMSCRIPTEN_EVENT_TARGET_DOCUMENT, nullptr, true, onKeyboard);
  emscripten_set_blur_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, onWindowBlur);
  gLastFrame = emscripten_get_now();
  setStatusText(
      "کوی ابوذر آمادهٔ بازی است — حرکت: جهت‌ها، پرش: Space/J");
  std::printf("[kimia] Kooche Abuzar world loaded; WebGL2 renderer ready\n");
  return true;
}

void frame() {
  int width = 0;
  int height = 0;
  emscripten_get_canvas_element_size("canvas", &width, &height);
  if (width <= 0 || height <= 0 || !gRenderer.ready() || gEditor == nullptr || gSceneBuilder == nullptr)
    return;

  const double now = emscripten_get_now();
  const double dt = std::clamp((now - gLastFrame) / 1000.0, 0.0, 0.1);
  gLastFrame = now;

  const kimia::RoutedInput routed = kimia::routeEditorInput(*gEditor, gInput, dt);
  gCamera.applyInput(routed.camera);
  gCamera.update(*gEditor, dt);
  gEditor->setViewport(gCamera.viewport(width, height));

  gRuntime.pause(gEditor->playing() && gEditor->paused());
  gRuntime.tick(dt, [](kimia::f64 fixedStep) { gEditor->update(fixedStep); });
  gRuntime.beginRenderFrame();

  kimia::RenderScene scene;
  gSceneBuilder->build(*gEditor, scene);
  gCamera.applyTo(scene, width, height);
  gRenderer.render(scene, width, height);

  if (now >= gStatusTime) {
    const std::vector<std::string> lines = gEditor->hudLines();
    if (!lines.empty()) setStatusText(lines.front().c_str());
    gStatusTime = now + 500.0;
  }
  gInput.endFrame();
}

}  // namespace

extern "C" EMSCRIPTEN_KEEPALIVE void kimiaWebKey(int id, int down) { setVirtualKey(id, down != 0); }

int main() {
  if (!boot()) return 1;
  emscripten_set_main_loop(frame, 0, 1);
  return 0;
}
