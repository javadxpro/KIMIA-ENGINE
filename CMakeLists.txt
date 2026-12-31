cmake_minimum_required(VERSION 3.16)
# Engine version = MAJOR.MINOR.PATCH, bumped by the size of the change (bug
# fix / small: +0.0.1, stage / big: +0.1.0), never by the date. The same
# literal lives in Engine/Core/include/kimia/Version.h; the configure step
# below and a unit test keep the two identical. Bump both + add the entry at
# the top of CHANGELOG.md per release.
project(KIMIA VERSION 0.44.0 LANGUAGES C CXX)
file(STRINGS Engine/Core/include/kimia/Version.h KIMIA_VERSION_LINE REGEX "#define KIMIA_ENGINE_VERSION \"")
string(REGEX REPLACE ".*\"([0-9.]+)\".*" "\\1" KIMIA_HEADER_VERSION "${KIMIA_VERSION_LINE}")
if(NOT KIMIA_HEADER_VERSION STREQUAL PROJECT_VERSION)
  message(FATAL_ERROR "Version.h says ${KIMIA_HEADER_VERSION} but CMakeLists.txt says ${PROJECT_VERSION}")
endif()
message(STATUS "KIMIA engine version ${PROJECT_VERSION}")

option(KIMIA_WERROR "Treat warnings as errors" ON)
option(KIMIA_BUILD_TOOLS "Build the kimia_assets CLI tool" ON)
# Override in isolated builds so generated fixtures never touch source assets.
set(KIMIA_TEST_ASSET_DIR "${CMAKE_CURRENT_SOURCE_DIR}/Tests/assets" CACHE PATH "Test asset directory")
set(KIMIA_TEST_SCRATCH_DIR "${CMAKE_BINARY_DIR}/kimia_test_tmp" CACHE PATH "Scratch directory for aggregate tests")
if(WIN32)
  # The current aggregate tests contain Unix-only test clients. The PC runtime
  # is buildable by default; the test port is a separate migration task and
  # can be requested explicitly with -DKIMIA_BUILD_TESTS=ON.
  option(KIMIA_BUILD_TESTS "Build the aggregate test executable" OFF)
else()
  option(KIMIA_BUILD_TESTS "Build the aggregate test executable" ON)
endif()
option(KIMIA_ENABLE_SDL2 "Use SDL2 for the window backend when available" ON)
option(KIMIA_BUILD_PC "Build the Windows desktop path when targeting Windows" ON)
option(KIMIA_ENABLE_D3D11 "Build the Direct3D 11 renderer on Windows" ON)
# Explicit opt-in for the Android APK build. Deliberately NOT gated on the
# CMake `ANDROID` variable: Termux also defines ANDROID but must keep building
# only the plain headless executables. Only Android/app/build.gradle turns
# this on.
option(KIMIA_BUILD_ANDROID_JNI "Build the JNI shared library for the Android APK" OFF)
# Self-contained single-file builds: embed Profiles/Worlds/Branding into the
# binary and unpack them at runtime, so a lone .exe/.apk runs with nothing
# next to it. Needs a Python interpreter at build time.
option(KIMIA_EMBED_ASSETS "Embed game assets into the binary (self-contained exe/apk)" OFF)
set(KIMIA_RENDER_BACKEND "AUTO" CACHE STRING "Primary renderer: AUTO, D3D11, OPENGL or SOFTWARE")
set_property(CACHE KIMIA_RENDER_BACKEND PROPERTY STRINGS AUTO D3D11 OPENGL SOFTWARE)
string(TOUPPER "${KIMIA_RENDER_BACKEND}" KIMIA_RENDER_BACKEND_NORMALIZED)
if(NOT KIMIA_RENDER_BACKEND_NORMALIZED MATCHES "^(AUTO|D3D11|OPENGL|SOFTWARE)$")
  message(FATAL_ERROR "KIMIA_RENDER_BACKEND must be AUTO, D3D11, OPENGL or SOFTWARE")
endif()
if(KIMIA_RENDER_BACKEND_NORMALIZED STREQUAL "D3D11" AND NOT WIN32)
  message(FATAL_ERROR "KIMIA_RENDER_BACKEND=D3D11 requires a Windows build")
endif()
if(KIMIA_RENDER_BACKEND_NORMALIZED STREQUAL "D3D11" AND NOT KIMIA_ENABLE_D3D11)
  message(FATAL_ERROR "KIMIA_RENDER_BACKEND=D3D11 requires KIMIA_ENABLE_D3D11=ON")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)

# The JNI target is a shared library that links the static kimia_* archives.
# Those must be position-independent to link into a .so on arm64; the
# executables don't care either way.
if(KIMIA_BUILD_ANDROID_JNI)
  set(CMAKE_POSITION_INDEPENDENT_CODE ON)
endif()

# No build type given (the usual `cmake -B build` on a phone) -> Release: the
# software rasterizer draws every frame on the CPU, and an unoptimized build
# is several times slower there. Pass -DCMAKE_BUILD_TYPE=Debug to override.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type (Release by default)" FORCE)
endif()
message(STATUS "KIMIA build type: ${CMAKE_BUILD_TYPE}, compiler: ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")

# Keep the strict gate on GCC/Clang, but make the same project consumable by
# the Windows/MSVC toolchain selected for the PC rebuild. MSVC does not accept
# GCC's -W* switches; /permissive- and /W4 are the closest useful baseline.
if(MSVC)
  set(KIMIA_STRICT_WARNINGS /W4 /permissive- /utf-8)
  set(KIMIA_WERROR_FLAGS /WX)
  # C4996 ("'fopen': This function or variable may be unsafe") is a Microsoft
  # policy warning about the ISO C file API, not a defect: the engine uses
  # <cstdio> deliberately so the same code builds on Linux, Android, Termux and
  # WASM. Silencing the policy keeps /W4 + /WX meaningful for real findings.
  # (Found by the first windows-msvc-smoke run: Studio.cpp:244.)
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
else()
  # -Wsign-conversion is listed explicitly: GCC's -Wconversion does not imply
  # it in C++ but Clang's does.
  set(KIMIA_STRICT_WARNINGS -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion
                            -Wdouble-promotion)
  set(KIMIA_WERROR_FLAGS -Werror)
endif()

# Every first-party target gets the same gate. One function instead of the
# same four lines after each add_library/add_executable, so a new target
# cannot forget half of it.
function(kimia_strict_warnings target)
  target_compile_options(${target} PRIVATE ${KIMIA_STRICT_WARNINGS})
  if(KIMIA_WERROR)
    target_compile_options(${target} PRIVATE ${KIMIA_WERROR_FLAGS})
  endif()
endfunction()

# Binaries live in <build>/bin (the paths the engine spec's gates use).
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# --- Sanitizers (one switch for the whole tree) -----------------------------
# "Run the tests under ASan+UBSan" must be the same command on a laptop, in
# the devcontainer and in CI — so it is a cache variable, not a paragraph of
# hand-written flags in a workflow file:
#   cmake -B build-san -DKIMIA_SANITIZE=ADDRESS_UNDEFINED -DKIMIA_ENABLE_SDL2=OFF
# The flags are applied at directory scope, BEFORE the targets exist, so every
# first-party library and executable is instrumented. The one deliberate
# exception is the vendored stb PNG/JPEG writer (see kimia_stb_image_write
# below): upstream stb shifts into the sign bit on purpose.
set(KIMIA_SANITIZE "OFF" CACHE STRING "Sanitizer for the whole build: OFF, ADDRESS_UNDEFINED or THREAD")
set_property(CACHE KIMIA_SANITIZE PROPERTY STRINGS OFF ADDRESS_UNDEFINED THREAD)
string(TOUPPER "${KIMIA_SANITIZE}" KIMIA_SANITIZE_NORMALIZED)
if(NOT KIMIA_SANITIZE_NORMALIZED MATCHES "^(OFF|ADDRESS_UNDEFINED|THREAD)$")
  message(FATAL_ERROR "KIMIA_SANITIZE must be OFF, ADDRESS_UNDEFINED or THREAD")
