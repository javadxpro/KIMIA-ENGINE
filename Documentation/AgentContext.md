# زمینهٔ پایدار کار روی KIMIA-ENGINE

این سند خلاصهٔ عملی برای ادامهٔ کار در نشست‌های بعد است؛ اسناد تخصصی و سورس مرجع نهایی‌اند. برای روش اجرا به [مهارت عامل](../skills/kimia-engine-dev/SKILL.md) مراجعه کنید.

## قرارداد همکاری

- پاسخ و مستندات تعاملی با کاربر فارسی باشند.
- فقط روی شاخهٔ ثابت `arena/76a3226d-kimia-engine` کار کنید؛ تغییر شاخه، rename، یا push به شاخهٔ دیگر ممنوع است.
- ورک‌تری ممکن است از قبل تغییرات گستردهٔ کاربر داشته باشد. پیش از اقدام، `git status --short` را بررسی کنید؛ reset/clean/stash، بازنویسی کور، force push و حذف فایل‌های نامرتبط ممنوع. محتوای tracked و untracked را حفظ کنید.
- milestone فقط پس از رسیدن به معیار پذیرش و اعتبارسنجی واقعی commit/push می‌شود. در حال حاضر فاز WebGL بسته نشده و build/run واقعی WASM ثابت نشده است.
- تستی که اجرا نشده را موفق گزارش نکنید. «سورس وجود دارد»، «تست بومی سبز است» و «روی WebGL/دستگاه هدف اجرا شد» ادعاهای جدا هستند.
- خروجی موردنظر کاربر: بستهٔ وب static (HTML/JS/WASM/data) برای مرورگر WebGL2 تا روی Android و Windows بدون APK/EXE اجرا شود. build بسته یک‌باره با Emscripten است؛ بازیکن مرورگر + HTTP(S)/localhost نیاز دارد. ZIP ساخته نشود؛ پوشه و tar.gz قابل تحویل است.
- ZIP خروجی نهایی نسازید. آرشیو کامل IFS در workspace حاضر نیست؛ دارایی‌های منتخب موجود در repo را حفظ کنید.
- کاربر می‌گوید دارایی‌ها را خودش ساخته یا از منابع رایگان گرفته و FBXها Mixamo هستند. این گفته را لحاظ کنید، اما هنگام بازتوزیع، فایل‌ها/مجوزهای هر منبع را با دقت ثبت کنید؛ ادعای کلی مجوز رسمی هر فایل را ثابت نمی‌کند.

## وضعیت فنی ثبت‌شده — 2026-10-28

### اعتبارسنجی

- خط پایه و سپس دروازهٔ کامل پس از اصلاح AssetManager اجرا شد:
  `PATH=/tmp/kimia-toolchain-venv/bin:$PATH bash Tools/run_tests.sh -j 2`
- آخرین gate کامل: Release، `-Werror`, صفر warning، C++ suite **652/652** و KGL suite **9/9**. `cmake --build build --target check` و `Tools/run_tests.sh` مستقیم KGL را اجرا کردند. CTest registration حذف شده و دیگر مسیر آزمون پروژه نیست.
- KGL frontend و test runner در `Engine/KGL` بومی C++ هستند؛ `Tools/kimiac.py` و `Tests/test_kimiac.py` حذف شدند. Test DSL runner در `Tools/run_tests.sh` و target `check` مسیر اصلی است.
- Touch joystick Node tests، package fixture و artifact checker نیز درون suite KGL اجرا و سبز شدند.
- Native CMake، `Examples/WebGLApp.cpp` را به‌دلیل نبود Emscripten کامپایل نمی‌کند. Build em++ واقعی و smoke مرورگر/دستگاه تأییدنشده است.
- configure آزمایشی native با `-DEMSCRIPTEN=ON` link lines هر دو target WebGL را بررسی کرد تا جفت‌های `--preload-file` حفظ شده باشند؛ این **build/link واقعی با em++ نیست**.
- `Worlds/street_iran.kimia` شامل `# env asphalt` است. Native smoke در 2026-10-28 نشان داد `/stats`: PLAY, StreetIran, asphalt, 33 objects؛ `/frame.jpg` HTTP 200 و JPEG معتبر 9,419 B. اجرای اول clock 2:56 و 0-0 بود؛ اجرای دوم AI از 1-0 در 2:53 به 2-0 در 2:45 رسید. این runtime Native است، نه WebGL؛ کنترل انسانی تا گل/پایان هنوز تأیید نشده.
- پیش‌نمایش قبلی روی پورت 18083 به‌صورت Native streaming اجرا شده بود؛ فریم آن را با اجرای واقعی مرورگر اشتباه نگیرید.

### WebGL: کارِ باز و عیب‌یابی Termux

