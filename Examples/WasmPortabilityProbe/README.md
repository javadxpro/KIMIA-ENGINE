# KIMIA: actual C++ → wasm32 → WebGL2 portability proof

This is a small technical probe, **not the full engine, football game, a new KNG
payload type, or a replacement for Emscripten**. No roadmap has been changed.

The existing KIMIA `Vec3` implementation is compiled from C++17 into a real
wasm32 module. The browser runs fixed 120 Hz steps locally and draws with
WebGL2. Keyboard and pointer input are local. The only application requests
are `index.html` and `probe.wasm`; no streamed frames or simulation server.

## Reproduce on Linux x64

Build prerequisites are on the developer machine only, not the player's device.
These packages were available from the permitted npm/PyPI registries:

```sh
python3 -m pip install --user zstandard
python3 Tools/fetch_wasm_probe_toolchain.py
python3 Tools/build_wasm_probe.py \
  --clang build/wasm-probe-tools/emscripten-6.0.9-linux-x64-tools/bin/clang \
  --sysroot build/wasm-probe-tools/emscripten-6.0.9-lasm-shared/cache/sysroot
node Tests/WasmPortabilityProbeTests.cjs
python3 -m http.server 18085 --bind 0.0.0.0 --directory build/wasm-portability-probe
```

Open the served page. For publication, copy **only `index.html` and
`probe.wasm`** to a static HTTPS host. No compiler, Node, Python, npm packages
or toolchain needs to be shipped to the player. A static HTTP server is used
for the test, not to execute game code. Initial loading requires access to
those two files; continued offline simulation after loading is tested, but
cold-start offline installation/PWA caching is **not** implemented here.

Bootstrap refuses an existing destination. Downloads are version-pinned with
SHA-512 npm package integrity and SHA-256 inner archive hashes, extracted
without npm lifecycle scripts. Keep the shipped license/notice files in the
development toolchain. This is a third-party Lasm distribution of LLVM and an
Emscripten subset, not an official full Emscripten SDK installation.

The shared package supplies wasm64 libraries, but its headers can be used by
this wasm32 build because it links **no libc/libc++ libraries** (`-nostdlib`).
It does not prove that the full engine can link: allocation, C++ standard
library, filesystem, Emscripten bindings, ports and asset packaging still need
a compatible complete build path. KNG remains a native package format; the
probe does not silently redefine `.kng` to contain WASM.

## Real browser smoke test

```sh
npm install --prefix build/wasm-browser --ignore-scripts --no-audit --no-fund \
  playwright-core@1.65.1 @sparticuz/chromium@153.0.0
node Tools/check_wasm_probe_browser.cjs build/wasm-browser
```

The recorded run used Playwright 1.65.1 and Chromium 153.0.0. The
browser harness is specific to the downloaded Linux serverless Chromium
package: it extracts its bundled Linux libraries and uses SwiftShader. It
runs untrusted-browser sandbox disabling only in this isolated test process;
that is **not** guidance for an end-user browser configuration.

On 2026-11-15, in this sandbox:

- Pinned bootstrap downloaded and verified both packages, and its compiler ran.
- Real C++17 compile with `-Wall -Wextra -Werror` produced wasm32.
- Node checked no module imports, fixed-step movement, exact same-input replay,
  input clamping, bounds and reset; all passed.
- Headless Chromium created an actual WebGL2 context. ArrowRight moved X to
  `0.11666666666666665`. After the browser context went offline, ticks advanced
  from 16 to 28. Frame timing can change these tick counts between runs.
- Requests: the page and `probe.wasm` only; zero JavaScript page errors.
- Browser proof uses software graphics, **not device GPU performance**. Android,
  Windows and full KIMIA/football browser builds have not been validated by it.

Screenshots, installed packages, toolchains and generated modules are under
ignored `build/`; they are not source-controlled and must be recreated after
a sandbox reset. No SDK, browser binary or game asset pack is added to Git.
