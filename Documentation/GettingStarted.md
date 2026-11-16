# شروع کار

نصب، بیلد و اجرای KIMIA روی هر پلتفرم، و گرفتن خروجی‌های آماده.

---

## خروجی‌های آماده

**Actions خاموش است** — به تصمیم مالک از `0.30`، و فایل‌های workflow با پسوند
`.disabled` بایگانی شده‌اند. یعنی «تب Actions → Artifacts» دیگر روش گرفتن خروجی
نیست و هر خروجی روی ماشین خودش ساخته می‌شود. «بدون ابزار محلی» هم دیگر صادقانه
نیست: تنها چیزی که بدون ابزار لازم می‌آید بستۀ آفلاین لینوکس است (باینری +
دارایی‌ها داخل همان پوشه).

| خروجی | دستور | وضعیت (۲۰۲۶-۱۱-۱۵) |
| --- | --- | --- |
| بستۀ آفلاین لینوکس (`.tar.gz`) | `bash Tools/package_release.sh` | اسکریپت خودش بیلد + کل تست + دودتست بستۀ چیده‌شده را انجام می‌دهد و بعد آرشیو می‌سازد؛ اگر درخت قرمز باشد بسته‌ای بیرون نمی‌آید |
| بستۀ سیستمی لینوکس (`.deb`) | `cmake --preset linux-deb && cmake --build --preset linux-deb && cpack --preset deb` | ساخته و باینری‌اش روی این باکس اجرا شده؛ **پنجرۀ بومی روی X11/Wayland تأیید نشده** (باکس نمایشگر ندارد) |
| وب (`html` + `wasm`) | `cmake --preset webgl-release` با Emscripten فعال | مسیر ساخت مستند است؛ **اجرای مرورگر از این محیط تأیید نشده** |
| اندروید (`.apk`) | `cd Android && gradle assembleDebug --no-daemon` | JDK 17 + SDK/NDK می‌خواهد؛ **اینجا ساخته نمی‌شود و روی گوشی تأیید نشده** |
| ویندوز (`.exe`) | `pwsh Tools/package_pc_release.ps1` (فقط روی ویندوز) | **اینجا ساخته نمی‌شود؛ روی ویندوز تأیید نشده** |

تاریخچۀ همان دو آرتیفکت، وقتی Actions روشن بود: `kimia-world-windows-x64`
(`kimia_world.exe` تک‌فایلی، D3D11 + fallback نرم‌افزاری) و
`kimia-world-debug-apk` (`app-debug.apk` بومی، GLES3 + fallback نرم‌افزاری).
فعال‌کردن دوبلۀ کار خودکار، تصمیم مالک است — گام ۷
[KimiaRoadmap](KimiaRoadmap.md) — نه کاری که یک نشستِ مستندات بگیرد.

جزئیات jobها، گزینه‌های بیلد و اجرای محلی همان تست‌ها: [CI](CI.md).

---

## لینوکس / دسکتاپ

پیش‌نیاز: CMake ۳٫۲۵+، یک کامپایلر C++17، و (اختیاری) SDL2 برای پنجرهٔ بومی.

```bash
cmake -B build -DKIMIA_WERROR=ON
cmake --build build -j4
./build/bin/kimia_tests          # 720/720 tests passed
```

یک دستور برای کل چرخهٔ بیلد + تست (همان کاری که CI می‌کند):

```bash
bash Tools/run_tests.sh              # Release + -Werror + native KTests suite
bash Tools/run_tests.sh --sanitize   # همان تست‌ها زیر ASan + UBSan
bash Tools/run_tests.sh --tsan       # همان تست‌ها زیر ThreadSanitizer
```

اجرای ویرایشگر/بازی (WebViewer headless — بدون نیاز به SDL2):

```bash
cmake -B build-nosdl -DKIMIA_ENABLE_SDL2=OFF -DKIMIA_WERROR=ON
cmake --build build-nosdl -j4
./build-nosdl/bin/kimia_world --port 8080 --profiles build-nosdl/bin/profiles
# سپس در مرورگر: http://localhost:8080
# ویرایشگر:      http://localhost:8080/bench
```

گزینه‌های `kimia_world`: `--port N`، `--world FILE.kimia`، `--assets DIR`، `--profiles DIR`، `--desktop`، `--version`، `--help`. اگر `KIMIA_ENABLE_SDL2=ON` باشد (و SDL2 پیدا شود)، `--desktop` پنجرۀ **بومی** را باز می‌کند — رستر نرم‌افزاری، بدون مرورگر؛ بی‌آن `Window::create` تهی برمی‌گردد و تنها راه دیدن همان صفحهٔ وب است. به همین دلیل بستۀ سیستمی `.deb` بی‌SDL2 پیکربندی نمی‌شود. بدون `--profiles`، پوشهٔ `profiles/` کنار محل اجرا خوانده می‌شود و اگر نبود ولی `Profiles/` مخزن بود، همان (پس از ریشهٔ مخزن هم بی‌گزینه کار می‌کند)؛ بازی‌های داخلی در هر حال هستند.

