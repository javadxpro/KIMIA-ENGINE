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

Preset فقط target مرورگر `kimia_webgl` و وابستگی‌هایش را می‌سازد. خروجی در `out/build/webgl-release/` شامل `kimia_webgl.html`, فایل‌های `.js` و `.wasm`، `webrtc-peer.js`, `qrcode-generator.js` و فایل دادهٔ preload است. فایل داده نقشه را در مسیر مجازی `/worlds/kooche_abuzar.kimia` قرار می‌دهد؛ نقشه از geometry داخلی استفاده می‌کند و پک مدل/تکسچر خارجی لازم ندارد.

## اجرا

برای smoke test تک‌دستگاهی، فایل‌ها را از HTTP سرو کنید؛ بازکردن مستقیم `file://` برای WASM/فایل داده معتبر نیست:

```sh
cd out/build/webgl-release
python3 -m http.server 8000
```

سپس همان دستگاه را با `http://localhost:8000/kimia_webgl.html` باز کنید. برای آزمون چنددستگاهی و WebRTC از HTTPS استفاده کنید:

```sh
python3 Tools/serve_webgl_lan.py --build-dir out/build/webgl-release
```

ابزار یک گواهی self-signed کوتاه‌عمر با SAN برای IP انتخاب‌شده می‌سازد و فقط فایل‌های ثابت بازی را سرو می‌کند؛ game server/signaling/relay نیست. در هر گوشی URL چاپ‌شده را باز کنید؛ ممکن است مرورگر هشدار گواهی بدهد یا نیاز باشد گواهی معتبر مورد اعتماد دستگاه ارائه کنید (`--cert` و `--key`). صفحهٔ HTTPS است که secure context فراهم می‌کند؛ `localhost` در گوشی دوم به دستگاه میزبان اشاره نمی‌کند.

## کنترل‌های نسخهٔ فعلی

- صفحه‌کلید: کلیدهای جهت برای حرکت، `Space` یا `J` برای پرش؛ `Shift` برای دویدن؛ `C` دریبل؛ `P` پاس؛ `N`/`O` حرکات نمایشی.
- موبایل: کنترل‌های لمسی روی صفحه، بدون نیاز به APK.
- شبیه‌سازی با گام ثابت موتور اجرا می‌شود؛ render loop مرورگر به‌تنهایی زمان فیزیک را تعیین نمی‌کند.

## چندنفرهٔ محلی آزمایشی

از دکمهٔ «بازی محلی» در صفحه استفاده کنید. میزبان پیشنهاد WebRTC را می‌سازد و QR آن را نمایش می‌دهد؛ مهمان با دکمهٔ اسکن (در مرورگرهای دارای `BarcodeDetector`) QR را می‌خواند و پاسخ می‌سازد؛ میزبان پاسخ را با همین روش اسکن می‌کند. اگر اسکن درون‌مرورگر پشتیبانی نشود، می‌توان QR را با ابزار دوربین دستگاه خواند یا متن SDP را دستی کپی/پیست کرد. پس از اتصال، دو peer نام و تیم را با handshake نسخه‌دار ردوبدل می‌کنند؛ اگر تیم‌ها یکسان باشند آمادگی قفل می‌ماند. با آماده‌شدن هر دو، مسابقه آغاز می‌شود؛ بازیکن تیم ۱ روی seat صفر و تیم ۲ روی seat پنج قرار می‌گیرد و seatهای باقی‌مانده AI هستند. پس از بازشدن DataChannel، ping/pong دوره‌ای RTT رفت‌وبرگشت را در لابی نشان می‌دهد؛ اگر بیش از ۳ ثانیه پاسخی نرسد، مقدار کهنه با «بدون پاسخ» جایگزین می‌شود و با دریافت pong بازیابی می‌شود. این معیار جایگزین سنجش packet loss یا تشخیص مسیر direct/relay نیست. لابی کامل هنوز وجود ندارد.

- این مسیر با `RTCPeerConnection({iceServers: []})` و DataChannel مرتب کار می‌کند؛ STUN/TURN، MQTT، Trystero و سرور signaling استفاده نمی‌شوند.
- اتصال فقط برای دو peer در شبکهٔ محلی طراحی شده است؛ هر دو دستگاه را روی یک Wi‑Fi یا هات‌اسپات قرار دهید و اینترنت را خاموش کنید.
- برای دو دستگاه، صفحه باید در secure context با HTTPS اجرا شود. گواهی محلی/اعتماد مرورگر ممکن است لازم باشد؛ `localhost` روی گوشی دوم به میزبان اشاره نمی‌کند.
- DataChannel بسته‌های lockstep موجود در `NetSession` را حمل می‌کند؛ seat بر اساس تیم انتخابی تعیین می‌شود، نه نقش میزبان/مهمان: تیم ۱ روی seat صفر و تیم ۲ روی seat پنج است. حرکت، پرش، دریبل و دویدن همگام می‌شوند؛ UI لابی و مدیریت کامل قطع/اتصال مجدد هنوز در برنامهٔ فازهای بعدی‌اند.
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

## بیلد WebGL از Termux (روش پیشنهادی، هنوز روی دستگاه واقعی تأیید نشده)

SDK رسمی Emscripten را داخل Debian در `proot-distro` اجرا کنید؛ در Termux بومی ممکن است ابزارهای host لینوکسی SDK اجرا نشوند. در Termux:

```sh
pkg update
pkg install proot-distro git
proot-distro install debian
proot-distro login debian
```

داخل Debian، CMake باید حداقل 3.25 باشد؛ سپس وابستگی‌ها، مخزن و SDK مورد استفاده در CI را آماده کنید:

```sh
apt update
apt install -y git python3 cmake ninja-build build-essential
cmake --version

git clone --branch arena/76a3226d-kimia-engine --single-branch \
  https://github.com/javadxpro/KIMIA-ENGINE.git ~/KIMIA-ENGINE
git clone https://github.com/emscripten-core/emsdk.git ~/emsdk
cd ~/emsdk
./emsdk install 3.1.61
./emsdk activate 3.1.61
source ./emsdk_env.sh
```

برای هر نشست Debian تازه، محیط SDK را دوباره فعال کنید و بیلد را با یک یا دو job انجام دهید تا فشار حافظهٔ گوشی کمتر شود:

```sh
source ~/emsdk/emsdk_env.sh
cd ~/KIMIA-ENGINE
cmake --preset webgl-release
cmake --build --preset webgl-release --parallel 2
```

خروجی مورد انتظار `out/build/webgl-release/kimia_webgl.html` است. این دستورالعمل هنوز روی دستگاه کاربر آزمایش نشده؛ اگر CMake Debian قدیمی‌تر از 3.25 بود یا build با کمبود حافظه شکست خورد، نسخه و متن کامل خطا را ثبت کنید.