endif()
if(NOT KIMIA_SANITIZE_NORMALIZED STREQUAL "OFF")
  if(MSVC)
    # clang-cl could, msvc cannot; refuse instead of silently building
    # without the checks the caller asked for.
    message(FATAL_ERROR "KIMIA_SANITIZE needs GCC or Clang, and the MSVC toolchain has neither.")
  endif()
  if(KIMIA_SANITIZE_NORMALIZED STREQUAL "ADDRESS_UNDEFINED")
    # -fno-sanitize-recover=all: a finding stops the run instead of printing a
    # line nobody reads, so a green KGL run really means "nothing found".
    set(KIMIA_SANITIZER_FLAGS -fsanitize=address,undefined -fno-omit-frame-pointer
                              -fno-sanitize-recover=all)
    set(KIMIA_SANITIZER_LINK_FLAGS -fsanitize=address,undefined)
  else()
    # ThreadSanitizer has no -fno-sanitize-recover (it always aborts on a race).
    set(KIMIA_SANITIZER_FLAGS -fsanitize=thread -fno-omit-frame-pointer)
    set(KIMIA_SANITIZER_LINK_FLAGS -fsanitize=thread)
  endif()
  add_compile_options(${KIMIA_SANITIZER_FLAGS})
  add_link_options(${KIMIA_SANITIZER_LINK_FLAGS})
  message(STATUS "KIMIA sanitizer: ${KIMIA_SANITIZE_NORMALIZED} (${KIMIA_SANITIZER_FLAGS})")
endif()

find_package(Threads REQUIRED)

# --- SDL2 (optional window backend) ---
set(KIMIA_HAS_SDL2 OFF)
set(KIMIA_SDL_TARGET "")
set(KIMIA_SDL_INCLUDE_DIRS "")
if(KIMIA_ENABLE_SDL2)
  find_package(SDL2 CONFIG QUIET)
  if(TARGET SDL2::SDL2-static)
    set(KIMIA_SDL_TARGET SDL2::SDL2-static)
    set(KIMIA_HAS_SDL2 ON)
  elseif(TARGET SDL2::SDL2)
    set(KIMIA_SDL_TARGET SDL2::SDL2)
    set(KIMIA_HAS_SDL2 ON)
  else()
    find_package(SDL2 MODULE QUIET)
    if(SDL2_FOUND)
      set(KIMIA_SDL_TARGET ${SDL2_LIBRARIES})
      set(KIMIA_SDL_INCLUDE_DIRS ${SDL2_INCLUDE_DIRS})
      set(KIMIA_HAS_SDL2 ON)
    endif()
  endif()
endif()
if(KIMIA_INSTALL_FHS AND NOT KIMIA_HAS_SDL2)
  # A .deb is a native Linux install: it goes in the menu and opens a window.
  # Without the window backend that program has no window at all, and the silent
  # version of that is worse than a stopped configure — so the staging tree
  # refuses to build instead of shipping a package whose menu entry does nothing.
  message(FATAL_ERROR
          "KIMIA_INSTALL_FHS (the .deb / system install) needs the SDL2 window backend. "
          "Install the development package (apt: libsdl2-dev, dnf: SDL2-devel) or point CMake at "
          "one with -DCMAKE_PREFIX_PATH=…; a browser-only build is fine for development, but it is "
          "not what a system package should install.")
endif()
if(KIMIA_HAS_SDL2)
  message(STATUS "SDL2 found: window backend enabled (native window, no browser needed)")
elseif(KIMIA_ENABLE_SDL2)
  message(STATUS "SDL2 not found: headless-only (WebViewer display)")
else()
  message(STATUS "SDL2 disabled by KIMIA_ENABLE_SDL2=OFF: headless-only (WebViewer display)")
endif()
if(WIN32 AND KIMIA_BUILD_PC AND NOT KIMIA_HAS_SDL2)
  message(FATAL_ERROR
      "KIMIA_BUILD_PC requires SDL2. Install the SDL2 development package or configure with -DKIMIA_BUILD_PC=OFF.")
endif()

add_library(kimia_core
    Engine/Core/src/Log.cpp
    Engine/Core/src/Profiler.cpp
    Engine/Core/src/Time.cpp
)
target_include_directories(kimia_core PUBLIC Engine/Core/include)
kimia_strict_warnings(kimia_core)

# Optional CPU worker system, kept separate so users of core alone do not
# acquire a worker-pool dependency. Construction is always explicit.
add_library(kimia_jobs STATIC Engine/Core/src/JobSystem.cpp)
target_include_directories(kimia_jobs PUBLIC Engine/Core/include)
target_link_libraries(kimia_jobs PUBLIC Threads::Threads)
kimia_strict_warnings(kimia_jobs)

# --- KNG: KIMIA Native Game (the package format, and the runtime that runs it) ---
# Two targets on purpose. `kimia_kng_format` is the container plus the loader and
# depends only on Core, because a device needs exactly that and nothing else:
# no KGL, no pipeline, no compiler. `kimia_kng_build` below adds the toolchain
# driver, and it is the half that pulls in KGL to validate a game manifest.
add_library(kimia_kng_format STATIC
    Engine/KNG/src/KngFormat.cpp
    Engine/KNG/src/KngRuntime.cpp
)
target_include_directories(kimia_kng_format PUBLIC Engine/KNG/include)
target_link_libraries(kimia_kng_format PUBLIC kimia_core)
kimia_strict_warnings(kimia_kng_format)

add_executable(kimia_kng_runtime Engine/KNG/src/KngRuntimeMain.cpp)
set_target_properties(kimia_kng_runtime PROPERTIES OUTPUT_NAME kimia_kng)
target_link_libraries(kimia_kng_runtime PRIVATE kimia_kng_format)
kimia_strict_warnings(kimia_kng_runtime)

# Portable runtime clock shared by the future PC game loop and the editor.
# Keeping it outside WorldEditor is the first step in separating engine state
# from the reference games.
add_library(kimia_runtime STATIC
    Engine/Runtime/src/RuntimeLoop.cpp
)
target_include_directories(kimia_runtime PUBLIC Engine/Runtime/include)
target_link_libraries(kimia_runtime PUBLIC kimia_core)
kimia_strict_warnings(kimia_runtime)

add_library(kimia_math INTERFACE)
target_include_directories(kimia_math INTERFACE Engine/Math/include Engine/Core/include)

add_library(kimia_scene STATIC
    Engine/Scene/src/Scene.cpp
    Engine/Scene/src/SceneIO.cpp
)
target_include_directories(kimia_scene PUBLIC Engine/Scene/include)
target_link_libraries(kimia_scene PUBLIC kimia_math)
kimia_strict_warnings(kimia_scene)

add_library(kimia_physics STATIC
    Engine/Physics/src/Physics.cpp
    Engine/Physics/src/TriangleCollision.cpp
    Engine/Physics/src/BoxCollision.cpp
    Engine/Physics/src/RigidContact.cpp
    Engine/Physics/src/MeshImpactStep.cpp
    Engine/Physics/src/MeshGroundSimulation.cpp
    Engine/Physics/src/MeshBallSimulation.cpp
    Engine/Physics/src/MeshBallGroundSimulation.cpp
    Engine/Physics/src/MeshMassProperties.cpp
)
target_include_directories(kimia_physics PUBLIC Engine/Physics/include)
target_link_libraries(kimia_physics PUBLIC kimia_core kimia_math)
kimia_strict_warnings(kimia_physics)

# --- Game profiles (the data that turns the engine into one game) ---
add_library(kimia_profile STATIC
    Engine/Profile/src/GameProfile.cpp
)
target_include_directories(kimia_profile PUBLIC Engine/Profile/include)
target_link_libraries(kimia_profile PUBLIC kimia_core)
kimia_strict_warnings(kimia_profile)

# --- Net (MQTT codec + client + broker, TCP, the match-room protocol) ---
# Headless and clock-driven so a whole room can be tested in-process; the
# only platform code is the socket shim in Tcp.cpp.
set(KIMIA_NET_SOURCES
    Engine/Net/src/Mqtt.cpp
    Engine/Net/src/Lobby.cpp
    Engine/Net/src/NetSession.cpp
)
# Browser WASM cannot open native TCP sockets. The WebGL runtime uses browser
# transports (WebRTC/WebSocket) through its JavaScript bridge; keep the
# portable room/session protocol but leave the POSIX/Winsock adapter out.
if(NOT EMSCRIPTEN)
    list(APPEND KIMIA_NET_SOURCES Engine/Net/src/Tcp.cpp)
