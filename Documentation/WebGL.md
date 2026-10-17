# اجرای واقعی فوتبال خیابونی ایران در WebGL/WASM

هدف این مسیر اجرای خود بازی در مرورگر است، نه استریم تصویر از سرور و نه صحنهٔ نمایشی مستقل. برنامهٔ WebAssembly باید `WorldEditor` را راه‌اندازی کند، فایل `Worlds/kooche_abuzar.kimia` را از فایل‌سیستم مجازی Emscripten بار کند و با `RenderSceneBuilder`، `CameraController`، `InputRouter` و Renderer واقعی موتور بازی را اجرا کند.

**وضعیت:** runner بازی و نمونهٔ اتصال محلی WebRTC پیاده‌سازی شده‌اند، اما build با Emscripten و اجرای واقعی مرورگر هنوز تأیید نشده‌اند. Multiplayer آنلاین/signaling مدیریت‌شده هم پیاده‌سازی نشده است. APK بومی خارج از محدودهٔ این فاز است.

## پیش‌نیازها

- Emscripten SDK نصب و فعال‌شده (`emcc`, `emcmake`, `EMSDK`).
- CMake **3.25+** و Ninja.
- مرورگر مدرن با WebGL2.
- Python 3 برای اسکریپت‌ها/ابزارهای پروژه؛ برای بارگذاری نقشه، فایل world در target از راه Emscripten preload می‌شود.

نمونهٔ نصب SDK طبق راهنمای رسمی Emscripten:

```sh
git clone https://github.com/emscripten-core/emsdk.git
cd emsdk
./emsdk install latest
./emsdk activate latest
source ./emsdk_env.sh
```

برای هر نشست تازه، `source /path/to/emsdk/emsdk_env.sh` را اجرا کنید. نسخهٔ SDK و نتیجهٔ build را هنگام ثبت تست بنویسید؛ «کد Emscripten وجود دارد» به معنی تأیید build نیست.

## ساخت Release

از ریشهٔ مخزن و با SDK فعال:

```sh
cmake --preset webgl-release
cmake --build --preset webgl-release --parallel
```

Preset فقط target مرورگر `kimia_webgl` و وابستگی‌هایش را می‌سازد. خروجی در `out/build/webgl-release/` شامل `kimia_webgl.html`, فایل‌های `.js` و `.wasm`، `webrtc-peer.js` و فایل دادهٔ preload است. فایل داده نقشه را در مسیر مجازی `/worlds/kooche_abuzar.kimia` قرار می‌دهد؛ نقشه از geometry داخلی استفاده می‌کند و پک مدل/تکسچر خارجی لازم ندارد.

## اجرا

از پوشهٔ خروجی، فایل‌ها را با هم از HTTP سرو کنید؛ بازکردن مستقیم `file://` برای WASM/فایل داده معتبر نیست:

```sh
cd out/build/webgl-release
python3 -m http.server 8000
```

سپس در همان دستگاه `http://localhost:8000/kimia_webgl.html` را باز کنید. اجرای WebRTC بین دو دستگاه به secure context نیاز دارد؛ برای LAN از HTTPS استفاده کنید. HTTP روی `localhost` فقط secure context همان دستگاه است و راه‌حل دوگوشی نیست.

## کنترل‌های نسخهٔ فعلی

- صفحه‌کلید: کلیدهای جهت برای حرکت، `Space` یا `J` برای پرش؛ `Shift` برای دویدن؛ `C` دریبل؛ `P` پاس؛ `N`/`O` حرکات نمایشی.
- موبایل: کنترل‌های لمسی روی صفحه، بدون نیاز به APK.
- شبیه‌سازی با گام ثابت موتور اجرا می‌شود؛ render loop مرورگر به‌تنهایی زمان فیزیک را تعیین نمی‌کند.

## چندنفرهٔ محلی آزمایشی

