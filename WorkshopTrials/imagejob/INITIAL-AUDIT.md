# Image quality: initial source audit and first isolated increment

Review date: 2026-11-15. This is an **initial, incomplete audit**, not a support certification, SDK integration, full feasibility matrix or visual-quality result. No SDK was downloaded, installed, linked or distributed. Exact licensing, redistribution permissions, pinned full commits, and device/driver requirements remain to be reviewed before doing so. Dynamic vendor documentation can change; check the precise release used.

## Current source observations (not device verification)

- `Engine/Renderer/src/Renderer.cpp`: the GL renderer sets the supplied viewport and draws the scene into the currently bound default framebuffer after its shadow pass. `captureImage` reads RGBA bytes from that framebuffer. It does not establish a render-resolution/output-resolution postprocessing pipeline.
- `Engine/Renderer/src/D3D11Renderer.cpp`: the swapchain uses `R8G8B8A8_UNORM`, a one-sample backbuffer, and a one-sample `D24_UNORM_S8_UINT` depth target. Flip discard is attempted with a discard fallback. These facts do not establish HDR output or functioning MSAA resolve.
- `Engine/Renderer/src/EGL.cpp` `createWindow`: when requested it selects a config requesting one sample buffer and four samples. Actual selected samples, fallback behavior and rendering quality need device testing; a requested config is not a verified feature.
- `Android/app/src/main/cpp/jni_glue.cpp`: source has an EGL/GLES3 initialization path and software fallback on failure. This is not evidence of compatibility or performance on any particular phone. UI composition, color/HDR, transparency and lifecycle need a complete audit before designing postprocessing.
- `Renderer.h` exposes current scene/view/projection and output dimensions; a temporal reconstruction contract and required motion-vector, jitter and history plumbing are not established by this audit. Investigate previous camera/object/skinned transforms, exposure, masks, disocclusion, depth conventions and reset across every backend before claiming temporal readiness.
- Shader display processing includes filmic tone mapping (`Shaders.cpp`); integration placement and UI/alpha handling require further verification. No complete capability negotiation or vendor integration was established in the inspected paths.

## Vendor research to date