endif()
add_library(kimia_net STATIC ${KIMIA_NET_SOURCES})
target_include_directories(kimia_net PUBLIC Engine/Net/include)
target_link_libraries(kimia_net PUBLIC kimia_core)
if(WIN32)
  target_link_libraries(kimia_net PUBLIC ws2_32)
endif()
kimia_strict_warnings(kimia_net)

# Native TCP utilities are not browser programs. WebGL builds use the
# browser transport bridge rather than compiling these socket-based tools.
if(NOT EMSCRIPTEN)
  # The broker as a program: the hotspot host's room server and the
  # developer's traffic monitor (Tools/src/kimia_broker.cpp).
  add_executable(kimia_broker Tools/src/kimia_broker.cpp)
  target_link_libraries(kimia_broker PRIVATE kimia_net Threads::Threads)
  kimia_strict_warnings(kimia_broker)

  # A room from the command line, to check a broker before friends sit down
  # (Tools/src/kimia_lobby.cpp).
  add_executable(kimia_lobby Tools/src/kimia_lobby.cpp)
  target_link_libraries(kimia_lobby PRIVATE kimia_net Threads::Threads)
  kimia_strict_warnings(kimia_lobby)
endif()

# Vendored FBX loader (single-file library, upstream code).
add_library(kimia_ufbx STATIC ThirdParty/ufbx/ufbx.c)
target_include_directories(kimia_ufbx SYSTEM PUBLIC ThirdParty/ufbx)
if(NOT KIMIA_SANITIZE_NORMALIZED STREQUAL "OFF")
  # ufbx ships a switch for exactly this (see the option list at the top of
  # ufbx.c): its fast DEFLATE inflate uses x86's wrapping shift on purpose,
  # which is undefined behaviour in C, and with UFBX_UBSAN defined it masks
  # the count instead. clang detects itself via
  # __has_feature(undefined_behavior_sanitizer); GCC defines NO macro for
  # -fsanitize=undefined, so under GCC the switch has to be passed by hand.
  # Without it every FBX-reading test dies on the first sanitizer run.
  target_compile_definitions(kimia_ufbx PRIVATE UFBX_UBSAN=1)
endif()

# Vendored OGG/Vorbis decoder (upstream C code; strict C++ warnings don't apply).
add_library(kimia_stb_vorbis STATIC ThirdParty/stb/stb_vorbis_impl.c)
target_include_directories(kimia_stb_vorbis SYSTEM PUBLIC ThirdParty/stb)
# Clang (Termux) flags an upstream pointer-overflow guard in stb_vorbis.c as
# tautological; that is vendored code, so keep our zero-warning gate honest
# without patching the library.
target_compile_options(kimia_stb_vorbis PRIVATE $<$<C_COMPILER_ID:Clang>:-Wno-tautological-compare>)

# Vendored image decoder (stb_image.h), implementation only — its own TU keeps
# the strict warning gate on our code instead of on 12k lines of vendored C.
add_library(kimia_stb_image STATIC ThirdParty/stb/stb_image_impl.c)
target_include_directories(kimia_stb_image SYSTEM PUBLIC ThirdParty/stb)

# Vendored audio decoders (dr_wav/dr_mp3/dr_flac), implementation only.
add_library(kimia_dr STATIC ThirdParty/dr/dr_impl.c)
target_include_directories(kimia_dr SYSTEM PUBLIC ThirdParty/dr)

# Vendored PNG/JPEG writer (stb_image_write.h), implementation only — see the
# header comment in the file. Its JPEG entropy coder shifts a set bit into the
# sign position deliberately (stb relies on two's complement), which UBSan
# reports as undefined behaviour. The relaxation is scoped to this vendored
# translation unit so it never covers our own image code.
add_library(kimia_stb_image_write STATIC ThirdParty/stb/stb_image_write_impl.c)
target_include_directories(kimia_stb_image_write SYSTEM PUBLIC ThirdParty/stb)
if(NOT MSVC AND NOT KIMIA_SANITIZE_NORMALIZED STREQUAL "OFF")
  # Late enough on the command line to override the directory-level
  # -fsanitize=... added above (target options come after directory options).
  target_compile_options(kimia_stb_image_write PRIVATE -fno-sanitize=shift-base,shift-exponent)
endif()


add_library(kimia_assets STATIC
    Engine/Graphics/src/Image.cpp
    Engine/Graphics/src/Denoise.cpp
    Engine/Graphics/src/Bc1.cpp
    Engine/Graphics/src/Bc7.cpp
    Engine/Graphics/src/Astc.cpp
    Engine/Graphics/src/Etc2.cpp
    Engine/Graphics/src/TextureUpload.cpp
    Engine/Graphics/src/ImagePipeline.cpp
    Engine/Graphics/src/ImageResize.cpp
    Engine/Graphics/src/QualityEnhance.cpp
    Engine/Graphics/src/TextureUpscale.cpp
    Engine/Graphics/src/FrameGeneration.cpp
    Engine/Graphics/src/EdgeSmooth.cpp
    Engine/Graphics/src/PlanarGridLod.cpp
    Engine/Graphics/src/MeshLod.cpp
    Engine/Graphics/src/Mesh.cpp
    Engine/Graphics/src/MeshDetail.cpp
    Engine/Graphics/src/Hair.cpp
    Engine/Graphics/src/BitmapFont.cpp
    Engine/Graphics/src/Skeleton.cpp
    Engine/Graphics/src/Animator.cpp
    Engine/Graphics/src/MotionMatching.cpp
    Engine/Assets/src/AssetPipeline.cpp
    Engine/Assets/src/CharacterFormats.cpp
    Engine/Assets/src/CharacterValidation.cpp
    Engine/Assets/src/TextureCook.cpp
    Engine/Assets/src/Audio.cpp
    Engine/Assets/src/AssetManager.cpp
)
target_include_directories(kimia_assets PUBLIC
    Engine/Graphics/include
    Engine/Assets/include
    Engine/Core/include
)
# SYSTEM: third-party headers are not ours to keep warning-clean, and with
# -Wsign-conversion on they would drown our own diagnostics in stb noise.
target_include_directories(kimia_assets SYSTEM PUBLIC
    ThirdParty/stb
    ThirdParty/dr
)
target_link_libraries(kimia_assets PUBLIC kimia_core kimia_jobs kimia_math kimia_ufbx kimia_stb_vorbis
                                             kimia_stb_image kimia_stb_image_write kimia_dr)
kimia_strict_warnings(kimia_assets)

