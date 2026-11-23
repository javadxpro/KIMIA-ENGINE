---
name: kimia-engine-dev
description: Maintain and extend KIMIA-ENGINE safely: a verified local native gate, an explicitly unverified WebGL/device path, and the Street Iran demo workflow.
---

# مهارت توسعهٔ KIMIA-ENGINE

## هدف

این مهارت روال سریع و امن برای توسعهٔ موتور و دمو «فوتبال خیابونی ایران» است. برای زمینهٔ پروژه و snapshotهای تأییدشده ابتدا `Documentation/AgentContext.md` را بخوانید؛ جزئیات قابلیت‌ها را از اسناد و کد لینک‌شده در آن بگیرید.

## KGL and KTests: manifest language + native test tool

- KGL frontend/runner بومی C++ در `Engine/KGL/` است؛ Python frontend حذف شده. Manifest `.kgame` فعلاً محدود به target `web` و Street Iran است، نه gameplay language کامل.
- اعتبارسنجی پروژه:
  ```sh
  build/bin/kimia_kgl validate Games/street_iran.kgame --root .
  ```
- فایل suite با نحو KGL نوشته می‌شود و ابزار مستقل KTests آن را اجرا می‌کند؛ suite خود KGL/KTests را تست نمی‌کند:
  ```sh
  build/bin/KTests run Tests/engine.kgltest --root . --build-dir build
  bash Tools/run_tests.sh -j 2
  ```
- CMake target `check` هم KTests را صدا می‌زند؛ CTest از پیکربندی تست پروژه حذف شده است. `.kgltest` فرمان‌های trusted developer را اجرا می‌کند و sandbox بازی نیست.
- Build WebGL خود بازی با Emscripten از CMake/preset انجام می‌شود؛ KGL فعلاً build orchestration عمومی ندارد.
- مشخصات کامل زبان gameplay آینده و syntax test DSL در `Documentation/GameLanguage.md` است؛ target/world جدید را بدون engine support/test واقعی اعلام نکنید.

## شروع هر نشست

1. از ریشهٔ مخزن اجرا کنید:
   ```sh
   git branch --show-current
   git status --short
   ```
2. **شاخه همان است که محیط نشست تعیین کرده** — عددش را از همان `git branch --show-current` بخوان و به همان commit/push کن. نام‌های شاخه در اسناد (`AgentContext.md`، `WebGL.md`) برای *تاریخ* آمده‌اند، نه به‌عنوان دستور؛ اگر چیزی با انتظار فرق داشت، بپرس. شاخه را عوض یا rename نکن.
3. ورک‌تری ممکن است تغییرات قبلی وسیع داشته باشد. فایل‌های staged/unstaged/untracked را حفظ کنید. `git reset`, `git clean`, `git stash`, حذف کلی build/assets، force-push و جابه‌جایی branch انجام ندهید.
4. ابتدا `Documentation/AgentContext.md`، سپس **`Documentation/KimiaRoadmap.md`** (ترتیب کار داخل موتور، با ضرورت و معیار خروج هر گام) و مستند حوزه را بخوانید. `ROADMAP.md` **نقشۀ فنیِ قدیمی است و مرجع نیست** — فقط خوانده می‌شود، به‌روز نمی‌شود. `DEMO_WORKLOG.md` را به‌عنوان timeline بخوانید؛ checklist آغازین آن snapshot قدیمی است.
5. یک gate را کامل کنید، رفتار و تستش را تأیید کنید، سپس به gate بعدی بروید. اگر WebGL مانع محیطی دارد، Native را می‌توان اعتبارسنجی کرد اما WebGL را پاس‌شده جلوه ندهید.

## دروازهٔ کیفیت

