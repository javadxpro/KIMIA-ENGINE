# اجرای واقعی فوتبال خیابونی ایران در WebGL/WASM

هدف این مسیر اجرای خود بازی در مرورگر است، نه استریم تصویر از سرور و نه صحنهٔ نمایشی مستقل. برنامهٔ WebAssembly باید `WorldEditor` را راه‌اندازی کند، فایل `Worlds/kooche_abuzar.kimia` را از فایل‌سیستم مجازی Emscripten بار کند و با `RenderSceneBuilder`، `CameraController`، `InputRouter` و Renderer واقعی موتور بازی را اجرا کند.

**وضعیت:** ساخت Emscripten و اجرای تک‌دستگاهی هر دو صفحه در Chromium/WebGL2 آزموده شده است. آزمون روی گوشی واقعی و دو دستگاه، و Multiplayer آنلاین/signaling مدیریت‌شده همچنان باز هستند. APK بومی خارج از محدوده است.

## پیش‌نیازها

- Emscripten SDK نصب و فعال‌شده (`emcc`, `emcmake`, `EMSDK`).
- CMake **3.25+** و یک build tool موجود (در Linux/Termux معمولاً `make` یا `ninja`).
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

برای هر نشست تازه، `source /path/to/emsdk/emsdk_env.sh` را در همان shell اجرا کنید؛ preset مسیر toolchain را از متغیر `EMSDK` می‌گیرد. پیش از configure، این بررسی‌ها باید موفق باشند:

```sh
printf 'EMSDK=%s\n' "$EMSDK"
test -f "$EMSDK/upstream/emscripten/cmake/Modules/Platform/Emscripten.cmake"
command -v emcc
command -v make  # یا ninja
```

در Termux اگر `make` نصب نیست، `pkg install make` کنید. WebGL preset دیگر Ninja را به‌صورت اجباری انتخاب نمی‌کند و از generator پیش‌فرض CMake همان محیط استفاده می‌کند. اگر configure قبلی با toolchain ناقص انجام شده، cache قدیمی را با `cmake --fresh --preset webgl-release` بازتولید کنید. نسخهٔ SDK و نتیجهٔ build را هنگام ثبت تست بنویسید؛ «کد Emscripten وجود دارد» به معنی تأیید build نیست.

## ساخت Release

از ریشهٔ مخزن و با SDK فعال:

```sh
cmake --preset webgl-release
cmake --build --preset webgl-release --parallel
```

Preset target اصلی مرورگر `kimia_webgl` و وابستگی‌هایش را می‌سازد. چون `CMAKE_RUNTIME_OUTPUT_DIRECTORY` روی `<binaryDir>/bin` است، خروجی در `out/build/webgl-release/bin/` شامل `kimia_webgl.html`, فایل‌های `.js` و `.wasm`، `webrtc-peer.js`, `qrcode-generator.js`, `touch-stick.js`, `game-audio.js` و فایل دادهٔ preload است. فایل داده نقشه را در مسیر مجازی `/worlds/kooche_abuzar.kimia` قرار می‌دهد؛ این مسیر آزمون نقشهٔ کامل کوی ابوذر است.

### نسخهٔ سبک دمو

برای vertical slice کوچک‌تر، target جداگانهٔ `kimia_webgl_light_demo` ساخته می‌شود:

```sh
cmake --build --preset webgl-release --target kimia_webgl_light_demo --parallel 2
```

خروجی `kimia_street_demo.html` از `Worlds/street_iran.kimia` بالا می‌آید و فقط فایل‌های لازم را preload می‌کند: world، مدل کم‌حجم `kid_simple.fbx`، props low-poly زیر `assets/street/` و ۱۰ کلیپ Mixamo که همان world به آن‌ها ارجاع می‌دهد. مجموع منبع‌های preload شده حدود **۵٫۸ مگابایت** است؛ سه بافت بزرگ IFS و نقشهٔ ۶۶۶ موجودیتی در این صفحه بارگذاری نمی‌شوند. شرط نهایی همچنان build و اجرا با Emscripten روی مرورگر واقعی است؛ configure بومی با `EMSCRIPTEN=ON` فقط نحو هدف‌های CMake را می‌سنجد و جایگزین آن نیست.

### بستهٔ تحویل Windows + Android، بدون APK/EXE

