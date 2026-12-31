// KIMIA World — the option-driven editor / object builder (spec section 8).
//
//   kimia_world [--desktop] [--port N] [--world <file.kimia>] [--assets DIR] [--profiles DIR]
//
// Start with an EMPTY ground and build your game with menus only: add a
// player, a ball, blocks, walls, goals — each object asks a few plain
// questions («دقیق باشه یا فانتزی؟») — then manage them (move/delete/color)
// and press PLAY. Worlds save as SceneIO-v1-compatible text.
#include <kimia/Audio.h>
#include <kimia/BitmapFont.h>
#include <kimia/Engine.h>
#include <kimia/Image.h>
#include <kimia/MathUtils.h>
#include <kimia/Mesh.h>
#include <kimia/Renderer.h>
#include <kimia/SoftwareQuality.h>
#include <kimia/EdgeSmooth.h>
#include <kimia/FrameInterpolation.h>
#include <kimia/AdaptiveSoftwareQuality.h>
#include <kimia/JobSystem.h>
#include <kimia/MeshLod.h>
#include <kimia/RuntimeLoop.h>
#include <kimia/WebViewer.h>
#include <kimia/AssetManager.h>
#include <kimia/AssetPipeline.h>
#include <kimia/CameraController.h>
#include <kimia/GameplayEvents.h>
#include <kimia/InputRouter.h>
#include <kimia/OrbitCamera.h>
#include <kimia/RenderSceneBuilder.h>
#include <kimia/Hud.h>
#include <kimia/Input.h>
#include <kimia/Lobby.h>
#include <kimia/NetSession.h>
#include <kimia/Particles.h>
#include <kimia/Picking.h>
#include <kimia/Skeleton.h>
#include <kimia/Studio.h>
#include <kimia/Tcp.h>
#include <kimia/Version.h>
#include <kimia/World.h>
#include <kimia/WorldServer.h>

#ifdef KIMIA_EMBEDDED_ASSETS
#include <kimia/EmbeddedAssets.h>
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <map>
#include <iostream>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>

#ifndef _WIN32
#include <sys/stat.h>  // ::mkdir for the GPU probe's XDG_RUNTIME_DIR handoff
#endif

using kimia::Engine;
using kimia::EngineOptions;
using kimia::Image;
using kimia::Key;
using kimia::RenderScene;
using kimia::Renderer;
using kimia::Vec3;
using kimia::WorldEditor;
using kimia::clamp;
using kimia::f64;
using kimia::i32;
using kimia::u8;
using kimia::u16;
using kimia::usize;

namespace {

std::atomic<bool> running{true};

void onSignal(int) { running.store(false); }

// --gpuinfo: a standalone GPU probe (no window, no server). It reports
// exactly what the engine's renderer will do on this machine — hardware GL
// when libGL + a headless EGL context come up, the software rasteriser
// otherwise. This is the one command to run on a PS4/headless box to see
// whether the (patched) Mesa/amdgpu stack is actually live.
int runGpuInfo() {
  // Mirror Engine::initialize's Unix handoff: a private XDG_RUNTIME_DIR is
  // what some Mesa/EGL platforms expect before they will surface a display.
#ifndef _WIN32
  if (std::getenv("XDG_RUNTIME_DIR") == nullptr) {
    // Termux has no /tmp; it points TMPDIR at its own scratch directory.
    const char* tmp = std::getenv("TMPDIR");
    const std::string runtimeDir =
        std::string(tmp != nullptr && tmp[0] != '\0' ? tmp : "/tmp") + "/kimia-xdg";
    ::mkdir(runtimeDir.c_str(), 0700);
    ::setenv("XDG_RUNTIME_DIR", runtimeDir.c_str(), 1);
  }
#endif

  kimia::GLFunctions& gl = kimia::GLFunctions::instance();
  if (!gl.loaded()) gl.load();
  const bool hasLibGL = gl.loaded();

  kimia::EGLContext egl;
  const bool hasEgl = egl.create(640, 480);

  std::printf("KIMIA GPU probe (engine %s)\n", kimia::kEngineVersion);
  std::printf("  libGL loaded      : %s\n", hasLibGL ? "yes" : "no");
  std::printf("  EGL context (3.3) : %s\n", hasEgl ? "yes" : "no");

  if (!hasEgl) {
    std::printf("  renderer          : SOFTWARE (no hardware GL available)\n");
#ifdef __ANDROID__
    // Termux: Android did not hand this process a headless EGL context. The
    // CPU rasteriser draws the same picture; a smaller frame keeps it smooth.
    std::printf("  verdict           : Android gave no headless EGL context to this process;\n");
    std::printf("                      the CPU rasteriser draws the same picture. Keep it\n");
    std::printf("                      smooth with --width 480 --height 360 --fps 20.\n");
#else
    std::printf("  verdict           : the GPU is not reachable from this kernel/userspace.\n");
    std::printf("                      (a PS4 needs the patched amdgpu/radeon kernel driver\n");
    std::printf("                       AND a Mesa build that knows the Liverpool chip; see\n");
    std::printf("                       Documentation/PS4.md and Tools/ps4_gpu.sh)\n");
#endif
    return 1;
  }

  auto read = [&gl](kimia::GLenum name) {
    const kimia::GLchar* s = gl.getString(name);
    return s != nullptr ? std::string(s) : std::string("(unknown)");
  };
  const std::string rendererName = read(kimia::GL_RENDERER);
  std::printf("  GL vendor         : %s\n", read(kimia::GL_VENDOR).c_str());
  std::printf("  GL renderer       : %s\n", rendererName.c_str());
  std::printf("  GL version        : %s\n", read(kimia::GL_VERSION).c_str());
  std::printf("  GLSL version      : %s\n", read(kimia::GL_SHADING_LANGUAGE_VERSION).c_str());
  if (kimia::glRendererIsSoftware(rendererName.c_str())) {
    // A context came up, and it is the wrong kind of yes: an EGL surface whose
    // rasteriser is llvmpipe is the engine's own CPU path with a driver and a
    // frame readback in the middle. Saying so is the whole point of the probe.
    std::printf("  renderer          : SOFTWARE GL (a CPU rasteriser behind EGL)\n");
    std::printf("  verdict           : a context exists but no GPU is behind it — `glxinfo -B` reads\n");
    std::printf("                      `Accelerated: no`. kimia_world will still use the GL path and\n");
    std::printf("                      gain nothing; the frame stays smooth with\n");
    std::printf("                      --width 480 --height 360 --fps 20 --quality 60.\n");
    std::printf("                      The GPU of this phone is reachable from the other side of the\n");
    std::printf("                      chroot, not from inside it: a wasm/WebGL2 build drawn by the\n");
    std::printf("                      browser (Tools/kwg_wasm.sh) or the APK's native EGL surface\n");
    std::printf("                      (KIMIA_BUILD_ANDROID_JNI). See Documentation/Termux.md.\n");
    return 0;
  }
  std::printf("  renderer          : HARDWARE OpenGL (the engine's GL path)\n");
  std::printf("  verdict           : GPU is live — kimia_world will use it.\n");
  return 0;
}

// HUD palette, sizes and margins. The shapes and figures that used to sit
// here moved into Engine/View (RenderSceneBuilder); these four are the
// app's own presentation of the engine's HUD lines.
const Vec3 kHudText{1.0, 1.0, 1.0};
const Vec3 kHudAccent{0.96, 0.80, 0.28};  // gold, the court's trim colour
const Vec3 kHudQuiet{0.82, 0.85, 0.90};
const Vec3 kHudBackdrop{0.0, 0.0, 0.0};
const Vec3 kPowerFill{1.0, 0.55, 0.1};
const Vec3 kPowerBack{0.15, 0.15, 0.15};
constexpr i32 kHudScale = 2;  // 10x14 pixel glyphs
constexpr i32 kHudMargin = 8;

// The on-frame HUD: a broadcast score bug — one slim strip centred at the
// top, the score line gold and the detail lines quiet underneath, closed by
// a gold rule. The old top-left block read like a debug overlay. Drawn into
// the captured frame, so it looks the same on GL and software.
void drawHud(Image& image, const WorldEditor& editor) {
  const std::vector<std::string> lines = editor.hudLines();
  if (!lines.empty()) {
    i32 widest = 0;
    for (const std::string& line : lines) widest = std::max(widest, kimia::font::textWidth(line, kHudScale));
    const i32 lineStep = kimia::font::textHeight(kHudScale) + kHudScale;
    const i32 padX = kHudMargin * 2;
    const i32 boxWidth = widest + padX * 2;
    const i32 boxHeight = static_cast<i32>(lines.size()) * lineStep + kHudMargin;
    const i32 boxX = (image.width - boxWidth) / 2;
    const i32 boxY = kHudMargin;
    kimia::font::fillRect(image, boxX, boxY, boxWidth, boxHeight, kHudBackdrop, 0.5);
    for (usize i = 0; i < lines.size(); ++i) {
      const i32 textW = kimia::font::textWidth(lines[i], kHudScale);
      kimia::font::drawText(image, boxX + (boxWidth - textW) / 2,
                            boxY + kHudMargin / 2 + static_cast<i32>(i) * lineStep, lines[i],
                            i == 0U ? kHudAccent : kHudQuiet, kHudScale);
    }
    kimia::font::fillRect(image, boxX, boxY + boxHeight - kHudScale * 2, boxWidth, kHudScale * 2, kHudAccent,
                          0.9);
  }
  const f64 power = editor.hudPower();
  if (power >= 0.0) {
    const i32 barWidth = std::min(240, image.width - kHudMargin * 2);
    const i32 barHeight = 14;
    const i32 labelHeight = kimia::font::textHeight(kHudScale);
    const i32 x = (image.width - barWidth) / 2;
    const i32 y = image.height - kHudMargin - barHeight;
    kimia::font::fillRect(image, x - 4, y - 8 - labelHeight, barWidth + 8, barHeight + labelHeight + 12,
                          kHudBackdrop, 0.55);
    kimia::font::drawText(image, x, y - 4 - labelHeight, "POWER", kHudText, kHudScale);
    kimia::font::drawBar(image, x, y, barWidth, barHeight, power, kPowerFill, kPowerBack);
  }
}

// The sound bank comes from the engine (GameplayEvents.h) so the cues an
// event raises and the sounds the app registers cannot drift apart. When the
// commercial IFS sound pack is configured, its WAVs override the procedural
// cues — files that share a cue are mixed together (goal = horn over the
// crowd) — and any cue the pack does not cover keeps its procedural sound.
void registerSounds(kimia::web::Server& server, kimia::AudioOut& audioOut, const std::string& sfxDir) {
  for (const auto& cue : kimia::gameplaySoundBank()) server.registerSound(cue.first, cue.second);
  // The same procedural bank, as buffers, for the native speakers: a
  // --desktop session hears the game without a browser (stage 52).
  for (const auto& cue : kimia::gameplaySoundBuffers()) audioOut.registerSound(cue.first, cue.second);
  if (sfxDir.empty()) return;
  std::vector<std::string> order;
  std::map<std::string, std::vector<std::pair<std::string, kimia::f64>>> byCue;
  for (const kimia::GameplaySoundFile& entry : kimia::gameplaySoundFiles()) {
    if (byCue.find(entry.cue) == byCue.end()) order.push_back(entry.cue);
    byCue[entry.cue].emplace_back(entry.file, entry.gain);
  }
  kimia::usize replaced = 0U;
  for (const std::string& cue : order) {
    kimia::AudioBuffer mixed;
    bool any = false;
    for (const auto& [file, gain] : byCue[cue]) {
      std::string error;
      auto audio = kimia::AudioBuffer::load(
          (std::filesystem::u8path(sfxDir) / std::filesystem::u8path(file)).u8string(), error);
      if (!audio) {
        std::cerr << "SFX " << file << ": " << error << '\n';
        continue;
      }
      for (kimia::f32& sample : audio->samples) sample *= static_cast<kimia::f32>(gain);
      if (!any) {
        mixed = *audio;
        any = true;
      } else {
        mixed = kimia::AudioBuffer::mix(mixed, *audio);
      }
    }
    if (any) {
      // A cue is a one-shot, not a bed: the pack's crowd file runs for
      // minutes, so trim every cue to the length of a sound effect.
      const kimia::usize maxFrames = static_cast<kimia::usize>(mixed.sampleRate) * 8U;
      const kimia::usize frameSize = static_cast<kimia::usize>(mixed.channels);
      if (frameSize > 0U && mixed.samples.size() > maxFrames * frameSize) {
        mixed.samples.resize(maxFrames * frameSize);
        mixed.frameCount = static_cast<kimia::u64>(maxFrames);
      }
      server.registerSound(cue, mixed.encodeWAV());
      audioOut.registerSound(cue, mixed);
      ++replaced;
    }
  }
  std::printf("Sound: %zu cues from the IFS pack in %s\n", replaced, sfxDir.c_str());
}

}  // namespace