if(KIMIA_BUILD_TESTS)
add_executable(kimia_tests
    Tests/src/main.cpp
    Tests/src/CoreTests.cpp
    Tests/src/JobSystemTests.cpp
    Tests/src/MathTests.cpp
    Tests/src/GraphicsTests.cpp
    Tests/src/AssetsTests.cpp
    Tests/src/SceneTests.cpp
    Tests/src/SceneFileTests.cpp
    Tests/src/ComponentTests.cpp
    Tests/src/PhysicsTests.cpp
    Tests/src/WebTests.cpp
    Tests/src/KwgTests.cpp
    Tests/src/RendererTests.cpp
    Tests/src/CineTests.cpp
    Tests/src/Bc1Tests.cpp
    Tests/src/Bc7Tests.cpp
    Tests/src/AstcTests.cpp
    Tests/src/Etc2Tests.cpp
    Tests/src/TextureUploadTests.cpp
    Tests/src/ImagePipelineTests.cpp
    Tests/src/TextureCookTests.cpp
    Tests/src/ImageResizeTests.cpp
    Tests/src/PlanarGridLodTests.cpp
    Tests/src/MeshLodTests.cpp
    Tests/src/AssistantTests.cpp
    Tests/src/QualityEnhanceTests.cpp
    Tests/src/TextureUpscaleTests.cpp
    Tests/src/FrameGenTests.cpp
    Tests/src/FrameInterpolationTests.cpp
    Tests/src/CharacterFormatTests.cpp
    Tests/src/CharacterValidationTests.cpp
    Tests/src/DenoiseTests.cpp
    Tests/src/MeshDetailTests.cpp
    Tests/src/MeshProcessingTests.cpp
    Tests/src/SkinnedMeshTests.cpp
    Tests/src/HairTests.cpp
    Tests/src/MeshLodSelectionTests.cpp
    Tests/src/EdgeSmoothTests.cpp
    Tests/src/SoftwareQualityTests.cpp
    Tests/src/AdaptiveSoftwareQualityTests.cpp
    Tests/src/SoftwareCullingTests.cpp
    Tests/src/VisibilityTests.cpp
    Tests/src/GolfTests.cpp
    Tests/src/WorldBuilderTests.cpp
    Tests/src/WorldPlayerTests.cpp
    Tests/src/WorldGolfTests.cpp
    Tests/src/WorldMatchTests.cpp
    Tests/src/WorldPresentationTests.cpp
    Tests/src/WorldAiTests.cpp
    Tests/src/FootballOutcomeTests.cpp
    Tests/src/NeuralPolicyTests.cpp
    Tests/src/WorldArenaTests.cpp
    Tests/src/LootTests.cpp
    Tests/src/ArmorTests.cpp
    Tests/src/WorldEntityTests.cpp
    Tests/src/WorldModelTests.cpp
    Tests/src/RaytracerTests.cpp
    Tests/src/SkeletonTests.cpp
    Tests/src/MotionMatchingTests.cpp
    Tests/src/StudioTests.cpp
    Tests/src/AssetManagerTests.cpp
    Tests/src/ViewTests.cpp
    Tests/src/LogicTests.cpp
    Tests/src/PickingTests.cpp
    Tests/src/HudTests.cpp
    Tests/src/ParticleTests.cpp
    Tests/src/InputTests.cpp
    Tests/src/AudioOutTests.cpp
    Tests/src/D3D11FrameConstantsTests.cpp
    Tests/src/ProfileTests.cpp
    Tests/src/RuntimeTests.cpp
    Tests/src/AndroidConfigTests.cpp
    Tests/src/MqttTests.cpp
    Tests/src/LobbyTests.cpp
    Tests/src/WorldLobbyTests.cpp
    Tests/src/NetSessionTests.cpp
    Tests/src/NetMatchTests.cpp
    Tests/src/KoocheTests.cpp
    Tests/src/StreetMenuTests.cpp
    Tests/src/KngTests.cpp
    Tests/src/WorldSquadTests.cpp
)
target_include_directories(kimia_tests PRIVATE Tests/include Engine/Core/include Engine/KNG/include)
target_link_libraries(kimia_tests PRIVATE kimia_kng_build kimia_kgl kimia_core kimia_jobs kimia_math kimia_assets kimia_scene kimia_physics kimia_profile kimia_app kimia_golf kimia_world kimia_raytracer kimia_view kimia_net kimia_assistant)
kimia_strict_warnings(kimia_tests)
target_compile_definitions(kimia_tests PRIVATE
    KIMIA_CMAKE_VERSION="${PROJECT_VERSION}"
    KIMIA_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    KIMIA_ASSET_DIR="${KIMIA_TEST_ASSET_DIR}"
    KIMIA_PROFILE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Profiles"
    KIMIA_TEST_TMP="${KIMIA_TEST_SCRATCH_DIR}"
)

endif()

# --- Assistant (tiny code-aware language model, inference-only) ---
add_library(kimia_assistant STATIC
    Engine/Assistant/src/Assistant.cpp
)
target_include_directories(kimia_assistant PUBLIC Engine/Assistant/include)
kimia_strict_warnings(kimia_assistant)

# --- Raytracer (offline path tracer render preview) ---
add_library(kimia_raytracer STATIC
    Engine/Raytracer/src/Raytracer.cpp
)
target_include_directories(kimia_raytracer PUBLIC Engine/Raytracer/include)
target_link_libraries(kimia_raytracer PUBLIC kimia_world kimia_math)
kimia_strict_warnings(kimia_raytracer)

# Tiny generator that writes the test assets (tone.wav, 2x3.png, 2x2.jpg,
# cube.obj, quad.obj) into KIMIA_TEST_ASSET_DIR. A PC release does not build or run
# test-asset tooling unless the aggregate tests were explicitly enabled.
if(KIMIA_BUILD_TESTS)
  add_executable(kimia_asset_gen Tools/src/asset_gen.cpp)
  target_link_libraries(kimia_asset_gen PRIVATE kimia_assets)
  kimia_strict_warnings(kimia_asset_gen)
  add_custom_target(kimia_generate_assets ALL
      COMMAND ${CMAKE_COMMAND} -E env
          KIMIA_ASSET_DIR="${KIMIA_TEST_ASSET_DIR}"
          $<TARGET_FILE:kimia_asset_gen>
      DEPENDS kimia_asset_gen
  )
  add_dependencies(kimia_tests kimia_generate_assets)
endif()

if(KIMIA_BUILD_TOOLS)
  # Physics benchmark: the numbers phase 4 is judged by (ms per step and pair
  # tests at 10/100/1000 bodies). No assertion on wall-clock time, so a slow CI
  # machine can never fail the build over it — the tests pin the properties.
  add_executable(kimia_bench_physics Tools/src/kimia_bench_physics.cpp)
  target_link_libraries(kimia_bench_physics PRIVATE kimia_physics)
  kimia_strict_warnings(kimia_bench_physics)

  # Frame-cost benchmark: the ms split of one frame (pose/build, rasterise,
  # encode) and, when a GL context comes up at all, the same frame through the
  # GPU path — the table that answers "is hardware GL worth it on this machine".
  add_executable(kimia_bench_frame Tools/src/kimia_bench_frame.cpp)
  target_link_libraries(kimia_bench_frame PRIVATE kimia_view kimia_world kimia_renderer)
  # The bench times Renderer::textureFor's signature pass, so it needs the
  # renderer's private header. Measurement only: no engine target sees this.
  target_include_directories(kimia_bench_frame PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Engine/Renderer/src)
  kimia_strict_warnings(kimia_bench_frame)

  # Phase 45: the animation-path benchmark (parse/bind/pose/skin timings plus
  # delivered quality numbers) used for before/after comparisons.
  add_executable(kimia_bench_anim Tools/src/kimia_bench_anim.cpp)
  target_link_libraries(kimia_bench_anim PRIVATE kimia_world kimia_assets)
  kimia_strict_warnings(kimia_bench_anim)

  add_executable(kimia_train_football Tools/src/kimia_train_football.cpp)
  target_link_libraries(kimia_train_football PRIVATE kimia_world)
  kimia_strict_warnings(kimia_train_football)

  add_executable(kimia_assets_cli Tools/src/kimia_assets.cpp)
  target_link_libraries(kimia_assets_cli PRIVATE kimia_assets)
  kimia_strict_warnings(kimia_assets_cli)

  add_executable(kimia_raytrace_cli Tools/src/kimia_raytrace.cpp)
  set_target_properties(kimia_raytrace_cli PROPERTIES OUTPUT_NAME kimia_raytrace)
  target_link_libraries(kimia_raytrace_cli PRIVATE kimia_raytracer kimia_world kimia_view)
  kimia_strict_warnings(kimia_raytrace_cli)
endif()

# --- Renderer (D3D11 PC backend + GL/EGL + software fallback) ---
add_library(kimia_renderer STATIC
    Engine/Renderer/src/GLFunctions.cpp
    Engine/Renderer/src/EGL.cpp
    Engine/Renderer/src/Shader.cpp
    Engine/Renderer/src/GpuMesh.cpp
    Engine/Renderer/src/Shaders.cpp
    Engine/Renderer/src/Renderer.cpp
    Engine/Renderer/src/SoftwareRenderer.cpp
    Engine/Renderer/src/SoftwareQuality.cpp
    Engine/Renderer/src/AdaptiveSoftwareQuality.cpp
    Engine/Renderer/src/FrameInterpolation.cpp
    Engine/Renderer/src/MeshLodSelection.cpp
    Engine/Renderer/src/SoftwareCulling.cpp
    Engine/Renderer/src/Visibility.cpp
    Engine/Renderer/src/D3D11Renderer.cpp
)
target_include_directories(kimia_renderer PUBLIC Engine/Renderer/include)
# dlopen/dlsym for the runtime GL loader (libdl on Android/bionic and old glibc).
target_link_libraries(kimia_renderer PUBLIC kimia_assets kimia_math kimia_jobs ${CMAKE_DL_LIBS})
if(WIN32 AND KIMIA_ENABLE_D3D11)
  target_link_libraries(kimia_renderer PUBLIC d3d11 dxgi d3dcompiler)
  target_compile_definitions(kimia_renderer PUBLIC KIMIA_HAS_D3D11=1)