- `kimia_webgl_light_demo` در CMake برای صفحهٔ جداگانهٔ «فوتبال خیابونی ایران» اضافه شده است؛ صفحه از `Worlds/street_iran.kimia` و فایل‌های کم‌حجم world/props/model/animation استفاده می‌کند. حجم فایل‌های منبع preload حدود 5.8 MB ده‌دهی است؛ حجم انتقال فشرده/حافظهٔ runtime اندازه‌گیری نشده.
- Native configure آزمایشی با `EMSCRIPTEN=ON` فقط targetهای CMake را نشان داد؛ **نه Emscripten compile است، نه WASM و نه آزمون مرورگر**.
- Emscripten SDK/Node در sandbox موجود نبودند و دسترسی دانلود از میزبان‌های بیرون از allowlist ممکن نشد. در این وضعیت build WebGL نباید موفق اعلام شود.
- نخستین خطای Termux (`/upstream/...` و Ninja ناموجود) ناشی از `EMSDK` خالی و preset قدیمی با Ninja اجباری بود. در workspace generator اجباری برداشته شده؛ clone Termux ممکن است تغییرات محلی را هنوز نداشته باشد.
- خطای preload واقعی کاربر (`assets/ifs@/assets/ifs`) ناشی از deduplicate شدن گزینه‌های خام تکراری `--preload-file` توسط CMake بود. در workspace هر جفت به گروه مستقل `SHELL:` تبدیل شد؛ configure آزمایشی native نشان داد link line هر دو target پرچم‌ها را حفظ می‌کند؛ این link با em++ نیست.
- 2026-10-28: کاربر CMake configure موفق در `/root/KIMIA-ENGINE` گزارش کرد، سپس build به دلیل اختلاف checkout با remote متوقف شد. تغییرات WebGL و package از آن مرحله در commit `2727e43` به شاخه push شده‌اند؛ این نوبت تغییر native KGL/test runner را همسو و push خواهد کرد.
- یک گزارش قدیمی‌تر تکرار خطای `/upstream/...` داشت؛ گزارش تازه‌تر نشان می‌دهد این بخش با فعال‌شدن SDK در Debian حل شده و اکنون toolchain به `/root/emsdk/...` می‌رسد.
- 2026-10-28: GitHub Actions بررسی شد. فایل‌های workflow در branch فعلی پسوند `.disabled` دارند. تلاش dispatch روی همین branch با HTTP 403 `Resource not accessible by integration` رد شد؛ اتصال gh دارد، اما این session مجوز dispatch ندارد؛ اگر کاربر بخواهد ادامه دهد، reconnect GitHub لازم است. آخرین CI موفق WebAssembly مربوط به branch قدیمی `arena/01a0c3a7-kimia-engine`, commit `b7f9044` در 2026-09-24 است؛ runner در آن اجرا emsdk 3.1.61 نصب و build را گذراند، اما artifact فقط `wasm-build-log` (حدود 1.5 KB) بود، نه SDK/binary. دریافت artifact به میزبان blob خارج از allowlist sandbox هم EOF داد. این run قدیمی کد فعلی را نمی‌آزماید. `gh workflow list` وضعیت global را active نشان می‌دهد، اما YAML در branch فعلی موجود نیست.
- در Termux باید SDK را در همان shell فعال کرد (مثلاً `source ~/emsdk/emsdk_env.sh` اگر مسیر واقعی همین است)، سپس بررسی کرد:
  `test -f "$EMSDK/upstream/emscripten/cmake/Modules/Platform/Emscripten.cmake"`, `command -v emcc`, `command -v make`.
  اگر make نیست: `pkg install make`. سپس از ریشهٔ repo:
  `cmake --fresh --preset webgl-release`
  `cmake --build --preset webgl-release --parallel 2`
- preset build اصلی `kimia_webgl` را هدف می‌گیرد؛ target سبک جداگانه:
  `cmake --build --preset webgl-release --target kimia_webgl_light_demo --parallel 2`
- پس از build باید خروجی را از HTTP(S) در مرورگر واقعی اجرا کرد، world/controls/console و preload را بررسی و نتایج را ثبت کرد. جزئیات در [WebGL.md](WebGL.md) است.

### تنظیم خودکار مدل‌ها

- `Engine/World/*AssetScan*` اسکن عمیق محلی و پیشنهاد کلیپ بر پایهٔ هم‌پوشانی استخوان‌ها، آستانهٔ coverage و confidence دارد.
- `World` و Studio API/UI به preview/apply/reject/undo وصل‌اند؛ اعمال با تأیید کاربر است، scale متناسب با ارتفاع ۱٫۶۵m اعمال می‌شود و undo در برابر تغییر دستی محافظت شده.
- ریشهٔ AssetManager برای import directory تنظیم شده؛ این علت شکست تست نخستین auto-setup بود.
- تست متمرکز setup بعد از اصلاح پاس شد و در اجرای کامل بعدی CTest ۳/۳ سبز شد. UI را در مرورگر مستقل، Emscripten، یا pipelineهای ثالث هنوز ادعا/تأیید نکنید.
- شرح الگوریتم و محدودیت‌ها در [Assets.md](Assets.md) است.

## KGL — native frontend و test runner (2026-10-28)