- تغییرات C++ با قواعد strict warnings و `-Werror` تمیز باشند. لاگ هر درخت داخل همان درخت است (`<build>/configure.log`, `<build>/build.log`) — وقتی می‌گویی «صفر warning»، عدد را از همان فایل بیاور.
- اگر cmake/ninja در محیط نبودند: `python3 -m pip install --user --break-system-packages cmake ninja` و بعد `PATH=$HOME/.local/bin:$PATH`. پوشه‌های `~/.local` و `~/tools` در snapshot نمی‌مانند؛ هر نشستِ تازه اول این را بررسی کند.
- کارِ پس‌زمینه (build طولانی روی دستگاه) با `nohup bash -lc '…' > ~/build.log 2>&1 &`؛ پوستۀ غیرورودی PATH دستی را نمی‌بیند، پس `bash -lc`. روی گوشی `-j2`.
- بستۀ‌بندی لینوکس یک دروازۀ جدا نیست ولی یک خط فرمان دارد: `cmake --preset linux-deb && cmake --build --preset linux-deb && cpack --preset deb` ⇒ `build-deb/kimia_<version>_amd64.deb`. این درخت **بی‌SDL2 پیکربندی نمی‌شود** (`KIMIA_INSTALL_FHS` عمداً `FATAL_ERROR` می‌دهد)، و `--desktop` هم بی‌backend پنجره بی‌صدا بی‌پنجره بالا می‌آید؛ پس «بستۀ لینوکس» و «برنامۀ بومی» را با هم بسنج، نه با حدس.
- قبل از هر ادعای نسخه‌ای: `python3 Tools/check_release_versions.py --root .` — چهار جا که شمارۀ نسخه نوشته می‌شود و قرارداد بسته را مقایسه می‌کند؛ اگر جایی جا افتاده باشد، همین قرمز می‌کند (Actions خاموش است؛ دروازۀ دیگری نیست).
- دروازهٔ کامل معمول پروژه:
  ```sh
  command -v cmake ninja || python3 -m pip install --user --break-system-packages cmake ninja
  PATH="$HOME/.local/bin:$PATH" bash Tools/run_tests.sh -j 2
  ```
  **هیچ مسیر ابزاری را دائمی فرض نکن.** نه `/tmp/kimia-toolchain-venv` (فقط همان نشست)، نه `~/.local/bin` (از snapshot بیرون است؛ بعد از ریست دوباره نصب می‌خواهد). اگر `command -v` چیزی پیدا نکرد، اول نصب کن، بعد دروازۀ واقعی را اجرا کن. تست را با کد خروجی واقعی و تعدادِ واقعی گزارش بده؛ شمارندۀ یک نشستِ دیگر (مثلاً «720/720 در 2026-11-14») نتیجهٔ این نشست نیست.
- تغییر CMake/preset را دست‌کم با اعتبارسنجی syntax/configure مرتبط بررسی کنید. `cmake --list-presets` فقط syntax/preset discovery است، نه build.
- CMake در `target_link_options` ممکن است optionهای تکراری را deduplicate کند؛ برای گزینه‌هایی مانند Emscripten `--preload-file <file>@<virtual-path>` هر جفت را در آرگومان `SHELL:` خودش گروه‌بندی کنید و link line تولیدی را از `CMakeFiles/<target>.dir/link.txt` بررسی کنید.
- تست متمرکز سریع را می‌توان جدا اجرا کرد (مثلاً `cmake --build build -j2` و `./build/bin/kimia_tests <test-filter>`)، ولی جای دروازهٔ کامل را نمی‌گیرد.
- نتیجه‌ها را دقیق برچسب بزنید: «سورس افزوده شد»، «تست native پاس شد»، «build WASM پاس شد»، «artifact checker پاس شد»، «در مرورگر/device مشاهده شد». این‌ها معادل هم نیستند.
- **دامنه را با هدف یک فاز اشتباه نگیر.** «بستۀ وب static برای Android/Windows، بدون APK/EXE» deliverableِ *فاز WebGL* است و آن فاز هنوز بسته نشده؛ معیار امروزِ موتور **چهار خروجی** است (`deb`، `apk`، `html`، `exe` — گام ۷ `KimiaRoadmap.md`) که سه‌تایشان روی دستگاه تأیید نشده‌اند. پس نه وب را تمام‌شده جلوه بده، نه به‌بهانۀ فاز وب، `apk`/`exe` را از دامنه بینداز بیرون. ZIP نسازید. بعد از build target Street:
  ```sh
  python3 Tools/check_webgl_artifacts.py --build-dir out/build/webgl-release/bin --target street
  bash Tools/package_street_web_release.sh
  ```
  خروجی یک پوشه و `.tar.gz` شامل HTML/JS/WASM/data، README، `serve.sh`/`serve.cmd` و SHA-256 manifest است. `file://` معتبر نیست؛ localhost یا HTTPS می‌خواهند.
- caseهای fixture «WebGL artifact checker» و «static web package» در `Tests/engine.kgltest` منطق ابزارها را می‌آزمایند؛ این‌ها Emscripten compile یا اجرای واقعی مرورگر را ثابت نمی‌کنند.
- پس از تغییر رفتار/API، سند تخصصی و `DEMO_WORKLOG.md` را با دستور و نتیجهٔ واقعی به‌روز کنید؛ `ROADMAP.md` را فقط با تحقق معیار پذیرش علامت بزنید.

## WebGL و Termux

- WebGL2/WASM هدف *این فاز* است؛ Android APK بیرون از scope همین فاز است، **نه بیرون از موتور** — مسیر ساخت APK در `Android.md` زنده است و فقط روی دستگاه تأیید نشده.
- پیش‌نیاز: Emscripten SDK فعال در همان shell، CMake 3.25+، make یا Ninja و مرورگر WebGL2.
- اگر مسیر خطا به `/upstream/emscripten/...` ختم شد، معمولاً `$EMSDK` خالی است. `source <مسیر واقعی>/emsdk_env.sh` بزنید و بررسی کنید:
  ```sh
  printf 'EMSDK=%s\n' "$EMSDK"
  test -f "$EMSDK/upstream/emscripten/cmake/Modules/Platform/Emscripten.cmake"
  command -v emcc
  command -v make  # یا ninja
  ```
