# Platforms and CI Policy

> **خلاصه:** مسیر مرجع و گیت‌شده فقط بیلد native محلی است
> (`Tools/run_tests.sh`). ‏GitHub Actions عمداً غیرفعال/آرشیو است و
> هیچ چکی روی پوش، گیت محسوب نمی‌شود. مسیر WebGL و دستگاه‌ها وجود
> دارند اما توسط گیت native تأیید نمی‌شوند — صریحاً unverified.

## CI policy

All workflow files in `.github/workflows/` end in `.disabled` (owner
decision since 0.30, free-plan quota): GitHub does not read them and no
push spends Actions minutes. **The reference gate is the local run:**

```sh
bash Tools/run_tests.sh              # Release, -Werror, full suite via KTests
bash Tools/run_tests.sh --sanitize   # ASan + UBSan
bash Tools/run_tests.sh --tsan       # ThreadSanitizer
```

The CMake `check` target invokes the KTests suite
(`Tests/engine.kgltest`); CTest is not used by this project. See
[Testing.md](Testing.md).

## Platform status

| Target | Status |
|---|---|
| Native desktop (Windows/Linux/macOS via CMake) | **Reference platform.** D3D11 backend on Windows; EGL/GL elsewhere; SDL windowing via `Engine/Platform`. The full test suite and benches run here. |
| WebGL | Builds via Emscripten (`kimia_webgl`); browser checks under `Tools/check_*_browser.cjs` exercise it manually. **Explicitly unverified by the native gate** — do not claim WebGL parity from native results. |
| Android | APK workflow archived (`.disabled`); `AndroidConfigTests` cover configuration parsing natively. Device runs are manual. |
| Termux | Build script `Tools/build_termux.sh` for on-device development; same native gate applies where the toolchain is present. |
| PS4 | Historical target only. There is no PS4 backend module in `Engine/Platform` today (Windowing/InputState/SDLWindow only) — treat any PS4 material in git history as historical, not shipped support. |

## Internationalization note

UI strings and fonts ship through the IFS asset packs
(`assets/ifs/`, including the vendored Vazirmatn font). Localization
surface is content-driven; the (deleted-in-reset) language audit is
recoverable from git history if ever needed again.