| Technology | Source evidence / initial implication | Remaining |
| --- | --- | --- |
| FSR 1 | Not yet version-audited here. | Official version, license, shader/backend and requirements; no integration. |
| FSR 2 | [Official FSR2 repository](https://github.com/GPUOpen-Effects/FidelityFX-FSR2) documents temporal input such as motion and depth, and D3D12/Vulkan backends. | Pin exact release and check distribution; present D3D11/GLES paths are not those backends. No integration. |
| FSR 3 / FG | [FidelityFX SDK v2.4.0](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/tree/v2.4.0/Kits/FidelityFX/) lists FSR 3 upscaler 3.1.5 and FG 3.1.6; APIs DX12/Vulkan. Earlier [FSR 3.0.3](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/tree/release-FSR3-3.0.3) had different backend availability. | Verify each release's integration, platform, FG presentation, license and GPU requirements. No integration. |
| Snapdragon GSR 1/2 | [Official GSR repository](https://github.com/SnapdragonGameStudios/snapdragon-gsr) lists spatial GSR 1 and temporal GSR 2, BSD 3-Clause and releases 1.0.0, 1.1.0, 2.0.0. | Pin full commit; check actual shader/API/GPU requirements and redistribution for the chosen version; no integration. |
| Arm ASR | [Generic library](https://github.com/arm/accuracy-super-resolution-generic-library) describes a temporal technique based on FSR 2.2.2, with Vulkan built-in backend. [25.06 release](https://github.com/arm/accuracy-super-resolution-generic-library/releases) identifies abbreviated commit 0501f49. | The repository separately discusses targeting GLES 3.2; do not mistake that for a built-in GLES backend. Check version-specific license, custom backend and hardware requirements. No integration. |
| XeSS-SR | [XeSS 2.0.1 release](https://github.com/intel/xess/releases/tag/v2.0.1) announces DX11 support limited to Intel Arc, plus Vulkan 1.1 and DX12 support with their own conditions. | Exact driver, resource requirements, SDK/license and actual D3D11 integration/device testing remain open. No integration. |
| XeSS-FG | [Current official guide](https://github.com/intel/xess/blob/main/doc/xess_fg_developer_guide_english.md) describes DX12, XeLL and a proxy swapchain, plus per-frame inputs. This is an unpinned guide, not a guarantee for every release. | Pin release and verify requirements/license. Current D3D11 presentation is not that DX12 integration. No integration. |
| DLSS, DLAA, DLSS-FG, Ray Reconstruction | Not yet version-audited from NVIDIA's official SDK documentation. | Separate SDK/API/hardware, licensing, presentation and RT-data feasibility for each remains open. No integration. |
| MSAA, SMAA, FXAA, TAA | EGL has a 4-sample request, not evidence of actual selection. D3D11 target is one-sample in inspected code. | Audit algorithms, capabilities, implementation and actual runtime selection individually. No new AA implementation in this increment. |
| Other vendor ray reconstruction | No verified equivalent established. | Research official products and requirements; do not infer parity with DLSS RR. |

## Implemented incremental utility

`Engine/Graphics/include/kimia/ImageResize.h` and `src/ImageResize.cpp` add an **opt-in, CPU-only bilinear enlargement utility**, not a renderer feature and not FSR/GSR/AA. It uses pixel-center mapping and edge clamping for tightly packed RGB/RGBA `Image`s. It interpolates encoded byte channels and straight alpha, not linear-light or premultiplied-alpha color; that may produce color/alpha artifacts. It rejects downscaling and malformed buffers, checks size overflow/output byte budget, permits aliased input/output, and leaves output unchanged on validation/allocation failure. The caller controls the memory budget. It is not connected to Windows/Android rendering and provides no claim about realtime performance. `CMakeLists.txt` registers it with `kimia_assets` and registers tests with `kimia_tests`; those CMake targets have not been configured/built in this session.

## Executed checks

- GCC host C++17 standalone build with `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror`: **7/7 tests passed**.
- Same standalone tests with `-fsanitize=address,undefined -fno-omit-frame-pointer` and leak detection: **7/7 passed** in this run.
- Tests cover identity, interpolation/edges, single-pixel and aliasing, straight alpha, malformed image, budget, downscale, invalid channels and huge output rejection.
- `git diff --check`: passed. Existing CMake test target, full suite, visual comparisons, benchmark, Windows, Android, GPU and actual renderer pipeline: **not run**. `cmake` and `ninja` were not available in PATH when checked.

Reproduce standalone (from repository root):

```
mkdir -p .local/imagejob-tests
c++ -std=c++17 -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror \
  -DKIMIA_TEST_TMP='".local/imagejob-tests"' -IEngine/Core/include -IEngine/Math/include \
  -IEngine/Graphics/include -ITests/include Engine/Graphics/src/ImageResize.cpp \
  Tests/src/ImageResizeTests.cpp Tests/src/main.cpp -o .local/imagejob-tests/image_resize_tests
.local/imagejob-tests/image_resize_tests
```

Add `-fsanitize=address,undefined -fno-omit-frame-pointer` for the sanitizer build, and run with `ASAN_OPTIONS=detect_leaks=1`.

## Preservation / next steps

Before editing, the existing `CMakeLists.txt` was copied with metadata to `WorkshopTrials/imagejob/backup/CMakeLists.txt`; the three utility/test files were new. The six reordered plan files were copied before their changes to `WorkshopTrials/sequence-20261115/backup/`. These copies are snapshots from before this increment, not permission to overwrite subsequent work. To selectively undo only this increment in a shared, subsequently edited CMake file, remove its two added entries after inspecting current changes; avoid blindly restoring the snapshot. Remove the three new utility/test files only after checking they contain no later work.

Next: finish the Windows/Android audit and a pinned, licensed vendor/AA feasibility matrix; design true native and render-target fallback, feature negotiation, lifecycle and temporal inputs; build/test a first real rendering integration with explicit quality and hardware evidence. Only after resolving the image phase's criteria/blockers should work advance to formats, hair, mesh (physics, geometry, animated mesh), and finally battleground.
