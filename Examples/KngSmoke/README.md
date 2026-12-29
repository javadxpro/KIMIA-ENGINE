# KngSmoke example

> **خلاصه:** مثال smoke برای مسیر KNG+KGL: دو پروژهٔ KNG یکی به‌صورت
> مستقیم و یکی از طریق هاست KGL اجرا می‌شود تا کل زنجیرهٔ فرمت و
> رانر یک‌جا تست شود.

Smoke example for the KNG container + KGL host path:

| File | Role |
|---|---|
| `main.cpp` | Direct KNG runtime entry point |
| `host_kgl.cpp` | KGL-hosted variant of the same smoke |
| `kng-smoke.kngproj` | KNG project (direct runtime) |
| `kng-kgl.kngproj` | KNG project (KGL host) |
| `assets/` | Smoke-test content |

The engine-side pieces live in `Engine/KNG/` (format/pipeline/recipe/
runtime) and `Engine/KGL/`; this folder is example content and hosts,
not engine code. See `Documentation/Assets.md` and
`Documentation/Rendering.md` (§KGL).