endif()
if(KIMIA_RENDER_BACKEND_NORMALIZED STREQUAL "D3D11")
  target_compile_definitions(kimia_renderer PUBLIC KIMIA_PRIMARY_RENDERER_D3D11=1)
elseif(KIMIA_RENDER_BACKEND_NORMALIZED STREQUAL "OPENGL")
  target_compile_definitions(kimia_renderer PUBLIC KIMIA_PRIMARY_RENDERER_OPENGL=1)
elseif(KIMIA_RENDER_BACKEND_NORMALIZED STREQUAL "SOFTWARE")
  target_compile_definitions(kimia_renderer PUBLIC KIMIA_PRIMARY_RENDERER_SOFTWARE=1)
else()
  target_compile_definitions(kimia_renderer PUBLIC KIMIA_PRIMARY_RENDERER_AUTO=1)
endif()
kimia_strict_warnings(kimia_renderer)

if(WIN32 AND KIMIA_BUILD_PC AND KIMIA_ENABLE_D3D11)
  add_executable(kimia_pc_d3d11_smoke Examples/PCD3D11Smoke.cpp)
  target_link_libraries(kimia_pc_d3d11_smoke PRIVATE kimia_renderer kimia_assets)
  kimia_strict_warnings(kimia_pc_d3d11_smoke)
endif()

# --- Platform (input + optional SDL2 window) ---
add_library(kimia_platform STATIC
    Engine/Platform/src/InputState.cpp
    Engine/Platform/src/Window.cpp
    Engine/Platform/src/AudioOut.cpp
)
target_include_directories(kimia_platform PUBLIC Engine/Platform/include)
target_link_libraries(kimia_platform PUBLIC kimia_assets kimia_math)
if(KIMIA_HAS_SDL2)
  target_sources(kimia_platform PRIVATE Engine/Platform/src/SDLWindow.cpp)
  target_include_directories(kimia_platform PRIVATE ${KIMIA_SDL_INCLUDE_DIRS})
  target_link_libraries(kimia_platform PUBLIC ${KIMIA_SDL_TARGET})
  target_compile_definitions(kimia_platform PUBLIC KIMIA_HAS_SDL2=1)
endif()
kimia_strict_warnings(kimia_platform)

# --- App (WebViewer + engine bootstrap) ---
# Embed the browser music controller so native builds need no loose JS file.
set(KIMIA_MUSIC_JS ${CMAKE_CURRENT_SOURCE_DIR}/Engine/App/web/music-controller.js)
set(KIMIA_MUSIC_JS_CPP ${CMAKE_BINARY_DIR}/generated/MusicControllerData.cpp)
add_custom_command(
    OUTPUT ${KIMIA_MUSIC_JS_CPP}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/generated
    COMMAND ${CMAKE_COMMAND} -DINPUT=${KIMIA_MUSIC_JS} -DOUTPUT=${KIMIA_MUSIC_JS_CPP}
            -DSYMBOL=MusicController -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedFile.cmake
    DEPENDS ${KIMIA_MUSIC_JS} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedFile.cmake
    VERBATIM)
add_library(kimia_app STATIC
    ${KIMIA_MUSIC_JS_CPP}
    Engine/App/src/WebViewer.cpp
    Engine/App/src/Engine.cpp
)
target_include_directories(kimia_app PUBLIC Engine/App/include)
target_link_libraries(kimia_app PUBLIC kimia_platform kimia_renderer kimia_runtime Threads::Threads)
if(WIN32)
  target_link_libraries(kimia_app PUBLIC ws2_32)
endif()
kimia_strict_warnings(kimia_app)

# --- Examples ---
add_executable(kimia_hello Examples/HelloWindow.cpp)
target_link_libraries(kimia_hello PRIVATE kimia_app)
kimia_strict_warnings(kimia_hello)

add_executable(kimia_first3d Examples/First3DScene.cpp)
target_link_libraries(kimia_first3d PRIVATE kimia_app)
kimia_strict_warnings(kimia_first3d)

add_executable(kimia_remote Examples/RemoteView.cpp)
target_link_libraries(kimia_remote PRIVATE kimia_app)
kimia_strict_warnings(kimia_remote)

# --- World (option-driven editor + SceneIO-v1-compatible world files) ---
# The Workbench editor page is a real HTML file (Engine/World/web/editor.html)
# that the build turns into a byte array the binary carries, so the editor is
# edited as markup yet still ships inside one executable. Pure CMake, so every
# platform build (Termux, Gradle, Emscripten, PS4) regenerates it the same way.
set(KIMIA_EDITOR_HTML ${CMAKE_CURRENT_SOURCE_DIR}/Engine/World/web/editor.html)
set(KIMIA_EDITOR_HTML_CPP ${CMAKE_BINARY_DIR}/generated/EditorPageData.cpp)
add_custom_command(
    OUTPUT ${KIMIA_EDITOR_HTML_CPP}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/generated
    COMMAND ${CMAKE_COMMAND} -DINPUT=${KIMIA_EDITOR_HTML} -DOUTPUT=${KIMIA_EDITOR_HTML_CPP}
            -DSYMBOL=EditorHtml -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedFile.cmake
    DEPENDS ${KIMIA_EDITOR_HTML} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedFile.cmake
    COMMENT "Embedding Engine/World/web/editor.html"
    VERBATIM)

set(KIMIA_ARCH_HTML ${CMAKE_CURRENT_SOURCE_DIR}/Engine/World/web/architecture.html)
set(KIMIA_ARCH_HTML_CPP ${CMAKE_BINARY_DIR}/generated/ArchitecturePageData.cpp)
add_custom_command(
    OUTPUT ${KIMIA_ARCH_HTML_CPP}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/generated
    COMMAND ${CMAKE_COMMAND} -DINPUT=${KIMIA_ARCH_HTML} -DOUTPUT=${KIMIA_ARCH_HTML_CPP}
            -DSYMBOL=ArchitectureHtml -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedFile.cmake
    DEPENDS ${KIMIA_ARCH_HTML} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedFile.cmake
    COMMENT "Embedding KIMIA architecture sandbox"
    VERBATIM)

add_library(kimia_world STATIC
    ${KIMIA_EDITOR_HTML_CPP}
    ${KIMIA_ARCH_HTML_CPP}
    Engine/World/src/World.cpp
    Engine/World/src/AgentWalker.cpp
    Engine/World/src/Architecture.cpp
    Engine/World/src/ArchitectureLevels.cpp
    Engine/World/src/SceneHistory.cpp
    Engine/World/src/SceneMeshBody.cpp
    Engine/World/src/Ai.cpp
    Engine/World/src/FootContact.cpp
    Engine/World/src/NeuralPolicy.cpp
    Engine/World/src/Rules.cpp
    Engine/World/src/Camera.cpp
    Engine/World/src/Dialogue.cpp
    Engine/World/src/Arena.cpp
    Engine/World/src/SafeZone.cpp
    Engine/World/src/Loot.cpp
    Engine/World/src/Armor.cpp
    Engine/World/src/Animation.cpp
    Engine/World/src/WorldBuilder.cpp
    Engine/World/src/Studio.cpp
    Engine/World/src/Logic.cpp
    Engine/World/src/Picking.cpp
    Engine/World/src/Library.cpp
    Engine/World/src/Hud.cpp
    Engine/World/src/Particles.cpp
    Engine/World/src/AssetScan.cpp
    Engine/World/src/Input.cpp
    Engine/World/src/WorldIO.cpp
)
target_include_directories(kimia_world PUBLIC Engine/World/include)
target_link_libraries(kimia_world PUBLIC kimia_profile kimia_scene kimia_physics kimia_assets kimia_net)
kimia_strict_warnings(kimia_world)