بعد از build واقعی target سبک، این دو مرحله خروجی را بررسی و بسته‌بندی می‌کنند؛ packager خودش compile نمی‌کند:

```sh
python3 Tools/check_webgl_artifacts.py --build-dir out/build/webgl-release/bin --target street
bash Tools/package_street_web_release.sh
```

نتیجه یک پوشه و فایل `.tar.gz` در `release/` است؛ ZIP تولید نمی‌شود. بسته شامل HTML/JS/WASM/data و helperهای `webrtc-peer.js`, `qrcode-generator.js`, `touch-stick.js`, `game-audio.js`، `serve.cmd` برای Windows، `serve.sh` برای Android/Termux، README و SHA-256 manifest است. کاربر به compiler احتیاج ندارد، ولی برای اجرای محلی باید Python 3 داشته باشد و صفحه را از localhost باز کند؛ یا پوشه را روی HTTPS static hosting بگذارید. `file://` پشتیبانی نمی‌شود.

## اجرا

برای smoke test تک‌دستگاهی، فایل‌ها را از HTTP سرو کنید؛ بازکردن مستقیم `file://` برای WASM/فایل داده معتبر نیست:

```sh
cd out/build/webgl-release/bin
python3 -m http.server 8000
```

سپس همان دستگاه را با `http://localhost:8000/kimia_webgl.html` باز کنید. برای آزمون چنددستگاهی و WebRTC از HTTPS استفاده کنید:

```sh
python3 Tools/serve_webgl_lan.py --build-dir out/build/webgl-release/bin
```

`--build-dir` همان `bin/` را مستقیم می‌خواهد؛ اگر پوشۀ بیلد را بدهی (`out/build/webgl-release`) و صفحه داخل `bin/`ش باشد، ابزار خودش پایین می‌رود — مسیر پیش‌فرض هم همان پوشۀ بیلد است (این تحملِ مسیر، همین هفته به اسکریپت اضافه شد و هنوز پشت هیچ شمارۀ نسخه‌ای منتشر نشده؛ قفلش در `Tests/test_serve_webgl_lan.py`). پوشه‌ای که هیچ‌جا صفحه ندارد رد می‌شود (کد خروج ۲) و همان مسیری را چاپ می‌کند که دنبالش گشته، پس «درب‌رفتۀ اشتباه» به یک سرو شدنِ اشتباه ترجمه نمی‌شود.

ابزار یک گواهی self-signed کوتاه‌عمر با SAN برای IP انتخاب‌شده می‌سازد و فقط فایل‌های ثابت بازی را سرو می‌کند؛ game server/signaling/relay نیست. در هر گوشی URL چاپ‌شده را باز کنید؛ ممکن است مرورگر هشدار گواهی بدهد یا نیاز باشد گواهی معتبر مورد اعتماد دستگاه ارائه کنید (`--cert` و `--key`). صفحهٔ HTTPS است که secure context فراهم می‌کند؛ `localhost` در گوشی دوم به دستگاه میزبان اشاره نمی‌کند.

## کنترل‌های نسخهٔ فعلی

- صفحه‌کلید: کلیدهای جهت برای حرکت، `Space` یا `J` برای پرش؛ `Shift` برای دویدن؛ `C` دریبل؛ `P` پاس؛ `N`/`O` حرکات نمایشی.
- موبایل: joystick آنالوگ دایره‌ای با dead zone و clamp شعاعی برای حرکت، به‌علاوهٔ دکمه‌های لمسی پرش/دویدن/دریبل/پاس/حرکت نمایشی؛ ورودی joystick از همان محورهای gamepad موتور عبور می‌کند. در صفحه‌های کوتاه، اندازهٔ کنترل‌ها کاهش می‌یابد. هنوز روی گوشی واقعی smoke-test نشده است.
- شبیه‌سازی با گام ثابت موتور اجرا می‌شود؛ render loop مرورگر به‌تنهایی زمان فیزیک را تعیین نمی‌کند.
- صداهای رویدادی موتور از Web Audio پخش می‌شوند. به دلیل محدودیت مرورگر، ابتدا باید صفحه را لمس یا کلیدی فشار دهید؛ صداهای قبل از این حرکت نگه‌داری و با تأخیر پخش نمی‌شوند. فایل‌های صدای متصل به صحنه فقط در صورت وجود در فایل‌سیستم بسته پخش می‌شوند؛ این به‌معنای همراه‌بودن موسیقی و همهٔ صدای پک کامل IFS در دو خروجی فعلی وب نیست.

