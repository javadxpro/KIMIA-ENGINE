// KIMIA's browser build runs the actual World simulation and renderer in WASM.
// The regular target loads Kooche Abuzar; the light-demo target loads the
// smaller Street Iran scene and its curated, low-poly character/prop assets.
#include <emscripten.h>
#include <emscripten/html5.h>

#include <kimia/AssetPipeline.h>
#include <kimia/CameraController.h>
#include <kimia/EGL.h>
#include <kimia/GLFunctions.h>
#include <kimia/InputRouter.h>
#include <kimia/GameplayEvents.h>
#include <kimia/InputState.h>
#include <kimia/RenderSceneBuilder.h>
#include <kimia/Renderer.h>
#include <kimia/RuntimeLoop.h>
#include <kimia/World.h>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace {

#ifdef KIMIA_STREET_LIGHT_DEMO
constexpr const char* kPublishedWorld = "/worlds/street_iran.kimia";
constexpr const char* kWorldReadyText = "فوتبال خیابونی ایران آمادهٔ بازی است — حرکت: دستهٔ لمسی/جهت‌ها، پرش: Space/J";
constexpr const char* kWorldLoadedLog = "[kimia] Street Iran light demo loaded; WebGL2 renderer ready\n";
#else
constexpr const char* kPublishedWorld = "/worlds/kooche_abuzar.kimia";
constexpr const char* kWorldReadyText = "کوی ابوذر آمادهٔ بازی است — حرکت: جهت‌ها، پرش: Space/J";
constexpr const char* kWorldLoadedLog = "[kimia] Kooche Abuzar world loaded; WebGL2 renderer ready\n";
#endif

kimia::EGLContext gContext;
kimia::Renderer gRenderer;
kimia::InputState gInput;
kimia::RuntimeLoop gRuntime;
kimia::CameraController gCamera;
std::unique_ptr<kimia::WorldEditor> gEditor;
std::unique_ptr<kimia::RenderSceneBuilder> gSceneBuilder;
std::unique_ptr<kimia::net::NetSession> gNetSession;
std::vector<std::vector<kimia::u8>> gNetInbox;
bool gNetJumpPending = false;
double gLastFrame = 0.0;
double gStatusTime = 0.0;
std::set<std::string> gFileSounds;

EM_JS(void, sendPeerPacket, (const unsigned char* data, int size), {
  if (window.KimiaPeer) window.KimiaPeer.send(HEAPU8.slice(data, data + size));
});

EM_JS(void, registerAudio, (const char* name, const unsigned char* data, int size), {
  if (window.KimiaAudio) window.KimiaAudio.register(UTF8ToString(name), HEAPU8.subarray(data, data + size));
});

EM_JS(void, playAudio, (const char* name), {
  if (window.KimiaAudio) window.KimiaAudio.play(UTF8ToString(name));
});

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
  if (!gEditor->startPublished(kPublishedWorld, error)) {
    const std::string message = std::string("KIMIA could not load ") + kPublishedWorld + ": " + error;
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

  for (const auto& cue : kimia::gameplaySoundBank()) {
    registerAudio(cue.first.c_str(), cue.second.data(), static_cast<int>(cue.second.size()));
  }
  gSceneBuilder = std::make_unique<kimia::RenderSceneBuilder>(gEditor->assetManager());
  emscripten_set_keydown_callback(EMSCRIPTEN_EVENT_TARGET_DOCUMENT, nullptr, true, onKeyboard);
  emscripten_set_keyup_callback(EMSCRIPTEN_EVENT_TARGET_DOCUMENT, nullptr, true, onKeyboard);
  emscripten_set_blur_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, onWindowBlur);
  gLastFrame = emscripten_get_now();
  setStatusText(kWorldReadyText);
  std::printf("%s", kWorldLoadedLog);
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

  for (const std::vector<kimia::u8>& packet : gNetInbox) {
    if (gNetSession != nullptr) gNetSession->receive(packet);
  }
  gNetInbox.clear();

  if (gNetSession != nullptr && gEditor->paused()) gEditor->setPaused(false);
  gRuntime.pause(gEditor->playing() && gEditor->paused());
  if (gNetSession != nullptr && (gInput.pressed(kimia::Key::Space) || gInput.pressed(kimia::Key::J))) {
    gNetJumpPending = true;
  }
  gRuntime.tick(dt, [&](kimia::f64 fixedStep) {
    if (gNetSession == nullptr) {
      gEditor->update(fixedStep);
      return;
    }

    kimia::net::PlayerInput local;
    local.moveX = static_cast<kimia::f32>(routed.moveX);
    local.moveY = static_cast<kimia::f32>(routed.moveZ);
    if (gNetJumpPending) local.buttons |= kimia::net::kButtonJump;
    if (gInput.down(kimia::Key::C)) local.buttons |= kimia::net::kButtonDribble;
    if (routed.sprint) local.buttons |= kimia::net::kButtonSprint;

    kimia::net::TickFrame tick;
    const bool tickReady = gNetSession->step(local, tick);
    gNetJumpPending = false;
    if (tickReady) {
      gEditor->applyNetTick(tick);
      gEditor->update(fixedStep);
    }
    for (const std::vector<kimia::u8>& packet : gNetSession->drainPackets()) {
      sendPeerPacket(packet.data(), static_cast<int>(packet.size()));
    }
  });
  for (const char* cue : kimia::pumpGameplayEvents(*gEditor)) playAudio(cue);
  for (const std::string& sound : gEditor->drainTriggeredSounds()) {
    if (gFileSounds.insert(sound).second) {
      std::string error;
      const auto audio = kimia::assets::loadAudio(gEditor->assetManager().resolve(sound), error);
      if (audio.has_value()) {
        const auto wav = audio->encodeWAV();
        registerAudio(sound.c_str(), wav.data(), static_cast<int>(wav.size()));
      } else {
        std::printf("[kimia] Sound %s: %s\n", sound.c_str(), error.c_str());
      }
    }
    playAudio(sound.c_str());
  }
  gRuntime.beginRenderFrame();

  kimia::RenderScene scene;
  gSceneBuilder->build(*gEditor, scene);
  gCamera.applyTo(scene, width, height);
  gRenderer.render(scene, width, height);

  if (now >= gStatusTime) {
    const std::vector<std::string> lines = gEditor->hudLines();
    if (!lines.empty()) {
      std::string status = lines.front();
      if (gNetSession != nullptr) {
        status += " | net tick " + std::to_string(gNetSession->nextTick());
        if (gNetSession->desynced()) status += " | DESYNC";
      }
      setStatusText(status.c_str());
    }
    gStatusTime = now + 500.0;
  }
  gInput.endFrame();
}

}  // namespace