# --- KGL and KTests (native language frontend and suite runner) -----------
# KGL parses project manifests; KTests executes suites written in KGL syntax.
# Both reuse the engine's WorldIO model; Python is not part of KGL itself.
if(KIMIA_BUILD_TOOLS OR KIMIA_BUILD_TESTS)
  add_library(kimia_kgl STATIC
      Engine/KGL/src/KGL.cpp
      Engine/KGL/src/KGLTest.cpp
      Engine/KGL/src/KwgBundle.cpp)
  target_include_directories(kimia_kgl PUBLIC Engine/KGL/include)
  target_link_libraries(kimia_kgl PUBLIC kimia_world)
  kimia_strict_warnings(kimia_kgl)

  add_executable(kimia_kgl_tool Tools/src/kimia_kgl.cpp)
  set_target_properties(kimia_kgl_tool PROPERTIES OUTPUT_NAME kimia_kgl)
  target_link_libraries(kimia_kgl_tool PRIVATE kimia_kgl)
  kimia_strict_warnings(kimia_kgl_tool)

  # KWG is KGL's web profile: the same manifest, plus the module/ABI checks that
  # turn a wasm build into one page a phone can open. No toolchain is invoked
  # here, which is what lets the suite run this without Emscripten installed.
  add_executable(kimia_kwg_tool Tools/src/kimia_kwg.cpp)
  set_target_properties(kimia_kwg_tool PROPERTIES OUTPUT_NAME kimia_kwg)
  target_link_libraries(kimia_kwg_tool PRIVATE kimia_kgl)
  kimia_strict_warnings(kimia_kwg_tool)

  # KNG's pipeline: the recipe reader, the language frontends and the toolchain
  # driver. It sits above KGL (to validate a game manifest with KGL's own
  # reader) and above kimia_kng_format (to write the container), which is the
  # whole dependency story: the format never learns what a compiler is.
  add_library(kimia_kng_build STATIC
      Engine/KNG/src/KngRecipe.cpp
      Engine/KNG/src/KngPipeline.cpp
  )
  target_include_directories(kimia_kng_build PUBLIC Engine/KNG/include)
  target_link_libraries(kimia_kng_build PUBLIC kimia_kng_format kimia_kgl)
  kimia_strict_warnings(kimia_kng_build)

  # `kimia build --format kng --target windows-x64` — the front door. All the
  # behaviour is in the library above, so `kimia` and the tests cannot drift.
  add_executable(kimia_cli Tools/src/kimia.cpp)
  set_target_properties(kimia_cli PROPERTIES OUTPUT_NAME kimia)
  target_link_libraries(kimia_cli PRIVATE kimia_kng_build)
  kimia_strict_warnings(kimia_cli)

  add_executable(kimia_ktests_tool Tools/src/kimia_ktests.cpp)
  set_target_properties(kimia_ktests_tool PROPERTIES OUTPUT_NAME KTests)
  target_link_libraries(kimia_ktests_tool PRIVATE kimia_kgl)
  kimia_strict_warnings(kimia_ktests_tool)
endif()

# --- View (frame assembly: scene building, camera, input routing, events) ---
# The pieces the frame loop used to do inline. Keeping them in the engine
# instead of in an example means the desktop app, the Android glue and the
# tests all build a frame the same way, and that a frame can be built without
# a window, a GL context or the software rasteriser.
add_library(kimia_view STATIC
    Engine/View/src/RenderSceneBuilder.cpp
    Engine/View/src/CameraController.cpp
    Engine/View/src/InputRouter.cpp
    Engine/View/src/GameplayEvents.cpp
)
target_include_directories(kimia_view PUBLIC Engine/View/include)
target_link_libraries(kimia_view PUBLIC kimia_world kimia_renderer kimia_platform)
kimia_strict_warnings(kimia_view)

add_executable(kimia_world_app Examples/WorldEditorApp.cpp)
set_target_properties(kimia_world_app PROPERTIES OUTPUT_NAME kimia_world)
target_link_libraries(kimia_world_app PRIVATE kimia_app kimia_world kimia_view)
kimia_strict_warnings(kimia_world_app)

# --- Android (JNI shared library for the APK) --------------------------------
# The Gradle app in Android/ points its externalNativeBuild at this CMakeLists
# and builds only kimia_jni. The library boots the engine in-process and
# renders natively: an ANativeWindow from the Activity's SurfaceView is wrapped
# in an EGL window surface and drawn with GLES3 (Cook-Torrance PBR, shadows,
# fog, filmic tone map), with the software rasteriser as the on-device
# fallback. There is no WebView and no HTTP server. jni_glue.cpp is fully
# self-contained (game boot, touch, HUD, on-screen controls, settings flags),
# so the desktop WorldEditorApp server is NOT part of the APK. Built only when
# Gradle sets KIMIA_BUILD_ANDROID_JNI=ON.
if(KIMIA_BUILD_ANDROID_JNI)
  add_library(kimia_jni SHARED
      Android/app/src/main/cpp/jni_glue.cpp
  )
  # The soname is part of the Java contract: NativeEngine.java calls
  # System.loadLibrary("kimia_engine"), so the file on the device has to be
  # libkimia_engine.so whatever the CMake target is called. AndroidConfigTests
  # pins this pair from both sides on every platform, because a mismatch here
  # is an UnsatisfiedLinkError at launch that no compiling CI job can see.
  set_target_properties(kimia_jni PROPERTIES OUTPUT_NAME "kimia_engine")
  # liblog (__android_log_print) and libandroid (ANativeWindow_*). Both are
  # system libraries on every Android device; EGL/GLES stay dlopen'd at
  # runtime so there is no build-time GPU dependency.
  target_link_libraries(kimia_jni PRIVATE kimia_app kimia_world log android)
  target_compile_options(kimia_jni PRIVATE ${KIMIA_STRICT_WARNINGS})
endif()

# --- Embedded assets (self-contained single-file exe/apk) -------------------
# Off by default. When on, Tools/make_embedded_assets.py packs Profiles/,
# Worlds/ and Branding/ into a generated C++ source; the app unpacks them at
# runtime. Only the self-contained builds (Windows exe CI, Android APK) enable
# this, so the Termux/native headless builds stay exactly as before.
if(KIMIA_EMBED_ASSETS)
  find_package(Python3 COMPONENTS Interpreter REQUIRED)
  set(KIMIA_EMBED_OUT ${CMAKE_BINARY_DIR}/generated/EmbeddedAssetsData.cpp)
  add_custom_command(
      OUTPUT ${KIMIA_EMBED_OUT}
      COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/generated
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/Tools/make_embedded_assets.py
              ${KIMIA_EMBED_OUT}
              ${CMAKE_CURRENT_SOURCE_DIR}/Profiles=profiles
              ${CMAKE_CURRENT_SOURCE_DIR}/Worlds=worlds
              ${CMAKE_CURRENT_SOURCE_DIR}/Branding=Branding
      DEPENDS Tools/make_embedded_assets.py
      VERBATIM)
  add_library(kimia_embedded STATIC
      Engine/App/src/EmbeddedAssets.cpp
      ${KIMIA_EMBED_OUT})
  target_include_directories(kimia_embedded PUBLIC Engine/App/include)
  target_compile_definitions(kimia_embedded PUBLIC KIMIA_EMBEDDED_ASSETS=1)
  kimia_strict_warnings(kimia_embedded)
  target_link_libraries(kimia_world_app PRIVATE kimia_embedded)
  if(KIMIA_BUILD_ANDROID_JNI)
    target_link_libraries(kimia_jni PRIVATE kimia_embedded)
  endif()
endif()

# The game profile files ship next to the binaries (kimia_world looks in
# ./profiles by default, --profiles DIR overrides).
add_custom_command(TARGET kimia_world_app POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_CURRENT_SOURCE_DIR}/Profiles $<TARGET_FILE_DIR:kimia_world_app>/profiles
)

