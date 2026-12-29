# WasmPortabilityProbe example

> **خلاصه:** پروب قابلیت حمل به WebAssembly: یک `main.cpp` حداقلی و
> `index.html` برای بررسی اینکه هستهٔ موتور زیر Emscripten بیلد و
> اجرا می‌شود. این پروب گیت WebGL نیست — مسیر وب طبق
> `Documentation/Platforms.md` جدا و unverified است.

Minimal WebAssembly portability probe: a small `main.cpp` plus
`index.html` to check that the engine core builds and runs under
Emscripten. Toolchain fetch/build scripts live in
`Tools/fetch_wasm_probe_toolchain.py` and `Tools/build_wasm_probe.py`;
browser checks are under `Tools/check_wasm_probe_browser.cjs`.

This is a probe, not the WebGL game build (`kimia_webgl`) and not a
verification gate — see `Documentation/Platforms.md`.