## چندنفرهٔ محلی آزمایشی

از دکمهٔ «بازی محلی» در صفحه استفاده کنید. میزبان پیشنهاد WebRTC را می‌سازد و QR آن را نمایش می‌دهد؛ مهمان با دکمهٔ اسکن (در مرورگرهای دارای `BarcodeDetector`) QR را می‌خواند و پاسخ می‌سازد؛ میزبان پاسخ را با همین روش اسکن می‌کند. اگر اسکن درون‌مرورگر پشتیبانی نشود، می‌توان QR را با ابزار دوربین دستگاه خواند یا متن SDP را دستی کپی/پیست کرد. پس از اتصال، دو peer نام و تیم را با handshake نسخه‌دار ردوبدل می‌کنند؛ اگر تیم‌ها یکسان باشند آمادگی قفل می‌ماند. با آماده‌شدن هر دو، مسابقه آغاز می‌شود؛ بازیکن تیم ۱ روی seat صفر و تیم ۲ روی seat پنج قرار می‌گیرد و seatهای باقی‌مانده AI هستند. پس از بازشدن DataChannel، ping/pong دوره‌ای RTT رفت‌وبرگشت را در لابی نشان می‌دهد؛ اگر بیش از ۳ ثانیه پاسخی نرسد، مقدار کهنه با «بدون پاسخ» جایگزین می‌شود و با دریافت pong بازیابی می‌شود. این معیار جایگزین سنجش packet loss یا تشخیص مسیر direct/relay نیست. لابی کامل هنوز وجود ندارد.

- این مسیر با `RTCPeerConnection({iceServers: []})` و DataChannel مرتب کار می‌کند؛ STUN/TURN، MQTT، Trystero و سرور signaling استفاده نمی‌شوند.
- اتصال فقط برای دو peer در شبکهٔ محلی طراحی شده است؛ هر دو دستگاه را روی یک Wi‑Fi یا هات‌اسپات قرار دهید و اینترنت را خاموش کنید.
- برای دو دستگاه، صفحه باید در secure context با HTTPS اجرا شود. گواهی محلی/اعتماد مرورگر ممکن است لازم باشد؛ `localhost` روی گوشی دوم به میزبان اشاره نمی‌کند.
- DataChannel بسته‌های lockstep موجود در `NetSession` را حمل می‌کند؛ seat بر اساس تیم انتخابی تعیین می‌شود، نه نقش میزبان/مهمان: تیم ۱ روی seat صفر و تیم ۲ روی seat پنج است. حرکت، پرش، دریبل و دویدن همگام می‌شوند؛ UI لابی و مدیریت کامل قطع/اتصال مجدد هنوز در برنامهٔ فازهای بعدی‌اند.
- این پیاده‌سازی از نظر کد آمادهٔ آزمون است، ولی تا build واقعی Emscripten و آزمون دو دستگاه، قابل‌استفاده‌بودن آن تأییدشده محسوب نمی‌شود.

مرورگر WASM نمی‌تواند از سوکت‌های POSIX خام استفاده کند یا به UDP broadcast گوش دهد؛ بنابراین روش جفت‌سازی LAN همین تبادل دستی SDP است. برای آنلاین بین شبکه‌های جدا، فاز بعد به signaling از طریق MQTT/Trystero و STUN نیاز دارد؛ بعضی NATها TURN/relay مدیریت‌شده می‌خواهند. بدون سرور بازی اختصاصی به معنی بدون هیچ سرویس ثالثی نیست.

## معیار smoke test و گزارش

برای deliverable Street Iran فقط target سبک را بسازید و بررسی/بسته‌بندی کنید:

```sh
cmake --build --preset webgl-release --target kimia_webgl_light_demo --parallel 2
python3 Tools/check_webgl_artifacts.py --build-dir out/build/webgl-release/bin --target street
bash Tools/package_street_web_release.sh
```

Checker وجود و پیوند HTML/JS/WASM/data و سه helper جانبی را می‌سنجد؛ case fixture آن در `Tests/engine.kgltest` فقط منطق checker را آزمایش می‌کند. هیچ‌کدام جای اجرای واقعی مرورگر را نمی‌گیرند.