# --- Golf (reference game logic + the kimia_golf example) ---
add_library(kimia_golf STATIC
    Engine/Golf/src/Golf.cpp
)
target_include_directories(kimia_golf PUBLIC Engine/Golf/include)
target_link_libraries(kimia_golf PUBLIC kimia_scene kimia_physics)
kimia_strict_warnings(kimia_golf)

add_executable(kimia_golf_app Examples/GolfGame.cpp)
set_target_properties(kimia_golf_app PROPERTIES OUTPUT_NAME kimia_golf)
target_link_libraries(kimia_golf_app PRIVATE kimia_app kimia_golf)
kimia_strict_warnings(kimia_golf_app)

# --- Web (WebGL2 + WebAssembly via Emscripten) ---------------------------
# Real client-side graphics/physics: the engine compiles to WASM and draws
# with the GL renderer onto a WebGL2 canvas. Built with
#   cmake --preset webgl-release && cmake --build --preset webgl-release
# (requires an activated Emscripten SDK; see Documentation/WebGL.md).
if(EMSCRIPTEN)
  add_executable(kimia_webgl Examples/WebGLApp.cpp)
  set_target_properties(kimia_webgl PROPERTIES OUTPUT_NAME kimia_webgl SUFFIX ".html")
  target_link_libraries(kimia_webgl PRIVATE kimia_world kimia_view kimia_runtime kimia_renderer kimia_math)
  kimia_strict_warnings(kimia_webgl)
  # The world and its selected textures are regular Emscripten virtual-filesystem
  # assets so the browser build paints the court, sidewalks, and match ball.
  # Keep each repeated --preload-file paired with its argument: CMake de-dups
  # plain duplicate link options unless they are grouped with SHELL:.
  target_link_options(kimia_webgl PRIVATE
    "SHELL:--preload-file ${CMAKE_CURRENT_SOURCE_DIR}/Worlds/kooche_abuzar.kimia@/worlds/kooche_abuzar.kimia"
    # Map the phone-sized variants to the original paths expected by the world.
    # Never package both full-resolution originals and mobile copies.
    "SHELL:--preload-file ${CMAKE_CURRENT_SOURCE_DIR}/assets/ifs/mobile/abuzar_asphalt_albedo.png@/assets/ifs/abuzar_asphalt_albedo.png"
    "SHELL:--preload-file ${CMAKE_CURRENT_SOURCE_DIR}/assets/ifs/mobile/abuzar_sidewalk_albedo.png@/assets/ifs/abuzar_sidewalk_albedo.png"
    "SHELL:--preload-file ${CMAKE_CURRENT_SOURCE_DIR}/assets/ifs/mobile/football_ball_albedo_equirectangular.png@/assets/ifs/football_ball_albedo_equirectangular.png"
    -sFORCE_FILESYSTEM=1
    -sUSE_WEBGL2=1
    -sFULL_ES3=1
    -sMAX_WEBGL_VERSION=2
    -sALLOW_MEMORY_GROWTH=1
    "-sEXPORTED_FUNCTIONS=[\"_main\",\"_malloc\",\"_free\"]"
    -sEXIT_RUNTIME=0
    -sINITIAL_MEMORY=67108864
    --shell-file ${CMAKE_CURRENT_SOURCE_DIR}/Web/webgl-shell.html)
  set_property(TARGET kimia_webgl APPEND PROPERTY LINK_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/assets/ifs/mobile/abuzar_asphalt_albedo.png
    ${CMAKE_CURRENT_SOURCE_DIR}/assets/ifs/mobile/abuzar_sidewalk_albedo.png
    ${CMAKE_CURRENT_SOURCE_DIR}/assets/ifs/mobile/football_ball_albedo_equirectangular.png
    ${CMAKE_CURRENT_SOURCE_DIR}/Web/webgl-shell.html
    ${CMAKE_CURRENT_SOURCE_DIR}/Web/webrtc-peer.js
    ${CMAKE_CURRENT_SOURCE_DIR}/Web/touch-stick.js
    ${CMAKE_CURRENT_SOURCE_DIR}/Web/game-audio.js
    ${CMAKE_CURRENT_SOURCE_DIR}/Web/vendor/qrcode-generator.js)
  add_custom_command(TARGET kimia_webgl POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      ${CMAKE_CURRENT_SOURCE_DIR}/Web/webrtc-peer.js
      $<TARGET_FILE_DIR:kimia_webgl>/webrtc-peer.js
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      ${CMAKE_CURRENT_SOURCE_DIR}/Web/game-audio.js
      $<TARGET_FILE_DIR:kimia_webgl>/game-audio.js
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      ${CMAKE_CURRENT_SOURCE_DIR}/Web/touch-stick.js
      $<TARGET_FILE_DIR:kimia_webgl>/touch-stick.js
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      ${CMAKE_CURRENT_SOURCE_DIR}/Web/vendor/qrcode-generator.js
      $<TARGET_FILE_DIR:kimia_webgl>/qrcode-generator.js
    VERBATIM)

  # A second, deliberately small vertical slice is useful on phones and for
  # fast iteration: the Street Iran scene uses low-poly OBJ props, one tiny
  # skinned character and only the animation clips wired by the world file.
  # It ships as a separate page so users do not download the 666-entity city
  # or the 10+ MB Kooche textures just to try the lightweight demo.
  add_executable(kimia_webgl_light_demo Examples/WebGLApp.cpp)
  set_target_properties(kimia_webgl_light_demo PROPERTIES
    OUTPUT_NAME kimia_street_demo SUFFIX ".html")
  target_compile_definitions(kimia_webgl_light_demo PRIVATE KIMIA_STREET_LIGHT_DEMO=1)
  target_link_libraries(kimia_webgl_light_demo PRIVATE
    kimia_world kimia_view kimia_runtime kimia_renderer kimia_math)
  kimia_strict_warnings(kimia_webgl_light_demo)
  target_link_options(kimia_webgl_light_demo PRIVATE
    "SHELL:--preload-file ${CMAKE_CURRENT_SOURCE_DIR}/Worlds/street_iran.kimia@/worlds/street_iran.kimia"
    "SHELL:--preload-file ${CMAKE_CURRENT_SOURCE_DIR}/assets/street@/assets/street"
    "SHELL:--preload-file ${CMAKE_CURRENT_SOURCE_DIR}/assets/characters/kid_simple.fbx@/assets/characters/kid_simple.fbx"
    "SHELL:--preload-file ${CMAKE_CURRENT_SOURCE_DIR}/assets/animations@/assets/animations"
    -sFORCE_FILESYSTEM=1
    -sUSE_WEBGL2=1
    -sFULL_ES3=1
    -sMAX_WEBGL_VERSION=2
    -sALLOW_MEMORY_GROWTH=1
    "-sEXPORTED_FUNCTIONS=[\"_main\",\"_malloc\",\"_free\"]"
    -sEXIT_RUNTIME=0
    -sINITIAL_MEMORY=67108864
    --shell-file ${CMAKE_CURRENT_SOURCE_DIR}/Web/webgl-shell.html)
  set_property(TARGET kimia_webgl_light_demo APPEND PROPERTY LINK_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/Web/webgl-shell.html
    ${CMAKE_CURRENT_SOURCE_DIR}/Web/webrtc-peer.js
    ${CMAKE_CURRENT_SOURCE_DIR}/Web/touch-stick.js
    ${CMAKE_CURRENT_SOURCE_DIR}/Web/game-audio.js
    ${CMAKE_CURRENT_SOURCE_DIR}/Web/vendor/qrcode-generator.js)
  add_custom_command(TARGET kimia_webgl_light_demo POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      ${CMAKE_CURRENT_SOURCE_DIR}/Web/webrtc-peer.js
      $<TARGET_FILE_DIR:kimia_webgl_light_demo>/webrtc-peer.js
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      ${CMAKE_CURRENT_SOURCE_DIR}/Web/game-audio.js
      $<TARGET_FILE_DIR:kimia_webgl_light_demo>/game-audio.js
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      ${CMAKE_CURRENT_SOURCE_DIR}/Web/touch-stick.js
      $<TARGET_FILE_DIR:kimia_webgl_light_demo>/touch-stick.js
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      ${CMAKE_CURRENT_SOURCE_DIR}/Web/vendor/qrcode-generator.js
      $<TARGET_FILE_DIR:kimia_webgl_light_demo>/qrcode-generator.js
    VERBATIM)