- KGL frontend اکنون C++ در `Engine/KGL/` است. Manifest parser/validator، `WorldIO` integration، asset path validation و diagnostic line/column دارد. Python KGL frontend حذف شده.
- Native CLI: `build/bin/kimia_kgl validate Games/street_iran.kgame --root .` و `build/bin/kimia_kgl test Tests/engine.kgltest --root . --build-dir build`.
- `.kgltest` با `exec`, `requires`, `expect-exit` test suiteها را serial اجرا می‌کند. `Tools/run_tests.sh` و CMake target `check` از KGL استفاده می‌کنند؛ CTest حذف شده است.
- آخرین اجرا: Release `-Werror`, صفر warning، C++ **652/652**, KGL suite **9/9**.
- فعلاً manifest فقط `web` و Street Iran را می‌پذیرد؛ test runner process-based است و هنوز timeout, parallel, JUnit/JSON report یا environment isolation ندارد. `.kgltest` trusted developer code است و sandbox نیست.
- Full gameplay language design و گام‌های آتی در `Documentation/GameLanguage.md`; gameplay scripting و game compiler کامل هنوز پیاده‌سازی نشده‌اند. Emscripten build از این محیط تأیید نشده.

## توسعهٔ موتور — joystick لمسی WebGL (2026-10-28)

- `Web/webgl-shell.html` اکنون d-pad را با radial analog stick جایگزین می‌کند؛ deadzone، radial clamp، pointer capture، pointer cancel و window blur neutralization در `Web/touch-stick.js` هستند.
- Bridge `kimiaWebMove(float x,float y)` در `Examples/WebGLApp.cpp` axes سمت `InputState::GamepadAxis::{LeftX,LeftY}` را set می‌کند؛ همان `InputRouter` و مسیر native gamepad مصرف می‌شوند. action buttons فعلی (پرش، دویدن، دریبل، پاس و دو حرکت نمایشی) حفظ شده‌اند.
- `Tests/WebGLTouchStickTests.cjs` ریاضی و pointer ownership/release/blur را می‌آزماید. CMake copy/link deps، artifact checker و package script هم `touch-stick.js` را در خروجی لازم دارند.
- تست‌های Node پاس شده و KGL suite **9/9** سبز است؛ build واقعی em++ و Android browser هنوز اجرا نشده.

## نقشهٔ فایل‌ها و مرجع حقیقت

- `ROADMAP.md`: ترتیب فازها و معیارهای پذیرش. خروجی cross-platform وب هدف فعال است؛ فاز تحویل تا build/runtime مرورگر Android و Windows باز می‌ماند.
- `DEMO_WORKLOG.md`: تاریخچهٔ وظایف روزانه/تصمیم‌ها؛ بخشی از checklist ابتدایی آن snapshot تاریخی است، نه وضعیت فعلی. آخرین گام‌ها را در انتهای همین فایل بیفزایید.
- `Documentation/StreetIran.md`, `Documentation/KoocheAbuzar.md`: محتوای دو world دمو.
- `Documentation/Assets.md`: دارایی‌ها، اسکن، پیشنهاد و setup/undo مدل.
- `Documentation/WebGL.md`: پیش‌نیازها، presetها، اجرا و محدودیت‌های WebGL.
- `Worlds/street_iran.kimia`: world دمو؛ environment آن با `# env asphalt` مشخص شده.
- `Tests/src/StudioTests.cpp`, `Tests/src/InputTests.cpp`, `Tests/src/WorldAiTests.cpp`: تست‌های setup مدل، undo، asset scanning و environment world.
- `CMakePresets.json`, `CMakeLists.txt`, `Examples/WebGLApp.cpp`: preset و entry pointهای مرورگر/دموی سبک.
- `Engine/KGL/`, `Tools/src/kimia_kgl.cpp`, `Tests/engine.kgltest`, `Tests/kgl_parser_smoke.kgltest`, `Tests/src/KGLTests.cpp`: native manifest parser, process test runner, sample suite and C++ tests. CTest has been removed from the project's test entry points.
- `Tools/check_world_assets.py`: standalone Python gate, called from KGL suite; checks 30 world-file references. KGL's own validator uses WorldIO and checks parsed file assets in C++.
- `Tools/check_webgl_artifacts.py`, `Tools/package_street_web_release.sh`, `Tests/test_webgl_artifact_checker.py`, `Tests/test_package_street_web_release.py`: checker and folder + `.tar.gz` packager for static web; KGL suite runs fixture tests but they don't prove Emscripten/browser runtime.
- `Engine/World/include/kimia/AssetScan.h`, `Engine/World/src/AssetScan.cpp`: سامانهٔ اسکن و پیشنهاد دارایی.

## یادداشت حفاظت از زمینه

پیش از افزودن جزئیات جدید، این سند و فایل‌های تخصصی را جستجو کنید تا اطلاعات تکراری نشود. نتیجهٔ جدید را با تاریخ و برچسب «آزموده»، «مشاهده‌شده»، «پیاده‌سازی‌شده ولی آزمون‌نشده» یا «مانع محیطی» نگه دارید. هیچ credential، token یا دادهٔ شخصی را در اسناد مخزن ننویسید.