// Read-only runtime observations for browser smoke tests and diagnostics.
extern "C" EMSCRIPTEN_KEEPALIVE double kimiaWebPlayerX() {
  return gEditor != nullptr ? gEditor->playerPosition().x : 0.0;
}

extern "C" EMSCRIPTEN_KEEPALIVE double kimiaWebPlayerZ() {
  return gEditor != nullptr ? gEditor->playerPosition().z : 0.0;
}

extern "C" EMSCRIPTEN_KEEPALIVE double kimiaWebTextureLookups() {
  return static_cast<double>(gRenderer.textureStats().lookups);
}

extern "C" EMSCRIPTEN_KEEPALIVE double kimiaWebTextureHashes() {
  return static_cast<double>(gRenderer.textureStats().hashes);
}

// Sample the local skinned pose, not the world-space player position.
extern "C" EMSCRIPTEN_KEEPALIVE double kimiaWebPoseSample() {
  if (gEditor == nullptr) return 0.0;
  kimia::MeshData pose;
  if (!gEditor->posedCharacterMesh(kimia::kPrimaryCharacter, pose)) return 0.0;
  double sample = 0.0;
  for (kimia::usize i = 0; i < pose.positions.size(); i += 17U) {
    const auto& v = pose.positions[i];
    sample += (v.x + 2.0 * v.y + 3.0 * v.z) * static_cast<double>(i + 1U);
  }
  return sample;
}

extern "C" EMSCRIPTEN_KEEPALIVE void kimiaWebKey(int id, int down) { setVirtualKey(id, down != 0); }

extern "C" EMSCRIPTEN_KEEPALIVE void kimiaWebMove(float x, float y) {
  gInput.setGamepadAxis(kimia::GamepadAxis::LeftX, static_cast<kimia::f64>(std::clamp(x, -1.0F, 1.0F)));
  gInput.setGamepadAxis(kimia::GamepadAxis::LeftY, static_cast<kimia::f64>(std::clamp(y, -1.0F, 1.0F)));
}

extern "C" EMSCRIPTEN_KEEPALIVE void kimiaStartPeer(int host, int team) {
  if (gEditor == nullptr) return;
  const kimia::u8 localTeam = team == 2 ? 2U : 1U;
  kimia::net::NetSessionConfig config;
  config.role = host != 0 ? kimia::net::SessionRole::Host : kimia::net::SessionRole::Client;
  config.seat = localTeam == 1U ? 0U : 5U;
  config.seatCount = 10U;
  for (kimia::u8 seat = 0U; seat < config.seatCount; ++seat) {
    if (seat != 0U && seat != 5U) config.botSeats.push_back(seat);
  }
  config.inputDelayTicks = 2U;
  config.botTakeoverTicks = 6U;
  config.hashEveryTicks = 30U;
  gNetInbox.clear();
  gNetJumpPending = false;
  gNetSession = std::make_unique<kimia::net::NetSession>(config);
  gEditor->setNetSeat(static_cast<kimia::i32>(config.seat));
  setStatusText(localTeam == 1U ? "مسابقهٔ محلی شروع شد؛ شما در تیم ۱ هستید."
                                : "مسابقهٔ محلی شروع شد؛ شما در تیم ۲ هستید.");
}

extern "C" EMSCRIPTEN_KEEPALIVE void kimiaStopPeer() {
  gNetSession.reset();
  gNetInbox.clear();
  gNetJumpPending = false;
  if (gEditor != nullptr) gEditor->setNetSeat(-1);
}

extern "C" EMSCRIPTEN_KEEPALIVE void kimiaReceivePacket(const unsigned char* data, int size) {
  if (data == nullptr || size <= 0 || size > 1024) return;
  std::vector<kimia::u8> packet(data, data + size);
  gNetInbox.push_back(std::move(packet));
}

int main() {
  if (!boot()) return 1;
  emscripten_set_main_loop(frame, 0, 1);
  return 0;
}