endif()

if(KIMIA_BUILD_TESTS)
  find_package(Python3 COMPONENTS Interpreter QUIET)
  find_program(KIMIA_NODE_EXECUTABLE NAMES node nodejs)
  set(KIMIA_KTESTS_SUITE_ARGS
      run ${CMAKE_CURRENT_SOURCE_DIR}/Tests/engine.kgltest
      --root ${CMAKE_CURRENT_SOURCE_DIR}
      --build-dir ${CMAKE_BINARY_DIR})
  if(Python3_Interpreter_FOUND)
    list(APPEND KIMIA_KTESTS_SUITE_ARGS --python ${Python3_EXECUTABLE})
  endif()
  if(KIMIA_NODE_EXECUTABLE)
    list(APPEND KIMIA_KTESTS_SUITE_ARGS --node ${KIMIA_NODE_EXECUTABLE})
  endif()

  # KTests reads the KGL-declared suite and replaces CTest in this project.
  add_custom_target(check
      COMMAND $<TARGET_FILE:kimia_ktests_tool> ${KIMIA_KTESTS_SUITE_ARGS}
      DEPENDS kimia_tests kimia_ktests_tool kimia_first3d kimia_world_app
      WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
      USES_TERMINAL
      COMMENT "KIMIA: running the KTests suite")
  if(KIMIA_BUILD_TOOLS)
    add_dependencies(check kimia_bench_frame kimia_train_football)
  endif()
endif()

# CMake 3.31+ normalizes install() destinations, and a layout variable can
# spell "profiles" as "./profiles" — the same directory, a different string. The
# policy is set rather than dodged, so normalization follows CMake's own rule
# and not a path tuned by hand; older CMake (Termux's 3.22, the NDK's) simply
# has no such policy and keeps working.
if(POLICY CMP0177)
  cmake_policy(SET CMP0177 NEW)
endif()

# Release staging. The PowerShell PC packager uses this install graph so the
# executable/profile layout is identical to the layout tested in development.
#
# `KIMIA_INSTALL_FHS` is the packaging switch, OFF by default. With it off every
# file stays beside the executable, which is what the two packagers, the headless
# run and the tests already expect; with it on, the same files go where a system
# package puts them (`/usr/bin`, `/usr/share/kimia`) — the only honest way to
# build a `.deb`. Choosing a layout moves nothing that works today.
option(KIMIA_INSTALL_FHS "Install under bin/ and share/ instead of beside the executable (for packaging)" OFF)
include(GNUInstallDirs)
set(KIMIA_PACKAGE_NAME "kimia")
if(KIMIA_INSTALL_FHS)
  set(KIMIA_INSTALL_BINDIR "${CMAKE_INSTALL_BINDIR}")
  set(KIMIA_INSTALL_DATADIR "${CMAKE_INSTALL_DATADIR}/${KIMIA_PACKAGE_NAME}")
else()
  set(KIMIA_INSTALL_BINDIR ".")
  set(KIMIA_INSTALL_DATADIR ".")
endif()
# A package is opened on a different machine than the one that built it, so the
# paths written into it are the packaging prefix, not whatever CMAKE_INSTALL_PREFIX
# this build directory happens to carry.
set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
if(KIMIA_INSTALL_FHS)
  set(KIMIA_PACKAGE_DATADIR "${CPACK_PACKAGING_INSTALL_PREFIX}/${CMAKE_INSTALL_DATADIR}/${KIMIA_PACKAGE_NAME}")
else()
  set(KIMIA_PACKAGE_DATADIR "")
endif()
install(TARGETS kimia_world_app RUNTIME DESTINATION ${KIMIA_INSTALL_BINDIR})
install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/Profiles/ DESTINATION ${KIMIA_INSTALL_DATADIR}/profiles)
if(KIMIA_INSTALL_FHS)
  install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/Worlds/ DESTINATION ${KIMIA_INSTALL_DATADIR}/worlds)
endif()
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/Branding)
  if(KIMIA_INSTALL_FHS)
    # The logo only. The intro film is 4.5 MB of content, and a system package is
    # not how content reaches a player — the offline package is (Tools/package_release.sh).
    install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/Branding/kimia-logo.png DESTINATION ${KIMIA_INSTALL_DATADIR})
  else()
    install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/Branding/ DESTINATION Branding)
  endif()
endif()
if(WIN32 AND KIMIA_BUILD_PC AND KIMIA_ENABLE_D3D11)
  install(TARGETS kimia_pc_d3d11_smoke RUNTIME DESTINATION .)
endif()
if(TARGET SDL2::SDL2)
  # Shared SDL2 builds need the runtime DLL beside kimia_world.exe.
  install(FILES $<TARGET_FILE:SDL2::SDL2> DESTINATION .)
endif()
if(KIMIA_INSTALL_FHS)
  # The menu entry a packaged install leaves behind. Exec names the program, not
  # a full path, so the same package works under any prefix the packager picks.
  set(KIMIA_DESKTOP_EXEC "kimia_world --desktop --profiles ${KIMIA_PACKAGE_DATADIR}/profiles --no-intro")
  set(KIMIA_DESKTOP_ICON "${KIMIA_PACKAGE_DATADIR}/kimia-logo.png")
  # The .in file carries developer comments; a .desktop file does not allow them
  # (the Desktop Entry spec has no comment syntax), so they are stripped here and
  # only the entries go into the package.
  file(READ ${CMAKE_CURRENT_SOURCE_DIR}/cmake/kimia.desktop.in kimia_desktop_source)
  string(REGEX REPLACE "(^|\n)#[^\n]*" "" kimia_desktop_source "${kimia_desktop_source}")
  string(STRIP "${kimia_desktop_source}" kimia_desktop_source)
  string(CONFIGURE "${kimia_desktop_source}" kimia_desktop_out @ONLY)
  file(WRITE ${CMAKE_BINARY_DIR}/kimia.desktop "${kimia_desktop_out}\n")
  install(FILES ${CMAKE_BINARY_DIR}/kimia.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
endif()

# --- CPack: the Linux system package -------------------------------------------
#
# One command on a configured tree:
#
#   cmake --preset linux-deb && cmake --build --preset linux-deb
#   cpack -G DEB -C build-deb/CPackConfig.cmake      (or: cpack --preset deb)
#
# and the result is `kimia_<version>_<arch>.deb`: the binary in /usr/bin, the
# profiles and the sample worlds in /usr/share/kimia, the menu entry in
# /usr/share/applications. `dpkg` refuses a control block with no Maintainer and
# warns about no Section, so the fields are written here rather than left to
# defaults; the dependency line is one long because the headless build links
# nothing but libc and libstdc++ — a build that turns SDL2 or GL into a link-time
# dependency of the shipped binary has to grow that line too.
if(KIMIA_INSTALL_FHS)
  set(CPACK_PACKAGE_NAME "${KIMIA_PACKAGE_NAME}")
  set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
  set(CPACK_PACKAGE_VENDOR "KIMIA")
  set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "KIMIA engine, its editor, and a street-football pitch")
  set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/javadxpro/KIMIA-ENGINE")
  set(CPACK_DEBIAN_PACKAGE_MAINTAINER "KIMIA <javadxpro@users.noreply.github.com>")
  set(CPACK_DEBIAN_PACKAGE_SECTION "games")
  set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional")
  set(CPACK_DEBIAN_PACKAGE_HOMEPAGE "https://github.com/javadxpro/KIMIA-ENGINE")
  set(CPACK_DEBIAN_PACKAGE_DEPENDS "libstdc++6, libsdl2-2.0-0")
  # The Debian naming, not CPack's default `<name>-<version>-<system>`: this is
  # the file `apt install ./…` is given, so it has to look like a Debian package
  # and carry the architecture dpkg read in its control block.
  set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
  set(CPACK_GENERATOR "DEB")
  include(CPack)
endif()