روی هر مرورگر/دستگاه آزموده‌شده ثبت کنید:

1. configure و build target سبک با Emscripten کامل شدند؛ نسخهٔ CMake/Emscripten و log ثبت شود.
2. checker روی artifacts واقعی و بسته‌بندی `.tar.gz` موفق شد؛ اندازه و SHA-256 ثبت شوند.
3. صفحه و `.wasm`/فایل preload از HTTP(S) بار شدند؛ کنسول خطای fetch، CORS یا WebGL نداشت.
4. دنیای Street Iran دیده شد و کنترل keyboard/touch به بازی رسید.
5. روی هر دو پلتفرم Windows و Android smoke ثبت شود؛ یکی جای دیگری نیست.
6. FPS/حافظه و هر خطای console/network ثبت شوند؛ تست انجام‌نشده را سبز اعلام نکنید.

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

git clone --single-branch --branch <شاخه‌ای که نشست تعیین کرده> \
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

خروجی مورد انتظار `out/build/webgl-release/bin/kimia_webgl.html` است (همان مسیری که workflow بایگانی‌شده هم `test -f` می‌کند؛ `bin/` را جا نینداز). این دستورالعمل هنوز روی دستگاه کاربر آزمایش نشده؛ اگر CMake Debian قدیمی‌تر از 3.25 بود یا build با کمبود حافظه شکست خورد، نسخه و متن کامل خطا را ثبت کنید.

## Source-built Linux x64 toolchain (verified 2026-11-15)

The actual `kimia_webgl` target now builds using the pinned LLVM tools and
Emscripten source, with wasm32 libc/libc++ compiled locally. No Android SDK/APK
is involved. Node, npm, Python, CMake and Ninja are build-machine requirements;
the player only downloads static browser files.

```sh
python3 Tools/fetch_wasm_probe_toolchain.py --out build/wasm-probe-tools
python3 -m pip install ziglang==0.15.2
python3 Tools/prepare_web_toolchain.py --out build/web-toolchain
. build/web-toolchain/env.sh
cmake -S . -B build-web-repro -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/build/web-toolchain/emscripten/cmake/Modules/Platform/Emscripten.cmake" \
  -DCMAKE_BUILD_TYPE=Release -DKIMIA_RENDER_BACKEND=OPENGL \
  -DKIMIA_ENABLE_SDL2=OFF -DKIMIA_BUILD_PC=OFF -DKIMIA_ENABLE_D3D11=OFF \
  -DKIMIA_BUILD_TESTS=OFF -DKIMIA_BUILD_TOOLS=OFF -DKIMIA_WERROR=ON
cmake --build build-web-repro --target kimia_webgl -j2
python3 Tools/check_webgl_artifacts.py --build-dir build-web-repro/bin --target webgl
python3 -m http.server 18087 --bind 0.0.0.0 --directory build-web-repro/bin
```

Open `/kimia_webgl.html`. Deploy the entire `bin` directory together on a static
HTTP(S) host, not just the HTML or WASM. The first build compiles system libraries.
The bootstrap verifies the Emscripten source SHA256 and requires Zig 0.15.2;
LLVM integrity is checked by the preceding fetch step. npm transitives are resolved
by npm (the generated local package lock is not a repository-wide frozen lock).

Browser regression harness (test-only dependency directory):

```sh
npm install --prefix build/wasm-browser playwright-core@1.65.1 @sparticuz/chromium@153.0.0
node Tools/check_web_engine_browser.cjs build/wasm-browser \
  http://127.0.0.1:18087/kimia_webgl.html build/web-engine-repro-proof.png
```

Verified: clean bootstrap, all 75 engine build steps, packaging 7,055,361 bytes,
Chromium 153/WebGL2 initialization, actual World player movement, continued
movement after network disconnection, seven local static requests, zero page
errors. The test uses software rendering, not a physical GPU. Read-only exported
player coordinates make the movement checks observable without relying on pixels.
The test requires neither disabled web security nor a frame-streaming backend.

This is **not** full IFS-pack integration, finished football, a native KNG payload,
a physical-device/performance certification, or offline cold-start/PWA support.
The package tested here includes the current WebGL target's assets, not all IFS.
