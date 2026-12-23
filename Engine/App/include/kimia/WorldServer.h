#pragma once

#include <kimia/Types.h>

#include <string>

// Reusable entry point for the KIMIA World game/editor behind the WebViewer
// HTTP server. Shared by the CLI (Examples/WorldEditorApp.cpp) and the
// Android JNI wrapper (Android/app/src/main/cpp/jni_glue.cpp).
//
// Deliberately at global scope: the app translation unit relies on global
// `using kimia::X;` declarations, so a namespace would force hundreds of
// qualifications for no benefit here.
struct WorldServerOptions {
  kimia::i32 port = 8080;
  std::string bindAddress = "127.0.0.1";
  std::string authToken;  // empty = loopback only
  std::string worldPath = "my_world.kimia";
  std::string assetsDir = "assets";
  std::string profilesDir = "profiles";
  std::string musicDir;  // optional MP3 directory for the browser viewer
  std::string sfxDir;    // optional IFS SoundEffects directory (WAV cues)
  std::string uiFontPath;  // optional TTF for the page's menu type (IFS font)
  std::string uiFontBoldPath;  // optional bold weight of the same family
  bool frameHud = true;  // false: the pixel-font score strip is not baked into the frame
  std::string aiModel;   // optional validated offline-trained model file
  std::string aiAlternateModel;  // optional second local policy, preloaded before serving
  std::string aiMode = "code";  // code or neural; neural requires aiModel
  bool aiPredictivePass = false; // optional experimental neural pass filter
  std::string brandingDir;      // empty = auto-detect Branding/; "-" = skip intro
  std::string playWorld;        // non-empty = a published game, not the editor
  bool gameMenu = false;        // published game opens on the cinematic title
  std::string unpackDir;        // embedded-asset unpack root (empty = system temp)
  bool desktopMode = false;     // native window + D3D11 (PC only)
  kimia::i32 frameWidth = 640;  // software-capture size (lower = cooler phone)
  kimia::i32 frameHeight = 480;
  kimia::i32 maxFps = 30;       // web frame cap (lower = cooler phone)
  kimia::i32 jpegQuality = 80;  // stream JPEG quality 10..100
  // An online room (Street Iran phase 0): with a broker the app sits in the
  // alley lobby instead of the builder — hosting a new room when `room` is
  // empty, joining that code otherwise. HOST[:PORT]; 1883 by default.
  std::string broker;
  std::string room;
  std::string playerName;
};

// Runs the engine + WebViewer server and blocks until the app quits
// (SIGINT, a quit request, or the editor asking to quit). Returns the
// process exit code.
int runWorldServer(const WorldServerOptions& options);

// Thread-safe quit request. On desktop this is what SIGINT does; the Android
// wrapper calls it from Activity.onDestroy().
void requestWorldServerShutdown();