namespace {

// An online room (Street Iran phase 0): the alley lobby over MQTT. The world
// draws the kids on the curb and hands back what the player tapped; this is
// the thin part that owns the socket and carries both ways. One object, one
// socket, polled once per frame under the world lock — no threads.
struct OnlineRoom {
  kimia::net::MqttClient mqtt;
  kimia::net::LobbyConfig config;
  std::unique_ptr<kimia::net::LobbyHost> host;
  std::unique_ptr<kimia::net::LobbyClient> guest;
  // The match itself: a lockstep ledger once the lobby says go. Null before
  // kick-off and again once the room is over (the world falls back to its
  // local game and the AI keeps the abandoned seat).
  std::unique_ptr<kimia::net::NetSession> session;
  kimia::f64 netAccumulator = 0.0;
  kimia::u64 shownRevision = 0;
  bool started = false;
  bool over = false;  // closed, rejected, or the host walked away

  bool open(const std::string& broker, const std::string& room, const std::string& name, kimia::u32 teamSize,
            std::string& error) {
    std::string address = broker;
    kimia::u16 port = 1883;
    const kimia::usize colon = broker.rfind(':');
    if (colon != std::string::npos && broker.find(']') == std::string::npos) {
      address = broker.substr(0, colon);
      port = static_cast<kimia::u16>(std::atoi(broker.c_str() + colon + 1U));
    }
    std::unique_ptr<kimia::net::TcpStream> socket = kimia::net::TcpStream::connect(address, port, error);
    if (!socket) return false;
    const kimia::u64 seed =
        static_cast<kimia::u64>(std::chrono::steady_clock::now().time_since_epoch().count()) ^
        static_cast<kimia::u64>(std::random_device{}());
    config.clientId = kimia::net::makeClientId(seed);
    config.name = name.empty() ? std::string("بازیکن") : name;
    config.teamSize = teamSize == 0U ? 5U : teamSize;
    config.room = room.empty() ? kimia::net::makeRoomCode(seed * 7919ULL + 17ULL) : room;
    kimia::net::ConnectOptions options;
    options.clientId = config.clientId;
    options.keepAliveSeconds = 15;
    options.hasWill = true;
    options.will = kimia::net::presenceWill(config);
    mqtt.connect(std::move(socket), options, 0.0);
    if (room.empty()) {
      host = std::make_unique<kimia::net::LobbyHost>(mqtt, config);
    } else {
      guest = std::make_unique<kimia::net::LobbyClient>(mqtt, config);
    }
    return true;
  }

  const kimia::net::Roster& roster() const { return host ? host->roster() : guest->roster(); }

  // One frame: pump the socket, show a changed roster, carry the taps.
  void pump(kimia::WorldEditor& editor, kimia::f64 now) {
    if (over) return;
    mqtt.poll(now);
    std::vector<kimia::net::Message> extra;
    if (host) host->poll(now, &extra);
    if (guest) guest->poll(now, &extra);
    mqtt.poll(now);
    if (session) {
      for (const kimia::net::Message& message : extra) session->receive(message.payload);
    }
    if (mqtt.state() == kimia::net::ClientState::Closed) {
      std::printf("online: the broker connection closed%s\n",
                  mqtt.closeReason() == kimia::net::CloseReason::Refused ? " (refused)" : "");
      finish(editor);
      return;
    }
    if (guest && guest->phase() == kimia::net::LobbyClient::Phase::Rejected) {
      std::printf("online: no seat (%s)\n", guest->rejection().c_str());
      finish(editor);
      return;
    }
    if (guest && guest->phase() == kimia::net::LobbyClient::Phase::HostGone) {
      std::printf("online: the host left\n");
      finish(editor);
      return;
    }
    const kimia::net::Roster& current = roster();
    if (!started && !current.seats.empty() && current.revision != shownRevision) {
      shownRevision = current.revision;
      editor.showLobby(current, config.clientId, host != nullptr);
    }
    for (const kimia::WorldEditor::LobbyWish wish : editor.drainLobbyWishes()) {
      using Wish = kimia::WorldEditor::LobbyWish;
      switch (wish) {
        case Wish::Ready:
          if (host) host->setReady(true);
          if (guest) guest->setReady(true);
          break;
        case Wish::Unready:
          if (host) host->setReady(false);
          if (guest) guest->setReady(false);
          break;
        case Wish::SwitchTeam:
          if (guest) {
            const kimia::usize mine = current.seatOf(config.clientId);
            const kimia::u8 team = mine < current.seats.size() ? current.seats[mine].team : 1U;
            guest->switchTeam(team == 1U ? 2U : 1U);
          }
          break;
        case Wish::AddBots:
          if (host) host->fillWithBots();
          break;
        case Wish::Start:
          if (host && !host->start()) std::printf("online: not everyone is ready yet\n");
          break;
        case Wish::Leave:
          if (host) host->close();
          if (guest) guest->leave();
          over = true;  // the world already went back to the builder
          break;
      }
    }
    if (!started && !over && current.started) {
      started = true;
      std::printf("online: the match starts (room %s)\n", config.room.c_str());
      std::fflush(stdout);
      editor.startLobbyMatch();
      openLedger(editor);
    }
  }

  // The kick-off: one ledger shared by every phone, built from the roster
  // everyone already agrees on. Host or guest, seat and bots and all.
  void openLedger(kimia::WorldEditor& editor) {
    const kimia::net::Roster& room = roster();
    const kimia::usize mine = room.seatOf(config.clientId);
    if (mine >= room.seats.size()) {
      std::printf("online: no seat at kick-off — watching this one\n");
      std::fflush(stdout);
      return;
    }
    kimia::net::NetSessionConfig ledger;
    ledger.role = host ? kimia::net::SessionRole::Host : kimia::net::SessionRole::Client;
    ledger.seat = static_cast<kimia::u8>(mine);
    ledger.seatCount = static_cast<kimia::u8>(room.seats.size());
    for (kimia::usize i = 0; i < room.seats.size(); ++i) {
      if (room.seats[i].kind == kimia::net::SeatKind::Bot) {
        ledger.botSeats.push_back(static_cast<kimia::u8>(i));
      }
    }
    // Three ticks of head start (50 ms at 60 Hz) covers a hotspot round trip
    // with room to spare; six ticks of silence and the AI plays the seat.
    ledger.inputDelayTicks = 3U;
    ledger.botTakeoverTicks = 6U;
    ledger.hashEveryTicks = 30U;
    session = std::make_unique<kimia::net::NetSession>(ledger);
    editor.setNetSeat(static_cast<kimia::i32>(mine));
    const std::string prefix = kimia::net::roomTopic(config.game, config.room, "net/");
    mqtt.subscribe(prefix + "out", 1);   // the host's TICK/HASH, to everyone
    mqtt.subscribe(prefix + "in/+", 1);  // every player's INPUT/HASH, to the host
    std::printf("online: match ledger on (seat %zu of %zu, %s)\n", mine, room.seats.size(),
                host ? "host" : "guest");
    std::fflush(stdout);
  }