## بستهٔ سیستمی `.deb`

همان برنامه را می‌شود نصب کرد، نه فقط اجرا: یک کلید ساخت (`KIMIA_INSTALL_FHS`)
چیدمان را از «کنارِ باینری» به `/usr/bin` و `/usr/share/kimia` می‌برد و سه preset
هم برای همین هست، پس بسته با سه دستور ساخته می‌شود:

برنامۀ داخل بستۀ سیستمی **بومی** است: پنجرۀ خودش را باز می‌کند و صفحه‌کلید، ماوس
و دسته را همان‌جا می‌گیرد — مرورگر در کار نیست. برای همین پیش‌نیازش یک بسته بیشتر
است و اگر آن نباشد، ساختِ بستۀ‌بندی **می‌ایستد** (بستۀ «کلیک کن و هیچ پنجره‌ای
نبیند» از نداشتنِ بسته بدتر است).

```bash
sudo apt-get install -y libsdl2-dev   # پیش‌نیاز پنجرۀ بومی
cmake --preset linux-deb              # build-deb/، با -Werror، FHS و SDL2
cmake --build --preset linux-deb
cpack -G DEB -C build-deb/CPackConfig.cmake   # یا: cpack --preset deb
# خروجی: build-deb/kimia_<version>_amd64.deb
sudo apt install ./build-deb/kimia_0.42.2_amd64.deb     # یا: sudo dpkg -i …
```

در بسته چه هست: خودِ برنامه در `/usr/bin/kimia_world`، پروفایل‌های بازی در
`/usr/share/kimia/profiles`، نقشه‌های نمونه در `/usr/share/kimia/worlds`، لوگو،
یک لوگو، و یک ورودی منو که برنامه را با `--desktop` باز می‌کند؛ بستۀ `.deb`
`libsdl2-2.0-0` را هم به‌عنوان وابستگی اعلام می‌کند، پس apt نصبش را خودش می‌گیرد.
نقشۀ‌های نمونه در منو باز نمی‌شوند —
عمداً: فایل دنیا کنار جایی ذخیره می‌شود که برنامه اجرا شده و `/usr` نوشتنی نیست؛
هر کدام را که خواستید خودتان بدهید:

```bash
cp /usr/share/kimia/worlds/street_match.kimia ~/my_world.kimia
kimia_world --desktop --world ~/my_world.kimia   # کپیِ خودتان، چون /usr برای نوشتن نیست
```

همان برنامۀ نصب‌شدۀ روی منو، اگر خواستید از راه مرورگر هم دیده شود، باز می‌شود
(صفحهٔ ویرایشگر هم کنارش هست)؛ فقط این دیگر دستوری است که خودتان می‌زنید، نه کاری
که بستۀ سیستمی قول بدهد:

```bash
kimia_world --port 8080     # http://localhost:8080  و  /bench برای ویرایشگر
```

در بسته چه **نیست**: بستهٔ دارایی مرجع (~۲۲ مگابایت مدل) و فیلم اینترو. محتوای
بازی در `/usr/share` جا نمی‌گیرد و بستۀ خودش را دارد:

```bash
bash Tools/package_release.sh         # release/kimia-all-<version>.tar.gz — آفلاین و خودکفا
```

اگر همان دارایی‌ها را در نصبِ سیستمی هم می‌خواهید، به برنامه نشان دهید:
`kimia_world --assets <checkout>/assets`. کلید ساخت پیش‌فرض خاموش است، پس بیلد
معمولی و هر دو بسته‌بند قبلی دقیقاً مثل قبل کار می‌کنند؛ اگر `cpack` را نصب ندارید،
همان CMake آن را می‌آورد (`pip install --user cmake`).

## چهار خروجی از یک کلون