از دکمهٔ «بازی محلی» در صفحه استفاده کنید. یک مرورگر نقش میزبان می‌گیرد و پیشنهاد WebRTC را می‌سازد؛ مرورگر دوم پیشنهاد را در کادر ورودی می‌چسباند و پاسخ می‌سازد؛ پاسخ را به میزبان برگردانید و اعمال کنید. جفت‌سازی دستی است و کد SDP را می‌توان کپی/پیست کرد؛ QR، لابی کامل و انتخاب تیم هنوز وجود ندارند.

- این مسیر با `RTCPeerConnection({iceServers: []})` و DataChannel مرتب کار می‌کند؛ STUN/TURN، MQTT، Trystero و سرور signaling استفاده نمی‌شوند.
- اتصال فقط برای دو peer در شبکهٔ محلی طراحی شده است؛ هر دو دستگاه را روی یک Wi‑Fi یا هات‌اسپات قرار دهید و اینترنت را خاموش کنید.
- برای دو دستگاه، صفحه باید در secure context با HTTPS اجرا شود. گواهی محلی/اعتماد مرورگر ممکن است لازم باشد؛ `localhost` روی گوشی دوم به میزبان اشاره نمی‌کند.
- DataChannel بسته‌های lockstep موجود در `NetSession` را حمل می‌کند؛ میزبان seat 0 و مهمان seat 1 است. حرکت، پرش، دریبل و دویدن همگام می‌شوند؛ UI لابی و مدیریت کامل قطع/اتصال مجدد هنوز در برنامهٔ فازهای بعدی‌اند.
- این پیاده‌سازی از نظر کد آمادهٔ آزمون است، ولی تا build واقعی Emscripten و آزمون دو دستگاه، قابل‌استفاده‌بودن آن تأییدشده محسوب نمی‌شود.

مرورگر WASM نمی‌تواند از سوکت‌های POSIX خام استفاده کند یا به UDP broadcast گوش دهد؛ بنابراین روش جفت‌سازی LAN همین تبادل دستی SDP است. برای آنلاین بین شبکه‌های جدا، فاز بعد به signaling از طریق MQTT/Trystero و STUN نیاز دارد؛ بعضی NATها TURN/relay مدیریت‌شده می‌خواهند. بدون سرور بازی اختصاصی به معنی بدون هیچ سرویس ثالثی نیست.

## معیار smoke test و گزارش

روی هر مرورگر/دستگاه آزموده‌شده ثبت کنید:

1. `cmake --preset webgl-release` و build target کامل شدند؛ نسخهٔ CMake/Emscripten و خروجی log ثبت شود.
2. صفحه و `.wasm`/فایل preload از HTTP(S) بار شدند؛ کنسول خطای fetch، CORS یا WebGL نداشت.
3. نقشهٔ واقعی کوی ابوذر دیده شد؛ بازی از `WorldEditor` بالا آمد، نه از صحنهٔ نمایشی قدیمی.
4. حرکت/پرش صفحه‌کلید و کنترل لمسی، تغییر اندازهٔ canvas، حداقل FPS و حافظه ثبت شدند.
5. اگر WebRTC آزمایش شد: پیشنهاد/پاسخ دستی، بازشدن DataChannel، دریافت tick و hash برابر را با دو مرورگر در LAN و اینترنت خاموش ثبت کنید.
6. تست انجام‌نشده را سبز اعلام نکنید. نتیجهٔ مرورگر روی desktop جای آزمون گوشی واقعی را نمی‌گیرد.

## محدودیت محیط فعلی توسعه

این checkout فعلاً Emscripten SDK (`emcc`) ندارد و دسترسی sandbox به میزبان دانلود SDK محدود است؛ بنابراین build و اجرای WASM از این محیط تا فراهم‌شدن Emscripten/runner مناسب تأیید نشده‌اند. Linux native test suite جداگانه است و WebGL smoke test را جایگزین نمی‌کند.