  // One frame of the shared match: local intent in, one tick of the world
  // out. update() runs ONLY on ticks that arrived — that pairing IS the
  // lockstep; a phone waiting for the host holds the ball, not the table.
  void netStep(kimia::WorldEditor& editor, kimia::f64 dt, kimia::f64 moveX, kimia::f64 moveZ, bool sprint) {
    if (!session || over) return;
    const kimia::f64 fixed = 1.0 / 60.0;
    netAccumulator = std::min(netAccumulator + dt, fixed * 8.0);
    for (kimia::u32 step = 0; step < 8U && netAccumulator >= fixed; ++step) {
      kimia::net::PlayerInput local;
      local.moveX = static_cast<kimia::f32>(moveX);
      local.moveY = static_cast<kimia::f32>(moveZ);
      local.buttons = (editor.dribbleHeld() ? kimia::net::kButtonDribble : 0U) |
                      (editor.consumeJumpTap() ? kimia::net::kButtonJump : 0U) |
                      (sprint ? kimia::net::kButtonSprint : 0U);
      kimia::net::TickFrame frame;
      const bool playing = session->step(local, frame);
      for (std::vector<kimia::u8>& packet : session->drainPackets()) {
        const std::string prefix = kimia::net::roomTopic(config.game, config.room, "net/");
        // A guest's INPUT (and HASH) go up on its own topic — the host hears
        // them on net/in/+, and so do the other guests. The host's TICK and
        // HASH go down the shared net/out. QoS 1: a tick that does not arrive
        // is a tick nobody plays — the ledger assumes it eventually does.
        const std::string topic = host != nullptr ? prefix + "out" : prefix + "in/" + config.clientId;
        mqtt.publish(topic, packet, 1, false);
      }
      if (!playing) {
        netAccumulator = 0.0;  // waiting for the host — no sim time passes
        break;
      }
      netAccumulator -= fixed;
      editor.applyNetTick(frame);
      editor.update(fixed);
      if (frame.tick % 300U == 0U) {
        std::printf("online: tick %u hash %016llx\n", frame.tick,
                    static_cast<unsigned long long>(session->ledgerHash()));
        std::fflush(stdout);
      }
    }
  }

  void finish(kimia::WorldEditor& editor) {
    over = true;
    session.reset();
    editor.setNetSeat(-1);  // the local game takes the world back
    if (editor.inLobby()) editor.leaveLobby();
  }
};

void printUsage() {
  std::printf(
      "%s — the option-driven game maker (everything is menus)\n"
      "\n"
      "usage: kimia_world [options]\n"
      "  --port N          web port to serve the game on (default 8080)\n"
      "  --bind ADDRESS    WebWorkbench bind address (default 127.0.0.1)\n"
      "  --auth TOKEN      Bearer token required by the remote Workbench\n"
      "  --width N         frame width in pixels (default 640; lower = cooler)\n"
      "  --height N        frame height in pixels (default 480; lower = cooler)\n"
      "  --fps N           frame cap over the web (default 30; lower = cooler)\n"
      "  --quality N       JPEG quality 10..100 (default 80; lower = cooler)\n"
      "  --desktop         open a native window (SDL2 on Linux and Windows; D3D11 there when available)\n"
      "  --world FILE      world file to save/load (default my_world.kimia)\n"
      "  --play FILE       open FILE as a published game: straight into play,\n"
      "                    with no editor page and no editing API\n"
      "  --assets DIR      OBJ/FBX files you can place in a scene (default assets)\n"
      "  --music-dir DIR  music files for the browser viewer (optional)\n"
      "  --sfx-dir DIR    SoundEffects WAVs for the game cues (optional)\n"
      "  --ui-font FILE   TTF for the page's menu type, the IFS font (optional)\n"
      "  --ui-font-bold F bold TTF of the same family, for the street menu's headings (optional)\n"
      "  --frame-hud on|off bake the pixel-font score strip into the frame (default on;\n"
      "                    the street page shows the score crisply, so off there)\n"
      "  --ai code|neural choose football AI mode (default code)\n"
      "  --ai-model FILE  load an offline-trained neural football policy\n"
      "  --ai-alt-model FILE  preload a second selectable local football policy\n"
      "  --ai-predictive-pass  experimental moving-defender filter for local neural AI\n"
      "  --profiles DIR    *.kimiaprofile game files (default profiles, or the\n"
      "                    source tree's Profiles/ when that is the one present;\n"
      "                    the built-in games always work without this)\n"
      "  --branding DIR    folder with kimia-intro.mp4 / kimia-logo.png\n"
      "                    (default: Branding next to the app or the build)\n"
      "  --no-intro        do not play the intro film (this is the default)\n"
      "  --broker HOST[:PORT]  an MQTT broker: sit in an online room instead of\n"
      "                    the builder (hotspot: the host phone's kimia_broker)\n"
      "  --room CODE       the room to join; without it you host a new room and\n"
      "                    the code is printed for your friends\n"
      "  --name NAME       your name on the curb (default: the room sees «بازیکن»)\n"
      "  --gpuinfo         probe the GPU (libGL + headless EGL) and report which\n"
      "                    renderer the engine will use, then exit\n"
      "  --version         print the engine version and exit\n"
      "  env KIMIA_TEXTURE_UPSCALE=N upscale small textures at load to N px longest side\n"
      "                            (8..8192; TextureUpscale CatmullRom)\n"
      "      KIMIA_TEXTURE_SHARPEN=F   CAS sharpen 0..1 (QualityEnhance), after upscale\n"
      "      KIMIA_EDGE_SMOOTH=F       edge softening 0..1 on captured frames (EdgeSmooth)\n"
      "      KIMIA_FRAME_GEN=N         synthesized in-between frames per capture, 0..3\n"
      "                            (FrameGeneration, motion-compensated)\n"
      "      KIMIA_WEB_NO_AUTH=1       serve a non-loopback bind without --auth (the\n"
      "                            preview/proxy in front owns authentication)\n"
      "      KIMIA_CINE=1              cine finishing pass on captured frames: 14-degree\n"
      "                            warm sun, soft shadows, wet asphalt, height fog,\n"
      "                            SSAO, planar reflections, motion blur, bloom\n"
      "      KIMIA_SOFTWARE_AA=ssaa2x|auto, KIMIA_SOFTWARE_CULLING=off|side|parallel,\n"
      "      KIMIA_SOFTWARE_LOD=off|distance   software-capture quality options\n"
      "  --help            print this text and exit\n"
      "\n"
      "then open http://127.0.0.1:<port> in a browser and tap the menus.\n",
      kimia::kEngineVersionString);
}

}  // namespace