- در Termux در صورت فقدان make از `pkg install make` استفاده کنید. preset WebGL عمداً Ninja را اجباری نمی‌کند.
- بعد از اصلاح SDK/path یا تغییر toolchain، configure cache قبلی را تازه کنید:
  ```sh
  cmake --fresh --preset webgl-release
  cmake --build --preset webgl-release --parallel 2
  ```
- خروجی سبک فوتبال خیابانی target جداگانه است:
  ```sh
  cmake --build --preset webgl-release --target kimia_webgl_light_demo --parallel 2
  ```
- پس از build، HTTP/HTTPS لازم است؛ `file://` معتبر نیست. خروجی Emscripten در `out/build/webgl-release/bin/` است (`CMAKE_RUNTIME_OUTPUT_DIRECTORY`)، پس `python3 -m http.server` را از همان پوشه بزنید. `Tools/serve_webgl_lan.py` هم `--build-dir` را همان `bin/` می‌خواهد (اگر پوشۀ بیلد را بدهید و صفحه داخل `bin/`ش باشد خودش پایین می‌رود) و فقط static serving/HTTPS می‌کند — game server/signaling/relay نیست. `Tools/check_webgl_artifacts.py` هم `--build-dir .../bin` می‌گیرد.
- Preview استریم Native (`kimia_world`, `/stats`, `/frame.jpg`) شواهد اجرای Native است، نه اجرای WebGL. APK در معیار این فاز نیست.
- تا زمانی که SDK واقعی، build موفق و اجرای مرورگر واقعی دیده و ثبت نشده، هیچ‌کدام را WebGL-confirmed اعلام نکنید.

## Street Iran و دارایی‌ها

- world اصلی vertical slice: `Worlds/street_iran.kimia`; environment آن `# env asphalt` است. پس از تغییر world، Native را restart و `/stats` را بررسی کنید؛ environment پروفایل با environment خود world یک مفهوم نیست.
- دارایی‌های سبک موجود شامل `assets/characters/kid_simple.fbx`, `assets/street/` و کلیپ‌های لازم در `assets/animations/` است. WebGL light target باید فقط assetهای لازم را package کند.
- پیش از تغییر preload یا ادعای حجم، فهرست واقعی target و اندازه‌ها را اندازه بگیرید؛ source bytes با download bytes (پس از فشرده‌سازی) و حافظهٔ runtime متفاوت‌اند.
- در importer/scanner، رفتار deterministic و محلی را ترجیح دهید. پیشنهاد مدل باید شواهد و confidence نشان دهد؛ هیچ auto-apply مخرب بدون preview و undo محافظت‌شده.
- کاربر اعلام کرده دارایی‌ها self-made یا از منابع رایگان‌اند و FBXها Mixamo هستند. این گفته را نادیده نگیرید، اما در انتشار عمومی provenance/license موردنیاز repo را هم رعایت کنید.
- آرشیو کامل IFS در workspace در دسترس نیست؛ از دارایی‌های منتخب repo استفاده کنید و ZIP ایجاد نکنید.

## مستندسازی و حافظهٔ کاری

- اطلاعات پایدار و ارجاعات در `Documentation/AgentContext.md` بماند؛ دستور build در سند فنی مناسب ثبت شود؛ جزئیات روزانه در `DEMO_WORKLOG.md`.
- قبل از ثبت نکتهٔ تازه، جستجو کنید تا تکراری نباشد. برای نتیجه، تاریخ و وضعیت شواهد بنویسید؛ credential/token و دادهٔ خصوصی هرگز در repo ذخیره نشود.
- اگر memory قدیمی با کد/خروجی جدید تعارض داشت، کد و نتیجهٔ تازه مرجع است؛ سند را اصلاح و تفاوت را به‌روشنی ثبت کنید.

## Git و تحویل

- همهٔ تغییرات فقط روی شاخهٔ جاریِ ثابت `arena/76a3226d-kimia-engine` انجام شوند.
- چون ورک‌تری ممکن است تغییرات پیشین کاربر را داشته باشد، پیش از commit diff را فایل‌به‌فایل بررسی و scope را از تغییرات قدیمی جدا کنید؛ فایل‌های مرتبطِ قبلی را دور نریزید.
- milestone ناتمام یا WebGL تأییدنشده را commit/push‌شده جلوه ندهید. وقتی معیار milestone واقعاً پاس شد، طبق دستور پروژه روی همین شاخه commit و push کنید؛ هرگز به شاخهٔ دیگری push نکنید.