| خروجی | دستور | پیش‌نیاز |
| --- | --- | --- |
| native + همۀ تست‌ها | `bash Tools/run_tests.sh` (و `--sanitize`, `--tsan`, `--debug --build-dir build-debug`) | CMake ۳٫۲۵+، کامپایلر C++17، `ninja` |
| بستۀ آفلاین (`.tar.gz`) | `bash Tools/package_release.sh` | همان بالا |
| بستۀ سیستمی (`.deb`، پنجرۀ بومی) | `cmake --preset linux-deb && cmake --build --preset linux-deb && cpack -G DEB -C build-deb/CPackConfig.cmake` | همان بالا + `cpack` و `libsdl2-dev` |
| APK | `export ANDROID_HOME=$HOME/android-sdk; cd Android && gradle assembleDebug --no-daemon` | JDK ۱۷، Gradle ۸٫۷ (AGP ۸٫۴٫۲)، `platforms;android-34`، `build-tools;34.0.0`، `ndk;26.3.11579264`، `cmake;3.22.1` |
| صفحۀ وب (wasm) | `source ~/emsdk/emsdk_env.sh && cmake --preset webgl-release && cmake --build --preset webgl-release` | Emscripten ۳٫۱٫۶۱ (همان عددی که CI تثبیت کرده) |
| فایل اجرایی ویندوز | روی ویندوز: `pwsh Tools/package_pc_release.ps1` | Visual Studio ۲۰۲۲ + SDL2 استاتیک از vcpkg |

دو تا از این‌ها روی لینوکسِ همین ماشین ساخته نمی‌شوند (نه NDK، نه emsdk، و شبکهٔ
بسته‌ها باز نیست) و صفحۀ ویندوز هم جای ساختش ویندوز است؛ برای همین عددِ هر کدام در
همان سندش جدا نوشته شده، نه به‌عنوان «تأیید شد». شمارۀ نسخۀ فایل نصبی اندروید از
`Version.h` خوانده می‌شود و `Tools/check_release_versions.py` (که در همان suite اجرا
می‌شود) نگه می‌دارد شمارۀ نسخه در `README`، دفترچۀ نسخه‌ها، `CMakeLists.txt` و
بستۀ `.deb` همه یکی باشند.

---

## گوشی اندروید (Termux)

```bash
pkg install -y git clang cmake ninja
git clone --branch arena/76a3226d-kimia-engine https://github.com/javadxpro/KIMIA-ENGINE.git
cd KIMIA-ENGINE
bash Tools/termux_build.sh         # ابزار → cmake → build → تست → دستور بعدی
./build/bin/kimia_world --port 8080
```

اسکریپت شاخهٔ درست را تشخیص می‌دهد، ابزار گم‌شده را نصب می‌کند و با `-DKIMIA_WERROR=ON` در حالت Release می‌سازد. گزینه‌ها: `--run`، `--clean`، `--port=N`، `--jobs=N` (گوشی با RAM کم: `--jobs=2`). راهنمای کامل: [Termux](Termux.md).

---

## اندروید (APK بومی)

APK از همان `CMakeLists.txt` ریپو ساخته می‌شود و موتور را **بومی** اجرا می‌کند — `SurfaceView` + EGL/GLES3، بدون WebView. جزئیات و ساخت محلی: [Android](Android.md).

---

## Windows (PC)

بیلد PC با Visual Studio 2026 و رندر D3D11. جزئیات، presetها و تنظیمات: [Windows](Windows.md).

---

## Web (WebGL2 / WebAssembly)

بیلد Emscripten که موتور را به WASM کامپایل می‌کند و مستقیم روی canvas می‌راند. جزئیات: [WebGL](WebGL.md).

---

## PS4 (لینوکس)

بازی headless (رندر نرم‌افزاری + WebViewer) روی لینوکسِ PS4. جزئیات: [PS4](PS4.md).

---

## بیلد تک‌فایلی (دارایی‌های جاسازی‌شده)

گزینهٔ `KIMIA_EMBED_ASSETS=ON` محتوای `Profiles/`، `Worlds/` و `Branding/` را هنگام بیلد به یک آرایهٔ بایت C++ تبدیل می‌کند و داخل باینری می‌گذارد؛ در اولین اجرا به پوشهٔ قابل‌نوشتن (`kimia_engine/<version>/`) استخراج می‌شوند. نتیجه یک `.exe` یا `.apk` است که هیچ فایل کناری لازم ندارد.

```bash
cmake -B build-embed -DKIMIA_EMBED_ASSETS=ON -DKIMIA_ENABLE_SDL2=OFF -DKIMIA_WERROR=ON
cmake --build build-embed -j4
```

همین مسیر در CI برای هر دو خروجی استفاده می‌شود.

---

## انتشار به بازیکن

بستهٔ آفلاین خودکفا (باینری + پروفایل‌ها + `play.sh` + لایسنس‌ها):

```bash
bash Tools/package_release.sh              # همهٔ بازی‌ها
bash Tools/package_release.sh --game=golf  # فقط گلف
```

اسکریپت فقط وقتی بسته می‌سازد که بیلد صفر اخطار باشد و کل سوئیت تست سبز باشد، و پیش از آرشیو، خودِ بسته را روی یک پورت یدکی اجرا و دودآزمایی می‌کند.

---