int main(int argc, char** argv) {
  i32 port = 8080;
  std::string webBindAddress = "127.0.0.1";
  std::string webAuthToken;
  std::string worldPath = "my_world.kimia";
  std::string assetsDir = "assets";
  std::string profilesDir = "profiles";
  std::string musicDir;
  std::string sfxDir;
  std::string uiFontPath;
  std::string uiFontBoldPath;
  bool frameHud = true;  // --frame-hud off: no pixel-font strip baked into the frame
  std::string aiModel;
  std::string aiAlternateModel;
  std::string aiMode = "code";
  bool aiPredictivePass = false;
  std::string brandingDir = "-";  // intro OFF by default; --branding DIR opts in
  std::string playWorld;    // non-empty = a published game, not the editor
  bool gameMenu = false;    // --menu: open the published game on the title
  bool desktopMode = false;
  i32 frameWidth = 640;  // software-capture size; the phone runs cooler with less
  i32 frameHeight = 480;
  i32 maxFps = 30;       // web frame cap; lower = less CPU, cooler device
  i32 jpegQuality = 80;  // JPEG encode quality; lower = faster + cooler
  std::string broker;    // non-empty = sit in an online room over MQTT
  std::string roomCode;  // join this room; empty with --broker = host one
  std::string playerName;
  for (i32 i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--port" && i + 1 < argc) {
      port = std::atoi(argv[++i]);
    } else if (arg == "--bind" && i + 1 < argc) {
      webBindAddress = argv[++i];
    } else if (arg == "--auth" && i + 1 < argc) {
      webAuthToken = argv[++i];
    } else if (arg == "--desktop") {
      desktopMode = true;
    } else if (arg == "--width" && i + 1 < argc) {
      frameWidth = std::atoi(argv[++i]);
    } else if (arg == "--height" && i + 1 < argc) {
      frameHeight = std::atoi(argv[++i]);
    } else if (arg == "--fps" && i + 1 < argc) {
      maxFps = std::atoi(argv[++i]);
    } else if (arg == "--quality" && i + 1 < argc) {
      jpegQuality = std::atoi(argv[++i]);
    } else if (arg == "--world" && i + 1 < argc) {
      worldPath = argv[++i];
    } else if (arg == "--assets" && i + 1 < argc) {
      assetsDir = argv[++i];
    } else if (arg == "--music-dir" && i + 1 < argc) {
      musicDir = argv[++i];
    } else if (arg == "--sfx-dir" && i + 1 < argc) {
      sfxDir = argv[++i];
    } else if (arg == "--ui-font" && i + 1 < argc) {
      uiFontPath = argv[++i];
    } else if (arg == "--ui-font-bold" && i + 1 < argc) {
      uiFontBoldPath = argv[++i];
    } else if (arg == "--frame-hud" && i + 1 < argc) {
      const std::string value = argv[++i];
      frameHud = value != "off" && value != "0" && value != "no";
    } else if (arg == "--ai-model" && i + 1 < argc) {
      aiModel = argv[++i];
    } else if (arg == "--ai-alt-model" && i + 1 < argc) {
      aiAlternateModel = argv[++i];
    } else if (arg == "--ai" && i + 1 < argc) {
      aiMode = argv[++i];
    } else if (arg == "--ai-predictive-pass") {
      aiPredictivePass = true;
    } else if (arg == "--profiles" && i + 1 < argc) {
      profilesDir = argv[++i];
    } else if (arg == "--branding" && i + 1 < argc) {
      brandingDir = argv[++i];
    } else if (arg == "--play" && i + 1 < argc) {
      // A published game: open this world and go straight into play, with
      // no builder anywhere on screen.
      playWorld = argv[++i];
    } else if (arg == "--menu") {
      // The published game opens on its cinematic title screen instead of
      // dropping straight into the match.
      gameMenu = true;
    } else if (arg == "--broker" && i + 1 < argc) {
      broker = argv[++i];
    } else if (arg == "--room" && i + 1 < argc) {
      roomCode = argv[++i];
    } else if (arg == "--name" && i + 1 < argc) {
      playerName = argv[++i];
    } else if (arg == "--no-intro") {
      brandingDir = "-";  // a folder that cannot exist: skips the film
    } else if (arg == "--version") {
      std::printf("%s\n", kimia::kEngineVersionString);
      return 0;
    } else if (arg == "--gpuinfo") {
      return runGpuInfo();
    } else if (arg == "--help" || arg == "-h") {
      printUsage();
      return 0;
    } else {
      // Never a silent no-op: a typo like `--porrt 9000` used to be ignored
      // and the game quietly ran on the wrong port. Say so and stop.
      std::printf("kimia_world: unknown or incomplete option: %s\n\n", arg.c_str());
      printUsage();
      return 2;
    }
  }

  // Clamp the knobs that control CPU load so a typo cannot ask for a
  // 1x1 frame or a 0-fps loop.
  frameWidth = std::max(64, std::min(frameWidth, 4096));
  frameHeight = std::max(64, std::min(frameHeight, 4096));
  maxFps = std::max(5, std::min(maxFps, 60));
  jpegQuality = std::max(10, std::min(jpegQuality, 100));

  WorldServerOptions opts;
  opts.port = port;
  opts.bindAddress = webBindAddress;
  opts.authToken = webAuthToken;
  opts.worldPath = worldPath;
  opts.assetsDir = assetsDir;
  opts.profilesDir = profilesDir;
  opts.musicDir = musicDir;
  opts.sfxDir = sfxDir;
  opts.uiFontPath = uiFontPath;
  opts.uiFontBoldPath = uiFontBoldPath;
  opts.frameHud = frameHud;
  opts.aiModel = aiModel;
  opts.aiAlternateModel = aiAlternateModel;
  opts.aiMode = aiMode;
  opts.aiPredictivePass = aiPredictivePass;
  opts.brandingDir = brandingDir;
  opts.playWorld = playWorld;
  opts.gameMenu = gameMenu;
  opts.desktopMode = desktopMode;
  opts.frameWidth = frameWidth;
  opts.frameHeight = frameHeight;
  opts.maxFps = maxFps;
  opts.jpegQuality = jpegQuality;
  opts.broker = broker;
  opts.room = roomCode;
  opts.playerName = playerName;
  return runWorldServer(opts);
}

int runWorldServer(const WorldServerOptions& opts) {
  running.store(true);  // re-arm after a shutdown, so the APK can restart

  const i32 port = opts.port;
  const std::string webBindAddress = opts.bindAddress;
  const std::string webAuthToken = opts.authToken;
  const std::string worldPath = opts.worldPath;
  std::string assetsDir = opts.assetsDir;
  std::string profilesDir = opts.profilesDir;
  const std::string musicDir = opts.musicDir;
  std::string brandingDir = opts.brandingDir;
  const bool frameHud = opts.frameHud;
  const std::string playWorld = opts.playWorld;
  const bool gameMenu = opts.gameMenu;
  const bool desktopMode = opts.desktopMode;
  const i32 frameWidth = opts.frameWidth;
  const i32 frameHeight = opts.frameHeight;
  const i32 maxFps = opts.maxFps;
  const i32 jpegQuality = opts.jpegQuality;

#ifdef KIMIA_EMBEDDED_ASSETS
  // Self-contained build (single .exe / .apk): unpack the bundled
  // Profiles/Worlds/Branding once into a writable directory and point the
  // editor there, so the app runs with nothing next to it. CLI defaults are
  // only replaced when the user did not pass an explicit path.
  {
    static std::string embeddedRoot;
    static bool embeddedResolved = false;
    if (!embeddedResolved) {
      embeddedResolved = true;
      std::filesystem::path base = opts.unpackDir.empty() ? std::filesystem::temp_directory_path()
                                                          : std::filesystem::path(opts.unpackDir);
      base /= "kimia_engine";
      base /= kimia::kEngineVersion;
      std::error_code ec;
      const std::filesystem::path sentinel = base / ".complete";
      if (!std::filesystem::exists(sentinel, ec)) {
        ec.clear();
        std::filesystem::remove_all(base, ec);
        ec.clear();
        if (kimia::embedded::extractAll(base.string())) {
          std::ofstream stamp(sentinel, std::ios::binary);
          if (stamp) stamp << kimia::kEngineVersion;
        }
      }
      if (std::filesystem::exists(sentinel, ec)) embeddedRoot = base.string();
    }
    if (!embeddedRoot.empty()) {
      if (assetsDir == "assets") assetsDir = embeddedRoot + "/assets";
      if (profilesDir == "profiles") profilesDir = embeddedRoot + "/profiles";
      if (brandingDir.empty()) brandingDir = embeddedRoot + "/Branding";
    }
  }
#endif

  // The source tree spells the folder `Profiles/`; builds and packages copy
  // it as `profiles/`. Run from the repository root on a case-sensitive file
  // system, a plain `kimia_world` would otherwise miss the shipped game files.
  {
    std::error_code ec;
    if (profilesDir == "profiles" && !std::filesystem::is_directory("profiles", ec) &&
        std::filesystem::is_directory("Profiles", ec)) {
      profilesDir = "Profiles";
    }
  }

  WorldEditor editor;
  // A published game opens straight into its world; the editor opens on
  // its menu as before.
  bool publishedGame = false;
  // The Workbench API runs on the server's accept thread while this loop
  // is updating the world, so both sides take this lock. Without it a
  // request landing mid-update would be a genuine data race.
  std::mutex editorMutex;
  editor.setWorldPath(worldPath);
  editor.setImportDirectory(assetsDir);
  editor.setProfileDirectory(profilesDir);  // built-ins + *.kimiaprofile files
  if (!playWorld.empty()) {
    std::string startError;
    if (editor.startPublished(playWorld, startError)) {
      publishedGame = true;
      if (gameMenu) editor.showTitle();  // the cinematic title, not straight in
    } else {
      std::printf("cannot open the game '%s': %s\n", playWorld.c_str(), startError.c_str());
      return 2;
    }
  } else {
    // The world named on the command line, when there is one: `--world FILE`
    // is documented as "save/load", and this is the load half. It used to be
    // the save path only, so asking the editor to open a world silently
    // opened the demo instead.
    std::string startError;
    bool opened = false;
    if (std::filesystem::exists(worldPath)) {
      opened = editor.loadWorld(worldPath, startError);
      if (!opened) {
        std::printf("cannot open the world '%s': %s\n", worldPath.c_str(), startError.c_str());
      }
    }
    // The Workbench needs a non-empty world for Hierarchy/Inspector/Project
    // to have anything to show. Try the shipped "street kids" demo first;
    // if that is missing (e.g. a freshly-built tree without the embedded
    // assets extracted yet), fall back to a fresh ground + player + ball
    // built from the default "golf" profile so every panel has something.
    const std::string streetDemo = (assetsDir == "assets" ? std::string("Worlds/street_kids.kimia")
                                                          : assetsDir + "/../Worlds/street_kids.kimia");
    bool demoLoaded = false;
    if (!opened) demoLoaded = editor.loadWorld(streetDemo, startError);
    // The shipped demo is the football the phone plays ("the game that loads
    // by itself"): boot straight into the match instead of the builder. The
    // Workbench is one «منو» tap away, and --world/--play still open exactly
    // what they were asked for.
    if (demoLoaded) editor.enterPlayMode();
    if (!opened && !demoLoaded) {
      // builtinProfiles() returns its vector BY VALUE, so the profile has to
      // be copied out of the loop. Holding a pointer into that range-for left
      // it dangling the moment the loop ended, and this fallback — reached
      // whenever Worlds/street_kids.kimia is not next to the asset folder —
      // crashed on startup instead of building the stand-in world.
      kimia::GameProfile golf;
      bool hasGolf = false;
      for (const kimia::GameProfile& p : kimia::builtinProfiles()) {
        if (p.name == "golf") {
          golf = p;
          hasGolf = true;
          break;
        }
      }
      if (hasGolf) {
        editor.createWorld(golf);
        editor.createObject("player", Vec3{0.0, 0.0, 4.0});
        editor.createObject("ball", Vec3{0.0, 0.0, 3.0});
        editor.createObject("hole", Vec3{0.0, 0.0, -2.0});
      }
    }
  }

  if (opts.aiPredictivePass && (opts.aiModel.empty() || !opts.broker.empty())) {
    std::printf("predictive pass requires a local neural model and no network broker\n");
    return 2;
  }
  editor.setNeuralPredictivePass(opts.aiPredictivePass);
  // A model is loaded only from an explicit local path, never from an HTTP
  // request. Fail closed instead of labeling the code fallback as neural.
  if (opts.aiMode != "code" && opts.aiMode != "neural") {
    std::printf("invalid AI mode: use code or neural\n");
    return 2;
  }
  // All policies are loaded and validated at startup. The browser can only
  // choose between these immutable in-memory objects, never request a path.
  struct AiModels {
    kimia::NeuralPolicy primary;
    kimia::NeuralPolicy alternate;
    bool primaryLoaded = false;
    bool alternateLoaded = false;
    bool alternateSelected = false;
  };
  auto models = std::make_shared<AiModels>();
  auto loadPolicy = [](const std::string& path, kimia::NeuralPolicy& policy) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file || file.tellg() < 0 || file.tellg() > 128 * 1024) {
      std::printf("cannot read neural policy (max 128 KB): %s\n", path.c_str());
      return false;
    }
    file.seekg(0);
    const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    std::string error;
    if (file.bad() || !policy.loadText(text, error)) {
      std::printf("invalid neural policy: %s\n", error.c_str());
      return false;
    }
    return true;
  };
  if (!opts.aiAlternateModel.empty() && opts.aiModel.empty()) {
    std::printf("an alternate policy requires a primary --ai-model\n");
    return 2;
  }
  if (!opts.aiModel.empty()) {
    if (!loadPolicy(opts.aiModel, models->primary) || !editor.setNeuralPolicy(models->primary)) return 2;
    models->primaryLoaded = true;
  }
  if (!opts.aiAlternateModel.empty()) {
    if (!loadPolicy(opts.aiAlternateModel, models->alternate)) return 2;
    models->alternateLoaded = true;
  }
  if (opts.aiMode == "neural") {
    if (!opts.broker.empty() || !editor.setAiMode(WorldEditor::AiMode::Neural)) {
      std::printf("neural AI requires a valid model and a local match; network lockstep is not supported\n");
      return 2;
    }
  }

  if (opts.aiPredictivePass)
    std::printf("experimental pass filter configured; applies only in local neural mode\n");

  // The online room, when one was asked for: the socket opens now so a bad
  // broker address fails here, in words, rather than as an empty street.
  std::unique_ptr<OnlineRoom> online;
  if (!opts.broker.empty()) {
    online = std::make_unique<OnlineRoom>();
    std::string netError;
    if (!online->open(opts.broker, opts.room, opts.playerName, editor.teamSize(), netError)) {
      std::printf("cannot reach the broker %s: %s\n", opts.broker.c_str(), netError.c_str());
      return 2;
    }
    if (opts.room.empty()) {
      std::printf("hosting room %s on %s — friends join with --room %s\n", online->config.room.c_str(),
                  opts.broker.c_str(), online->config.room.c_str());
    } else {
      std::printf("joining room %s on %s\n", online->config.room.c_str(), opts.broker.c_str());
    }
    std::fflush(stdout);  // the code is for copying out of a terminal, now
  }

  EngineOptions options;
  options.headless = !desktopMode;
  options.windowHidden = !desktopMode;
  options.preferD3D11 = desktopMode;
  options.windowWidth = 640;
  options.windowHeight = 480;
  options.enableWeb = true;
  options.webPort = static_cast<u16>(port);
  options.webBindAddress = webBindAddress;
  options.webAuthToken = webAuthToken;
  options.windowTitle = "KIMIA World";
  Engine engine;
  if (!engine.initialize(options)) {
    std::printf("engine init failed\n");
    return 1;
  }
  if (engine.server() == nullptr) {
    std::printf(
        "web server failed to start on %s:%d — the port is probably already in use.\n"
        "  kill the old process (pkill -f kimia_world) or pick another port with --port N.\n",
        webBindAddress.c_str(), port);
    return 1;
  }

  // Physical-keyboard keymap: 1-6 pick options, arrows move, Shift = fine,
  // r/b actions.
  const char* keymapJs =
      "var km={'1':'t:num1','2':'t:num2','3':'t:num3','4':'t:num4','5':'t:num5','6':'t:num6',"
      "'7':'t:num7','8':'t:num8','9':'t:num9',"
      "'r':'t:r','b':'t:b','j':'t:j',' ':'h:space','ArrowUp':'h:up','ArrowDown':'h:down','ArrowLeft':'h:left',"
      "'ArrowRight':'h:right','Shift':'h:shift',"
      "'c':'h:c','q':'h:q','e':'h:e','f':'h:f','h':'t:h','p':'t:p'};\n"
      "function kmd(e,down){if(down&&e.target&&e.target.closest&&e.target.closest('#music-control'))return;var m=km[e.key];if(!m)return;e.preventDefault();"
      "if(m[0]==='h')post('key='+m.slice(2)+'&down='+(down?1:0));else if(down)post('tap='+m.slice(2));}\n"
      "window.addEventListener('keydown',function(e){kmd(e,true);});\n"
      "window.addEventListener('keyup',function(e){kmd(e,false);});";

  engine.server()->stop();
  if (!musicDir.empty()) {
    std::vector<kimia::web::MusicTrack> music;
    const std::filesystem::path root = std::filesystem::u8path(musicDir);
    std::error_code ec;
    std::filesystem::recursive_directory_iterator it(root, std::filesystem::directory_options::skip_permission_denied, ec), end;
    for (; !ec && it != end && music.size() < 128U; it.increment(ec)) {
      std::error_code entryError;
      if (it->is_symlink(entryError) || !it->is_regular_file(entryError) || entryError) continue;
      std::string ext = it->path().extension().u8string();
      std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      if (ext != ".mp3") continue;
      const auto label = it->path().lexically_relative(root).generic_u8string();
      const auto groupName = it->path().lexically_relative(root).begin()->u8string();
      std::string group;
      if (groupName == "First half time") group = "first";
      else if (groupName == "Second half time") group = "second";
      else if (groupName == "Overtime") group = "overtime";
      else if (groupName == "Tournament") group = "tournament";
      else if (groupName == "menu") group = "menu";
      music.push_back({label, it->path().u8string(), group});
    }
    std::sort(music.begin(), music.end(), [](const auto& a, const auto& b) { return a.label < b.label; });
    std::printf("Music: %zu MP3 tracks for the browser viewer%s\n", music.size(), ec ? " (scan interrupted)" : "");
    engine.server()->setMusicTracks(std::move(music));
    engine.server()->setMusicPhase(kimia::musicPhaseFor(editor));
  }
  // The IFS font for the page's menu (stage 38): loaded once, served at
  // /ui-font.ttf, dressed onto the menu by makePageHtml.
  bool uiFont = false;
  if (!opts.uiFontPath.empty()) {
    std::ifstream fontFile(std::filesystem::u8path(opts.uiFontPath), std::ios::binary);
    if (fontFile) {
      std::vector<kimia::u8> fontBytes((std::istreambuf_iterator<char>(fontFile)),
                                       std::istreambuf_iterator<char>());
      uiFont = !fontBytes.empty();
      if (uiFont) engine.server()->setUiFont(std::move(fontBytes));
    }
    if (!uiFont) std::fprintf(stderr, "ui font: cannot read %s\n", opts.uiFontPath.c_str());
  }
  if (uiFont && !opts.uiFontBoldPath.empty()) {
    std::ifstream fontFile(std::filesystem::u8path(opts.uiFontBoldPath), std::ios::binary);
    if (fontFile) {
      std::vector<kimia::u8> fontBytes((std::istreambuf_iterator<char>(fontFile)),
                                       std::istreambuf_iterator<char>());
      if (!fontBytes.empty()) engine.server()->setUiFontBold(std::move(fontBytes));
    } else {
      std::fprintf(stderr, "ui font (bold): cannot read %s\n", opts.uiFontBoldPath.c_str());
    }
  }
  // The street menu's emblems (KIMIA / V2ZAS STUDIO), when their SVGs sit
  // where the app can see them. Missing marks are fine: the wordmarks stand.
  const bool emblems = kimia::web::loadEmblemsFrom(*engine.server(), brandingDir);
  if (!engine.server()->start(
          options.webPort,
          kimia::web::makePageHtml(
              publishedGame ? editor.world().name : std::string("KIMIA World"), {}, keymapJs,
              publishedGame
                  ? (editor.arenaMode() ? (editor.lootMode() ? std::string("arrows move; Q/E aim; hold F to fire; R reloads; H uses medkit; 1 starts a new round") : std::string("arrows move; Q/E aim; hold F to fire; R reloads; 1 starts a new round"))
                                        : std::string("arrows move, Space = jump, and the pads below are your controls"))
                  : std::string("everything is menus: tap 1-9 for the options, arrows move, Shift = fine, "
                                "r resets, b opens the menu, Space = jump (or hold to charge a shot), "
                                "hold c = dribble, hold q/e = curl, p = pass"),
              !publishedGame, uiFont, publishedGame),
          kimia::web::ServerOptions{options.webBindAddress, options.webAuthToken})) {
    std::printf("web server failed to restart on %s:%d\n", options.webBindAddress.c_str(), port);
    return 1;
  }
  // The intro film, if the Branding folder shipped with this build.
  const bool intro = kimia::web::loadIntroFrom(*engine.server(), brandingDir);
  const std::string d3dStatus = engine.d3d11Available() ? engine.d3d11().adapterName() + " (FL " +
                                                              engine.d3d11().featureLevelName() + ")"
                                                        : std::string("off");
  // Which GL renderer is actually behind the engine's GL path, so a
  // headless box (PS4) reports its GPU by name in one glance.
  std::string glStatus = "no (software)";
  if (engine.glAvailable()) {
    const kimia::GLchar* s = kimia::GLFunctions::instance().getString(kimia::GL_RENDERER);
    const std::string name = s != nullptr ? s : "";
    // Saying only "yes" here would be a lie on a machine whose whole GL is
    // Mesa's CPU driver: the GL path does run, it just runs on the CPU.
    glStatus = name.empty()                                ? std::string("yes")
               : kimia::glRendererIsSoftware(name.c_str()) ? std::string("yes (") + name + ", on CPU)"
                                                           : std::string("yes (") + name + ")";
  }
  std::printf("KIMIA World %s serving on port %d | GL: %s | D3D11: %s | games: %d\n", kimia::kEngineVersion,
              static_cast<i32>(engine.server()->port()), glStatus.c_str(), d3dStatus.c_str(),
              static_cast<i32>(editor.profileCount()));
  std::printf("intro: %s\n", intro ? "yes" : "no (no Branding/kimia-intro.mp4)");
  std::printf("emblems: %s\n", emblems ? "yes (svg)" : "no (wordmark only)");

  Renderer renderer;
  std::string rendererError;
  if (engine.glAvailable() && !renderer.initialize(rendererError)) {
    std::printf("renderer init failed: %s\n", rendererError.c_str());
  }
  registerSounds(*engine.server(), engine.audioOut(), opts.sfxDir);



  // --- KIMIA Workbench (stage 32) ---
  // The editor page and the API behind it. The server hands requests to
  // the studio layer, which asks the WorldEditor real questions — so
  // every decision stays in the engine where it is tested, and the page
  // is only ever a view of it.
  //
  // The handler runs on the server's accept thread while the main loop is
  // updating the world, so it takes the same lock the frame loop uses.
  // A published game serves NO editor. Leaving /bench reachable would let
  // anyone you gave the game to open the builder and take it apart.
  if (!publishedGame) {
    engine.server()->setPage("/bench", kimia::studio::benchPage());
    engine.server()->setPage("/architecture", kimia::studio::architecturePage());
  }
  engine.server()->setApiHandler(
      [&editor, &editorMutex, models, publishedGame, onlineRequested = !opts.broker.empty()](
          const std::string& path, const std::map<std::string, std::string>& params) {
        // Only the game settings are exposed by a published game.
        const bool gameAi = path == "/api/game/ai" || path == "/api/game/ai/set" || path == "/api/game/ai/model";
        if (publishedGame && !gameAi) return std::string("{\"ok\":false,\"error\":\"published game\"}");
        std::lock_guard<std::mutex> lock(editorMutex);
        if (path == "/api/game/ai/model") {
          const auto selection = params.find("model");
          if (selection == params.end() || (selection->second != "primary" && selection->second != "alternate"))
            return std::string("{\"ok\":false,\"error\":\"unknown model\"}");
          const bool alternate = selection->second == "alternate";
          if (onlineRequested || editor.netMode() || (alternate ? !models->alternateLoaded : !models->primaryLoaded))
            return std::string("{\"ok\":false,\"error\":\"model unavailable for this match\"}");
          if (!editor.setNeuralPolicy(alternate ? models->alternate : models->primary))
            return std::string("{\"ok\":false,\"error\":\"model change refused\"}");
          models->alternateSelected = alternate;
        }
        std::string result = kimia::studio::handleApi(editor,
            path == "/api/game/ai/model" ? "/api/game/ai" : path, params, onlineRequested);
        if (gameAi && result.find("{\"ok\":true") == 0U && !result.empty() && result.back() == '}') {
          result.pop_back();
          result += ",\"alternateLoaded\":" + std::string(models->alternateLoaded ? "true" : "false") +
                    ",\"selectedModel\":\"" +
                    std::string(!models->primaryLoaded ? "none" : (models->alternateSelected ? "alternate" : "primary")) + "\"}";
        }
        return result;
      });
  engine.server()->setUploadHandler(
      [&editor, &editorMutex, publishedGame](const std::string& path,
                                             const std::map<std::string, std::string>& params,
                                             const std::string& body) {
        if (publishedGame) return std::string("{\"ok\":false,\"error\":\"published game\"}");
        std::lock_guard<std::mutex> lock(editorMutex);
        if (path == "/api/architecture/import-world") return kimia::studio::importWorldText(editor,body);
        return kimia::studio::saveAssetFile(editor, params, body);
      });

  // The frame's three engine-side helpers (see Documentation/Architecture.md):
  // a file read goes through the asset manager, the draw list comes from the
  // scene builder, and the camera rig is the camera controller. The loop
  // itself only moves data between them.
  //
  // The manager is the EDITOR'S (editor.assetManager()), not a second one:
  // importing a model, previewing it in the Workbench and drawing it every
  // frame are then three readers of one cache, so a file is parsed once for
  // the whole session however many of them touch it.
  kimia::RenderSceneBuilder sceneBuilder(editor.assetManager());
  kimia::CameraController cameraController;
  i32 width = frameWidth;
  i32 height = frameHeight;

  std::signal(SIGINT, onSignal);
  const auto frameStart = std::chrono::steady_clock::now();
  auto lastTime = frameStart;
  // Cap the web loop at maxFps. Every frame is a full software raster plus a
  // PNG encode, so the cap is what keeps a phone from cooking itself.
  const std::chrono::microseconds frameBudget(1000000 / maxFps);
  kimia::RuntimeLoop runtimeLoop;
  bool d3dFailed = false;
  // Experimental opt-in for the software capture path only. The existing
  // command-line interface and the default renderer remain unchanged.
  const char* softwareAAEnv = std::getenv("KIMIA_SOFTWARE_AA");
  const bool softwareAARequested = softwareAAEnv != nullptr && std::string(softwareAAEnv) == "ssaa2x";
  const bool softwareAutoRequested = softwareAAEnv != nullptr && std::string(softwareAAEnv) == "auto";
  if (softwareAAEnv != nullptr && softwareAAEnv[0] != '\0' && !softwareAARequested && !softwareAutoRequested) {
    std::printf("software AA: unknown KIMIA_SOFTWARE_AA value; using existing rendering path\n");
  }
  kimia::SoftwareQualityRequest softwareQuality;
  softwareQuality.mode = kimia::SoftwareAAMode::Supersample2x;
  softwareQuality.allowNativeFallback = true;
  softwareQuality.maxPixelBufferBytes = 256U * 1024U * 1024U;
  // Experimental opt-in software color-pass culling, also capture-only and
  // off by default. Works with ssaa2x/auto or on its own (Native quality
  // path); it is not a GPU feature and does not touch the D3D11/GL paths.
  const char* softwareCullingEnv = std::getenv("KIMIA_SOFTWARE_CULLING");
  if (softwareCullingEnv != nullptr && softwareCullingEnv[0] != '\0') {
    const std::string cullingValue(softwareCullingEnv);
    if (cullingValue == "off") {
      softwareQuality.culling = kimia::SoftwareCullingMode::Off;
    } else if (cullingValue == "side") {
      softwareQuality.culling = kimia::SoftwareCullingMode::SideCulling;
    } else if (cullingValue == "parallel") {
      softwareQuality.culling = kimia::SoftwareCullingMode::ParallelSideCulling;
    } else {
      std::printf("software culling: unknown KIMIA_SOFTWARE_CULLING value; culling stays off\n");
    }
  }
  const bool softwareCullingRequested = softwareQuality.culling != kimia::SoftwareCullingMode::Off;
  std::unique_ptr<kimia::JobSystem> softwareCullingJobs;
  if (softwareQuality.culling == kimia::SoftwareCullingMode::ParallelSideCulling) {
    softwareCullingJobs = std::make_unique<kimia::JobSystem>(4U, 64U);
    softwareQuality.jobs = softwareCullingJobs.get();
  }
  // Experimental opt-in distance-based mesh LOD for the software capture
  // path. Each object's mesh is replaced by the coarsest cached LOD level
  // whose measured position error stays within slope * camera distance.
  // Default off; images intentionally differ from the source mesh, only the
  // declared error bound is guaranteed. No GPU, Android or D3D11 coverage.
  const char* softwareLodEnv = std::getenv("KIMIA_SOFTWARE_LOD");
  bool softwareLodRequested = false;
  if (softwareLodEnv != nullptr && softwareLodEnv[0] != '\0') {
    const std::string lodValue(softwareLodEnv);
    if (lodValue == "off") {
      softwareLodRequested = false;
    } else if (lodValue == "distance") {
      softwareLodRequested = true;
    } else {
      std::printf("software LOD: unknown KIMIA_SOFTWARE_LOD value; LOD stays off\n");
    }
  }
  std::unique_ptr<kimia::MeshLodCache> softwareLodCache;
  if (softwareLodRequested) {
    kimia::MeshLodCacheOptions lodOptions;
    lodOptions.baseCellSize = 0.08;
    lodOptions.cellSizeFactor = 2.0;
    lodOptions.maxAdditionalLevels = 3;
    lodOptions.errorSlope = 0.01;  // allowed position error = 1% of distance
    softwareLodCache = std::make_unique<kimia::MeshLodCache>(lodOptions);
  }
  // The Kimia image technologies (opt-in, capture path): TextureUpscale +
  // CAS sharpen as a load-time texture policy (AssetManager), EdgeSmooth on
  // each captured frame, and FrameGeneration between published frames.
  // All off by default; the existing rendering path is unchanged.
  i32 textureUpscaleFloor = 0;
  if (const char* env = std::getenv("KIMIA_TEXTURE_UPSCALE"); env != nullptr && env[0] != '\0') {
    textureUpscaleFloor = std::atoi(env);
    if (textureUpscaleFloor < 8 || textureUpscaleFloor > 8192) {
      std::printf("texture quality: KIMIA_TEXTURE_UPSCALE out of range (8..8192); upscale stays off\n");
      textureUpscaleFloor = 0;
    }
  }
  kimia::f32 textureSharpen = 0.0f;
  if (const char* env = std::getenv("KIMIA_TEXTURE_SHARPEN"); env != nullptr && env[0] != '\0') {
    const f64 value = std::atof(env);
    if (value >= 0.0 && value <= 1.0) {
      textureSharpen = static_cast<kimia::f32>(value);
    } else {
      std::printf("texture quality: KIMIA_TEXTURE_SHARPEN out of range (0..1); sharpen stays off\n");
    }
  }
  if (textureUpscaleFloor > 0 || textureSharpen > 0.0f) {
    kimia::AssetManager::TextureQuality quality;
    quality.upscaleFloor = textureUpscaleFloor;
    quality.sharpen = textureSharpen;
    editor.assetManager().setTextureQuality(quality);
    std::printf("texture quality: upscale floor=%d sharpen=%.2f (applies as textures load)\n",
                textureUpscaleFloor, static_cast<f64>(textureSharpen));
    std::fflush(stdout);
  }
  kimia::f32 edgeSmoothStrength = 0.0f;
  if (const char* env = std::getenv("KIMIA_EDGE_SMOOTH"); env != nullptr && env[0] != '\0') {
    const f64 value = std::atof(env);
    if (value >= 0.0 && value <= 1.0) {
      edgeSmoothStrength = static_cast<kimia::f32>(value);
    } else {
      std::printf("edge smooth: KIMIA_EDGE_SMOOTH out of range (0..1); stays off\n");
    }
  }
  if (edgeSmoothStrength > 0.0f) {
    std::printf("edge smooth: strength=%.2f on captured frames\n", static_cast<f64>(edgeSmoothStrength));
    std::fflush(stdout);
  }
  kimia::u32 frameGenInBetweens = 0;
  if (const char* env = std::getenv("KIMIA_FRAME_GEN"); env != nullptr && env[0] != '\0') {
    const i32 value = std::atoi(env);
    if (value >= 0 && value <= 3) {
      frameGenInBetweens = static_cast<kimia::u32>(value);
    } else {
      std::printf("frame generation: KIMIA_FRAME_GEN out of range (0..3); stays off\n");
    }
  }
  // Cheaper motion-compensated settings for the live capture path: bigger
  // blocks and a narrower search keep the synthesized frame honest without
  // costing a second of CPU per captured frame on small machines.
  kimia::FrameInterpolator::Config frameInterpConfig;
  frameInterpConfig.mode = kimia::FrameGenOptions::Mode::MotionCompensated;
  frameInterpConfig.blockSize = 16;
  frameInterpConfig.searchRadius = 4;
  frameInterpConfig.occlusionThreshold = 30;
  kimia::FrameInterpolator frameInterpolator(frameInterpConfig);
  std::string frameInterpScreen;
  if (frameGenInBetweens > 0U) {
    std::printf("frame generation: %u synthesized frame(s) between captures\n", frameGenInBetweens);
    std::fflush(stdout);
  }
  // The cine finishing pass (opt-in, software capture path): a low warm
  // sun at 14 degrees, a real soft shadow map, procedural breakup of
  // flat colour, wet asphalt with puddles, height fog, SSAO, planar
  // reflections, per-object motion blur and emissive bloom. Applied to
  // the built scene per frame below; see Documentation/CineRender.md.
  const char* cineEnv = std::getenv("KIMIA_CINE");
  const bool cineEnabled = cineEnv != nullptr && std::string(cineEnv) == "1";
  if (cineEnabled) {
    // Real shadows replace the builder's blob-disc stand-ins.
    sceneBuilder.setSoftwareShadows(true);
    std::printf("cine pass: on (KIMIA_CINE=1; software capture path)\n");
    std::fflush(stdout);
  }
  kimia::Vec3 cinePrevCamera{0.0, 0.0, 0.0};
  bool cineHaveCamera = false;
  auto cinePrevTime = std::chrono::steady_clock::now();
  kimia::AdaptiveSoftwareQuality adaptiveSoftwareQuality(std::chrono::duration<f64, std::milli>(frameBudget).count());
  std::string lastSoftwareAAState;

  while (running.load() && !editor.quitRequested()) {
    const auto now = std::chrono::steady_clock::now();
    f64 dt = static_cast<f64>(std::chrono::duration_cast<std::chrono::microseconds>(now - lastTime).count()) /
             1000000.0;
    lastTime = now;
    dt = clamp(dt, 0.0, 0.1);

    if (!engine.poll()) break;
    if (desktopMode && engine.window() != nullptr) {
      width = std::max<i32>(1, engine.window()->width());
      height = std::max<i32>(1, engine.window()->height());
    }
    kimia::InputState& input = engine.input();

    if (input.pressed(Key::Escape)) break;

    // Guards the world while this frame reads and steps it. It is released
    // before the server is touched below: the server takes its own lock,
    // and the API handler takes this one, so holding both at once here
    // would be a lock-order inversion. It deadlocked the first time it ran.
    std::unique_lock<std::mutex> editorLock(editorMutex);
    // One call turns this frame's keys, mouse and controller into what the
    // world should do (Engine/View/InputRouter). The camera contract it
    // returns is applied to the rig immediately, exactly where the inline
    // version used to orbit and zoom.
    const kimia::RoutedInput routed = kimia::routeEditorInput(editor, input, dt);
    cameraController.applyInput(routed.camera);
    cameraController.update(editor, dt);
    // The agent walker's session (see /api/agent/*) owns the player and
    // the camera while it runs: it overrides the keyboard's move stick
    // below and puts the rig where the walker stands and looks.
    if (editor.agentWalker().active()) {
      cameraController.setRig(editor.agentWalker().rigFor(editor));
    }
    // Hand the camera to the engine so a tap on the picture can be turned
    // into an object. The app owns the camera; the engine owns the decision
    // about what was hit, where it can be tested.
    editor.setViewport(cameraController.viewport(width, height));

    runtimeLoop.pause(editor.playing() && editor.paused());
    if (online) {
      online->pump(editor, std::chrono::duration<f64>(now.time_since_epoch()).count());
    }
    if (online && online->session && !online->over) {
      // A networked match runs on the ledger's clock: one update per tick
      // the room agreed on, never one per wall-clock frame.
      online->netStep(editor, dt, routed.moveX, routed.moveZ, routed.sprint);
    } else {
      if (editor.agentWalker().active()) editor.agentWalker().applyTo(editor, dt);
      runtimeLoop.tick(dt, [&editor](f64 fixedStep) { editor.update(fixedStep); });
    }
    runtimeLoop.beginRenderFrame();
    // Drains the world's events: a component bound to "goal" or "kick" fires
    // (with no game code knowing it exists, stage 31) and the sound cue for
    // each event comes back from the engine's own table.
    for (const char* cue : kimia::pumpGameplayEvents(editor)) {
      engine.server()->playSound(cue);
      engine.audioOut().playCue(cue);
    }
    // Sounds queued by those components.
    for (const std::string& sound : editor.drainTriggeredSounds()) {
      // File-backed component cues are decoded lazily, not silently dropped
      // because only the procedural bank happened to be registered at boot.
      static std::map<std::string, bool> fileSounds;
      if (fileSounds.find(sound) == fileSounds.end()) {
        std::string error;
        const auto audio = kimia::assets::loadAudio(editor.assetManager().resolve(sound), error);
        fileSounds[sound] = audio.has_value();
        if (audio.has_value()) {
          engine.server()->registerSound(sound, audio->encodeWAV());
          engine.audioOut().registerSound(sound, *audio);
        }
        else
          std::cerr << "Sound " << sound << ": " << error << '\n';
      }
      engine.server()->playSound(sound);
      engine.audioOut().playCue(sound);
    }

    // --- Build the frame ---
    // The frame's clear colour, then the draw list from the engine's scene
    // builder (models, materials, textures, posed characters, ghosts,
    // markers): a file read goes through the asset manager and never through
    // this loop.
    const kimia::EnvironmentColors colors = kimia::environmentColors(editor.world().environment);
    RenderScene scene;
    sceneBuilder.build(editor, scene);
    cameraController.applyTo(scene, width, height);
    if (cineEnabled) {
      // Camera velocity for per-object motion blur: measured between
      // the last two frames and clamped, so a hitch cannot smear the
      // whole frame and a still camera blurs nothing.
      const auto cineNow = std::chrono::steady_clock::now();
      const f64 cineDt = std::chrono::duration<f64>(cineNow - cinePrevTime).count();
      cinePrevTime = cineNow;
      if (cineHaveCamera && cineDt > 1e-4 && cineDt < 0.5) {
        kimia::Vec3 camVel = (scene.cameraPosition - cinePrevCamera) * (1.0 / cineDt);
        const f64 camLen = camVel.length();
        if (camLen > 12.0) camVel = camVel * (12.0 / camLen);
        scene.cameraVelocity = camVel;
      }
      cinePrevCamera = scene.cameraPosition;
      cineHaveCamera = true;
      // The low warm sun: keep the profile hour's azimuth, pin the
      // elevation to 14 degrees above the horizon, deepen the gold.
      // The ACES fit at the end of the pipeline rolls it into sunset.
      kimia::Vec3 travel = scene.lightDirection.normalized();
      f64 horizLen = std::sqrt(travel.x * travel.x + travel.z * travel.z);
      if (horizLen < 1e-6) {
        travel.x = 0.6;
        travel.z = -0.35;
        horizLen = std::sqrt(travel.x * travel.x + travel.z * travel.z);
      }
      const f64 elev = 14.0 * 3.141592653589793 / 180.0;
      const f64 cosE = std::cos(elev);
      scene.lightDirection =
          kimia::Vec3{travel.x / horizLen * cosE, -std::sin(elev), travel.z / horizLen * cosE};
      scene.lightColor =
          kimia::Vec3{scene.lightColor.x * 4.2, scene.lightColor.y * 2.6, scene.lightColor.z * 1.35};
      scene.ambient = std::max(scene.ambient, 0.34);
      // Warm sand bounce (GI approximation): the court uplights
      // shadow sides with golden light, not flat grey.
      scene.ambientGround = kimia::Vec3{0.22, 0.155, 0.08};
      scene.proceduralNoise = 0.22;
      scene.normalDetail = 0.12;
      scene.softwareShadows = true;
      scene.shadowSoftness = 2.5;
      scene.fogColor = kimia::Vec3{0.55, 0.40, 0.25};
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

    // The PC path renders directly to the native swap chain. The web view
    // still receives a software/GL capture below, so hybrid editing works
    // without making the browser the primary display.
    if (!d3dFailed && engine.d3d11Available()) {
      std::string d3dError;
      if (!engine.d3d11().render(scene, width, height, d3dError)) {
        std::printf("D3D11 frame failed; falling back to software: %s\n", d3dError.c_str());
        d3dFailed = true;
      }
    }
    Image image;
    if (renderer.ready() && !cineEnabled) {
      renderer.render(scene, width, height);
      if (!renderer.captureImage(width, height, image)) image = Image{};
    }
    if (image.isEmpty()) {
      if (softwareAARequested || softwareAutoRequested || softwareCullingRequested || softwareLodRequested) {
        if (softwareAutoRequested) {
          softwareQuality.mode = adaptiveSoftwareQuality.requestForFrame(width, height, softwareQuality.maxPixelBufferBytes);
        } else if (!softwareAARequested) {
          softwareQuality.mode = kimia::SoftwareAAMode::Native;  // feature-only request (no AA)
        }
        kimia::RenderScene lodScene;
        const kimia::RenderScene* qualityScene = &scene;
        if (softwareLodCache) {
          lodScene = scene;
          for (auto& object : lodScene.objects) {
            if (object.mesh == nullptr) continue;
            const f64 dx = object.model.at(3, 0) - scene.cameraPosition.x;
            const f64 dy = object.model.at(3, 1) - scene.cameraPosition.y;
            const f64 dz = object.model.at(3, 2) - scene.cameraPosition.z;
            const auto lod = softwareLodCache->select(*object.mesh, std::sqrt(dx * dx + dy * dy + dz * dz));
            object.mesh = lod.mesh;
          }
          qualityScene = &lodScene;
        }
        kimia::SoftwareQualityStatus qualityStatus;
        const auto qualityStart = std::chrono::steady_clock::now();
        const bool rendered = kimia::renderSoftwareWithQuality(*qualityScene, width, height, colors.clear,
                                                               softwareQuality, image, qualityStatus);
        const f64 qualityMilliseconds =
            std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - qualityStart).count();
        if (softwareAutoRequested) adaptiveSoftwareQuality.observe(qualityMilliseconds, rendered, qualityStatus);
        std::string state;
        if (!rendered) {
          state = "failed: " + qualityStatus.reason;
        } else if (qualityStatus.usedFallback) {
          state = "native fallback: " + qualityStatus.reason;
        } else if (softwareAutoRequested && qualityStatus.active == kimia::SoftwareAAMode::Native) {
          state = "auto software Native active";
        } else if (softwareAutoRequested) {
          state = "auto software SSAA 2x active";
        } else if (softwareAARequested) {
          state = "software SSAA 2x active";
        } else {
          state = "software Native active";
        }
        if (qualityStatus.activeCulling == kimia::SoftwareCullingMode::SideCulling) {
          state += " (culling=side)";
        } else if (qualityStatus.activeCulling == kimia::SoftwareCullingMode::ParallelSideCulling) {
          state += " (culling=parallel)";
        }
        if (softwareLodCache) state += " (lod=distance)";
        if (state != lastSoftwareAAState) {
          std::printf("software AA: %s\n", state.c_str());
          std::fflush(stdout);
          lastSoftwareAAState = state;
        }
        if (!rendered) {
          editorLock.unlock();
          std::this_thread::sleep_for(frameBudget);
          continue;  // never publish a failed or partially rendered frame
        }
      } else {
        kimia::renderSoftware(scene, width, height, colors.clear, image);
      }
    } else if (softwareAARequested || softwareAutoRequested || softwareCullingRequested || softwareLodRequested) {
      if (softwareAutoRequested) adaptiveSoftwareQuality.reset();
      std::string featureLabel;
      if (softwareAARequested || softwareAutoRequested) featureLabel = "AA";
      if (softwareCullingRequested) featureLabel += featureLabel.empty() ? "culling" : "+culling";
      if (softwareLodRequested) featureLabel += featureLabel.empty() ? "LOD" : "+LOD";
      const std::string inactiveState = "inactive: GL capture (" + featureLabel + ")";
      if (lastSoftwareAAState != inactiveState) {
        lastSoftwareAAState = inactiveState;
        std::printf("software %s: requested but inactive on GL capture (not a GPU feature)\n",
                    featureLabel.c_str());
        std::fflush(stdout);
      }
    }
    if (edgeSmoothStrength > 0.0f && !image.isEmpty()) {
      kimia::EdgeSmoothOptions smoothOptions;
      smoothOptions.strength = edgeSmoothStrength;
      smoothOptions.lumaThreshold = 16;
      kimia::Image smoothed;
      std::string smoothError;
      if (kimia::smoothEdges(image, smoothOptions, image.pixels.size(), smoothed, smoothError)) {
        image = std::move(smoothed);
      }
    }
    if (frameHud) drawHud(image, editor);
    // The interface the USER laid out, over the engine's own corner text.
    // Drawn second so a panel can deliberately sit on top of it.
    kimia::drawHud(image, editor.hud(), editor.logic());

    // The game's own on-screen controls. Drawn last so a finger always
    // has something to aim at, whatever else is on screen.
    if (editor.playing()) {
      const kimia::InputMap& controls = editor.input();
      const i32 shortSide = image.width < image.height ? image.width : image.height;
      for (const kimia::Control* control : controls.touchControls()) {
        const i32 radius = static_cast<i32>(control->spot.size * 0.5 * static_cast<f64>(shortSide));
        const i32 cx = static_cast<i32>(control->spot.x * static_cast<f64>(image.width));
        const i32 cy = static_cast<i32>(control->spot.y * static_cast<f64>(image.height));
        kimia::font::fillRect(image, cx - radius, cy - radius, radius * 2, radius * 2, Vec3{0.12, 0.16, 0.22},
                              0.65);
        const std::string label = control->spot.label.empty() ? control->name : control->spot.label;
        const i32 textW = kimia::font::textWidth(label, 2);
        kimia::font::drawText(image, cx - textW / 2, cy - kimia::font::textHeight(2) / 2, label,
                              Vec3{0.95, 0.95, 1.0}, 2);
      }
      if (controls.showStick) {
        const i32 radius = static_cast<i32>(controls.stickSpot.size * 0.5 * static_cast<f64>(shortSide));
        const i32 cx = static_cast<i32>(controls.stickSpot.x * static_cast<f64>(image.width));
        const i32 cy = static_cast<i32>(controls.stickSpot.y * static_cast<f64>(image.height));
        kimia::font::fillRect(image, cx - radius, cy - radius, radius * 2, radius * 2, Vec3{0.10, 0.13, 0.18},
                              0.55);
        kimia::font::fillRect(image, cx - radius / 3, cy - radius / 3, (radius / 3) * 2, (radius / 3) * 2,
                              Vec3{0.35, 0.45, 0.6}, 0.9);
      }
    }
    if (desktopMode && engine.window() != nullptr && (d3dFailed || !engine.d3d11Available())) {
      engine.window()->present(image);
    }
    std::vector<u8> jpg = image.encodeJPG(jpegQuality);

    // --- Menu (buttons the user sees) ---
    kimia::web::Menu menu;
    menu.title = editor.menuTitle();
    // How the street page should dress this menu, and the name under the
    // emblem: the published game's screens get the FIFA-Street look, the
    // editor keeps its plain page.
    if (publishedGame) {
      const char* screen = editor.currentScreenName();
      const std::string screenName = screen != nullptr ? screen : "";
      if (screenName == "TITLE") menu.kind = "title";
      else if (screenName == "MODE" || screenName == "LOBBY" || screenName == "ROUNDEND") menu.kind = "menu";
      else if (screenName == "CONTROLS") menu.kind = "controls";
      else if (screenName == "PAUSED") menu.kind = "pause";
      else if (screenName == "PLAY" || screenName == "GOAL") menu.kind = "play";
      menu.game = editor.profile().title.empty() ? editor.world().name : editor.profile().title;
    }
    const std::vector<std::string> labels = editor.optionLabels();
    for (usize i = 0; i < labels.size(); ++i) {
      menu.taps.push_back({labels[i], "num" + std::to_string(i + 1U)});
    }
    for (const auto& pad : editor.holdPad()) menu.holds.push_back({pad.first, pad.second});
    for (const auto& pad : editor.tapPad()) menu.taps.push_back({pad.first, pad.second});

    const std::string stats = editor.statsLine();
    const char* screenNow = editor.currentScreenName();
    const std::string screenTag = screenNow != nullptr ? screenNow : "";
    const std::string musicPhase = musicDir.empty() ? "" : kimia::musicPhaseFor(editor);
    editorLock.unlock();  // never hold the world lock while calling the server
    if (!musicPhase.empty()) engine.server()->setMusicPhase(musicPhase);
    if (frameGenInBetweens > 0U) {
      // Reset on a screen cut so two unrelated screens are never blended.
      if (screenTag != frameInterpScreen) {
        frameInterpScreen = screenTag;
        frameInterpolator.reset();
      }
      std::vector<kimia::Image> inBetweens;
      std::string interpError;
      if (frameInterpolator.advance(image, frameGenInBetweens, inBetweens, interpError)) {
        for (const kimia::Image& mid : inBetweens) {
          engine.server()->publishFrame(mid.encodeJPG(jpegQuality), stats);
        }
      }
    }
    engine.server()->publishFrame(std::move(jpg), stats);
    engine.server()->setMenu(menu);
    engine.endFrame();

    const auto elapsed = std::chrono::steady_clock::now() - now;
    const auto left = frameBudget - std::chrono::duration_cast<std::chrono::microseconds>(elapsed);
    if (left.count() > 0) std::this_thread::sleep_for(left);
  }

  std::printf("bye | %s\n", editor.statsLine().c_str());
  return 0;
}

void requestWorldServerShutdown() { running.store(false); }
