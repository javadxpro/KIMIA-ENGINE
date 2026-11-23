# زمینهٔ پایدار کار روی KIMIA-ENGINE

این سند خلاصهٔ عملی برای ادامهٔ کار در نشست‌های بعد است؛ اسناد تخصصی و سورس مرجع نهایی‌اند. برای روش اجرا به [مهارت عامل](../skills/kimia-engine-dev/SKILL.md) مراجعه کنید.

## قرارداد همکاری

- پاسخ و مستندات تعاملی با کاربر فارسی باشند.
- **شاخه همان چیزی است که محیط نشست تعیین می‌کند.** پیش از هر کاری `git rev-parse --abbrev-ref HEAD` را بخوان و همان را مرجع بگیر؛ نام شاخه در اسناد قدیمی (مثلاً `arena/76a3226d-kimia-engine`) برای *تاریخ* نوشته شده، نه برای دستور. تغییر شاخه، rename، checkout به شاخهٔ دیگر و push به شاخهٔ دیگر ممنوع است؛ اگر شاخهٔ جاری با انتظار کاربر فرق داشت، سؤال شود نه اینکه خودسرانه جابه‌جا شوی.
- ورک‌تری ممکن است از قبل تغییرات گستردهٔ کاربر داشته باشد. پیش از اقدام، `git status --short` را بررسی کنید؛ reset/clean/stash، بازنویسی کور، force push و حذف فایل‌های نامرتبط ممنوع. محتوای tracked و untracked را حفظ کنید.
- milestone فقط پس از رسیدن به معیار پذیرش و اعتبارسنجی واقعی commit/push می‌شود. در حال حاضر فاز WebGL بسته نشده و build/run واقعی WASM ثابت نشده است؛ ترتیب و معیارها در `Documentation/KimiaRoadmap.md` است.
- تستی که اجرا نشده را موفق گزارش نکنید. «سورس وجود دارد»، «تست بومی سبز است» و «روی WebGL/دستگاه هدف اجرا شد» ادعاهای جدا هستند.
- **هدف تاریخیِ فاز وب (مربوط به همان فاز است، نه دامنهٔ امروزِ موتور):** «بستهٔ وب static (HTML/JS/WASM/data) برای مرورگر WebGL2 تا روی Android و Windows بدون APK/EXE اجرا شود». آن فاز هنوز بسته نشده، ولی موتور امروز چهار خروجی را *معیار* می‌گیرد (`deb`، `apk`، `html`، `exe` — گام ۷ `KimiaRoadmap.md`)، پس این خط را بهانهٔ کوچک‌کردن دامنه یا سبزکردن «وب» نکن. ZIP ساخته نشود؛ پوشه و `tar.gz` قابل تحویل است.
- ZIP خروجی نهایی نسازید. پک کامل IFS را با `Tools/fetch_ifs_assets.py` در پوشه‌ای جدا و خارج از مخزن موتور دریافت کنید؛ نسخهٔ `/tmp/kimia-ifs-verified` موقتی است و پایداری ندارد. دارایی‌های منتخب موجود در repo را حفظ کنید.
- طبق تصمیم کاربر، KIMIA: Game Space در همین پروژه به‌عنوان فضای اجرای مجزا ساخته شود؛ جوی‌استیک/دکمه‌ها متعلق به فضای بازی هستند، نه Play ویرایشگر. ساخت آن و مونتاژ نسخهٔ کامل IFS هنوز باز است.
- کاربر می‌گوید دارایی‌ها را خودش ساخته یا از منابع رایگان گرفته و FBXها Mixamo هستند. این گفته را لحاظ کنید، اما هنگام بازتوزیع، فایل‌ها/مجوزهای هر منبع را با دقت ثبت کنید؛ ادعای کلی مجوز رسمی هر فایل را ثابت نمی‌کند.

## وضعیت فنی ثبت‌شده — 2026-10-28

### IFS و بهینه‌سازی — آخرین گام

- دریافت کامل IFS با `Tools/fetch_ifs_assets.py` در `/tmp/kimia-ifs-verified` موفق بود؛ هر ۴۳۸ blob با manifest تأیید شد. مسیر موقتی است و فایل خام در Git نیست؛ برای دریافت پایدار مسیر دیگری خارج از مخزن انتخاب شود.
- بهینه‌ساز PNG/JPEG و OGG Vorbis ساخته شد؛ بهینه‌سازی مش/انیمیشن هنوز وجود ندارد. ۱۹ تصویر و ۴۲ صدا به‌ترتیب ۴۸٫۱٪ و ۷۹٫۵٪ کوچک‌تر شدند؛ خروجی‌ها و کیفیت شنیداری/دیداری هنوز به بازی کامل متصل و روی دستگاه تأیید نشده‌اند. `Documentation/IFS.md` جزئیات را ثبت می‌کند.
- آخرین gate با FFmpeg موقتی در PATH: Release `-Werror`، صفر warning، شمارندهٔ C++ **646/646** و KTests **12/12**؛ دو تست EGL/OpenGL درون C++ به‌علت driver غایب skip شدند. ابزار `emcc` و مرورگر واقعی موجود نیستند.
- استخراج تکسچر تعبیه‌شدهٔ FBX اکنون فایل متفاوت موجود را بازنویسی نمی‌کند و فایل یکسان را reuse می‌کند؛ Alex و map2H از نظر بارگذاری اولیه بررسی شده‌اند، نه بهینه‌سازی و رندر نهایی.
- preload موبایل Kooche در CMake به variantهای تکسچر نگاشت شده؛ فقط بررسی ایستا/configure بومی انجام شده، نه build/run واقعی WebGL.

### اعتبارسنجی

- خط پایه و سپس دروازهٔ کامل پس از اصلاح AssetManager اجرا شد:
  `PATH=/tmp/kimia-toolchain-venv/bin:$PATH bash Tools/run_tests.sh -j 2`

  (آن `PATH` مربوط به **همان** نشست و همان سندباکس بود؛ `/tmp` و `~/.local` در snapshot نمی‌مانند. هر نشست اول `command -v cmake ninja` را بزند و اگر نبود، ابزار را تازه نصب کند — مسیر یک نشست را دائمی فرض نکن.)
- پس از جداسازی ابزار KTests: Release، `-Werror`, صفر warning، C++ suite **644/644** و KTests suite **8/8**. CTest registration حذف شده است. سه variant موبایل تکسچر IFS اکنون ساخته شده و به preload کوی ابوذر نگاشت شده‌اند؛ build واقعی WebGL هنوز تأیید نشده است.
- KGL زبان manifest/suite است؛ ابزار جداگانهٔ `KTests` فایل `.kgltest` را اجرا می‌کند. Suite پروژه شامل آزمون‌های engine و ابزارهای مرتبط است و KGL/KTests را subject تحت آزمون خود قرار نمی‌دهد.
- Touch joystick Node tests، package fixture و artifact checker هم از طریق KTests اجرا می‌شوند.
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

## KGL language و KTests runner (2026-10-28)

- KGL frontend بومی C++ در `Engine/KGL/` است. Manifest parser/validator، `WorldIO` integration، asset path validation و diagnostic line/column دارد. Python frontend حذف شده.
- `build/bin/kimia_kgl validate Games/street_iran.kgame --root .` فرمان validator زبان است.
- ابزار مستقل `build/bin/KTests run Tests/engine.kgltest --root . --build-dir build` فایل suite نوشته‌شده با نحو KGL را اجرا می‌کند. `Tools/run_tests.sh` و CMake target `check` از KTests استفاده می‌کنند؛ CTest حذف شده است.
- suite پروژه KGL parser, KGL validator یا خود KTests را تست نمی‌کند؛ شامل engine/JS/Python و ابزارهای محصول است.
- KTests process-based است و timeout, parallel, JUnit/JSON report یا environment isolation ندارد. `.kgltest` trusted developer code است و sandbox نیست.
- Full gameplay language design و گام‌های آتی در `Documentation/GameLanguage.md`; gameplay scripting و game compiler کامل هنوز پیاده‌سازی نشده‌اند. Emscripten build از این محیط تأیید نشده.

## توسعهٔ موتور — joystick لمسی WebGL (2026-10-28)

- `Web/webgl-shell.html` اکنون d-pad را با radial analog stick جایگزین می‌کند؛ deadzone، radial clamp، pointer capture، pointer cancel و window blur neutralization در `Web/touch-stick.js` هستند.
- Bridge `kimiaWebMove(float x,float y)` در `Examples/WebGLApp.cpp` axes سمت `InputState::GamepadAxis::{LeftX,LeftY}` را set می‌کند؛ همان `InputRouter` و مسیر native gamepad مصرف می‌شوند. action buttons فعلی (پرش، دویدن، دریبل، پاس و دو حرکت نمایشی) حفظ شده‌اند.
- `Tests/WebGLTouchStickTests.cjs` ریاضی و pointer ownership/release/blur را می‌آزماید. CMake copy/link deps، artifact checker و package script هم `touch-stick.js` را در خروجی لازم دارند.
- تست‌های Node از طریق KTests اجرا می‌شوند؛ build واقعی em++ و Android browser هنوز اجرا نشده.

## نقشهٔ فایل‌ها و مرجع حقیقت

- `Documentation/LifeRoadmap.md`: **مرجعِ ترتیب فازها و پروژه‌ها** (نقشۀ شخصی حامد، دست‌نخورده؛ ترتیبش بدون اجازه عوض نمی‌شود و پروژه‌های مستقل بدون اجازه ادغام نمی‌شوند).
- `Documentation/KimiaRoadmap.md`: ترتیبِ کارِ فنیِ داخلِ فاز اول، پروژهٔ ۱ (KIMIA) — هر گام با «خطِ نقل‌شدۀ ضرورت» از نقشۀ زندگی و با معیار خروجِ اندازه‌گیری‌شدنی؛ بخش «وارد این نقشه نشده» همان جاست که «جذاب بودن» رد می‌شود.
- `ROADMAP.md`: نقشۀ فنیِ **قدیمِ** مخزن؛ خوانده می‌شود، ولی مرجع ترتیب نیست (مرجع، دو خط بالا). خروجی cross-platform وب هدف فعال بود؛ فاز تحویل تا build/runtime مرورگر Android و Windows باز می‌ماند.
- `DEMO_WORKLOG.md`: تاریخچهٔ وظایف روزانه/تصمیم‌ها؛ بخشی از checklist ابتدایی آن snapshot تاریخی است، نه وضعیت فعلی. آخرین گام‌ها را در انتهای همین فایل بیفزایید.
- `Documentation/StreetIran.md`, `Documentation/KoocheAbuzar.md`: محتوای دو world دمو.
- `Documentation/Assets.md`: دارایی‌ها، اسکن، پیشنهاد و setup/undo مدل.
- `Documentation/WebGL.md`: پیش‌نیازها، presetها، اجرا و محدودیت‌های WebGL.
- `Worlds/street_iran.kimia`: world دمو؛ environment آن با `# env asphalt` مشخص شده.
- `Tests/src/StudioTests.cpp`, `Tests/src/InputTests.cpp`, `Tests/src/WorldAiTests.cpp`: تست‌های setup مدل، undo، asset scanning و environment world.
- `CMakePresets.json`, `CMakeLists.txt`, `Examples/WebGLApp.cpp`: preset و entry pointهای مرورگر/دموی سبک.
- `CMakeLists.txt` (بخش install/CPack) + `cmake/kimia.desktop.in`: چیدمان نصب. `KIMIA_INSTALL_FHS=OFF` چیدمان کنار-باینری (مسیر دو بستۀ‌بند و تست‌ها) و `ON` چیدمان `/usr/bin` + `/usr/share/kimia` + ورودی منو؛ درخت دوم بی‌SDL2 configure نمی‌شود. presetها: `linux-deb` (configure/build) و `deb` (package).
- `Tools/check_release_versions.py`: هم‌خوانی شمارۀ نسخه در چهار جا + قرارداد بستۀ‌بندی؛ از `Tests/engine.kgltest` اجرا می‌شود، پس هر دروازۀ محلی هم آن را می‌بیند.
- `Tools/run_tests.sh`, `Tools/package_release.sh`, `Tools/package_pc_release.ps1`: به‌ترتیب دروازۀ لینوکسی/ترماکس، بستۀ آفلاین `tar.gz`، و بستۀ ویندوز (فقط روی ویندوز). لاگ هر درخت داخل همان درخت: `<build>/configure.log` و `<build>/build.log`.
- `Engine/KGL/`, `Tools/src/kimia_kgl.cpp`, `Tools/src/kimia_ktests.cpp`, `Tests/engine.kgltest`: native KGL manifest validator, separate KTests process runner, and project suite in KGL syntax. CTest is removed.
- `Tools/check_world_assets.py`: standalone Python gate, called from KTests suite; checks 30 world-file references. `kimia_kgl validate` uses WorldIO and checks parsed file assets in C++.
- `Tools/check_webgl_artifacts.py`, `Tools/package_street_web_release.sh`, `Tests/test_webgl_artifact_checker.py`, `Tests/test_package_street_web_release.py`: checker and folder + `.tar.gz` packager for static web; KTests runs fixture checks, not Emscripten/browser runtime.
- `Engine/World/include/kimia/AssetScan.h`, `Engine/World/src/AssetScan.cpp`: سامانهٔ اسکن و پیشنهاد دارایی.

## یادداشت حفاظت از زمینه

پیش از افزودن جزئیات جدید، این سند و فایل‌های تخصصی را جستجو کنید تا اطلاعات تکراری نشود. نتیجهٔ جدید را با تاریخ و برچسب «آزموده»، «مشاهده‌شده»، «پیاده‌سازی‌شده ولی آزمون‌نشده» یا «مانع محیطی» نگه دارید. هیچ credential، token یا دادهٔ شخصی را در اسناد مخزن ننویسید.


## وضعیت ثبت‌شده — 2026-11-14 (موتور 0.42.2)

- دروازۀ آخر، همین باکس: `cmake --preset linux-release` و `cmake --preset linux-deb` هر دو با صفر warningِ configure، ساخت `-Werror` با **صفر warning**، `kimia_tests` **720/720**، `KTests run Tests/engine.kgltest` **26 سبز / 1 پرش** (پرید: مسیر GL روی باکس بی‌GL). `Tools/run_tests.sh --debug/--sanitize/--tsan` همان روز نصفه‌کاره ماند (ریستِ سندباکس) — سبز گزارش نشده‌اند.
- قابلیت تازه: **تماس فیزیکی نفر‌به‌نفر** (`contact on` در پروفایل، `CharacterMotion::Physics`، جرم از جثه، `knock`/`stagger`)؛ سند: `Physics.md` (بخش «تماس بازیکن با بازیکن»). قرار داد مهم: `velocity` مال caller، `knock` مال solver، و «نزدیک شدن» از `intended` خوانده می‌شود.
- چهار خروجی: `bash Tools/package_release.sh` ⇒ `release/*.tar.gz`؛ `cmake --preset linux-deb && cmake --build --preset linux-deb && cpack --preset deb` ⇒ `build-deb/kimia_0.42.2_amd64.deb` (پنجرۀ بومی با `--desktop`، `Depends: libstdc++6, libsdl2-2.0-0`). `exe` فقط روی ویندوز با `Tools/package_pc_release.ps1`؛ `html` با `cmake --preset webgl-release` (Emscripten 3.1.61)؛ `apk` با `gradle 8.7` + NDK 26.3.11579264. **هیچ‌کدام از سه تای آخر روی دستگاه تأیید نشده‌اند** و Actions هم خاموش است.
- `Documentation/KimiaRoadmap.md` = ترتیب کار داخل موتور (ضرورت + معیار خروج برای هر گام). مرجع ترتیب فازها همان `LifeRoadmap.md`؛ `ROADMAP.md` قدیمی است و مرجع نیست.

## وضعیت ثبت‌شده — 2026-11-15 (یک‌دست‌سازی مستندات با کد)

- **چرخش اسناد:** ادعاها به وضعیت `0.42.2` رسیدند و **هیچ قابلیتی به موتور اضافه نشد** (جز یک
  تحملِ مسیر در ابزار، بند آخر). `GameTutorial.md` بازنویسی شد چون دستورش
  (`kimia-publish`، `kimia-editor`، `kimia-cli --validate-*`) وجود نداشت؛ حالا همان
  مسیرهای واقعی را می‌نویسد: `kimia_world` + `/api/publish` + `Tools/package_release.sh`
  + `Tools/kwg_wasm.sh`/`kimia_kwg` (صفحۀ **تک‌فایلی فقط KWG است**؛ صفحۀ Emscripten
  چندفایلی) + `kimia build --format kng`.
- **راستی‌آزمایی‌هایی که سند را عوض کرد، نه کد را:** `SceneIO` v1 تا v3 را می‌خواند و
  کهنه‌ترین نسخۀ بیان‌کننده را می‌نویسد (نه «v1»)؛ `kCharacterStepHeight = 0.35` هست و
  فقط «راه رفتن روی شیب» نیست؛ رستر نرم‌افزاری `cookTorrance` است (نه Lambert)، flat
  سایه می‌زند و shadow map ندارد — پس «فریم بیت‌به‌بیت یکسان در همهٔ backend» ادعای
  اندازه‌گیری‌نشده بود و از `Pbr.h` هم برداشته شد؛ `weather` = باران/خیسی است و `wind`
  کلید جدا دارد؛ `camera` فقط `orbit|chase|broadcast`؛ `jump` ارتفاعِ اوج است نه شتاب؛
  منطق فایلِ جدا ندارد (`# rule`/`# if`/`# do` داخل فایل دنیا) و `SHOW`/`END` وجود ندارد؛
  در صفحۀ ویرایشگر **دکمهٔ Publish نیست** (فقط `/api/publish`، قفل‌شده با دو تست در
  `StudioTests.cpp`)؛ `kooche_abuzar.kimia` بی‌تکسچر نیست (۶ ارجاع به سه PNG که tracked‌اند).
- **CI:** `.github/workflows/README.md` بازنویسی شد تا «بایگانی، نه گیتِ امروز» باشد؛
  `GettingStarted.md`/`Android.md` دیگر Actions را «روش پیشنهادی» معرفی نمی‌کنند؛
  تناقض `wasm-smoke` (advisory در برابر gate) در `CI.md` رفع شد — در `ci.yml.disabled`
  هیچ `continue-on-error`ی نیست، ولی هیچ‌چیز اجرا هم نمی‌شود. **Actions روشن نشد.**
- **تغییر رفتاریِ تنها و مستقل:** `Tools/serve_webgl_lan.py` اگر `--build-dir` را همان
  پوشۀ بیلد بدهی، خودش به `bin/` پایین می‌رود (فقط اگر صفحه آنجا باشد). دو case تازه در
  `Tests/test_serve_webgl_lan.py`. **پشت هیچ شمارۀ نسخه‌ای منتشر نشده** — تصمیم bump با
  مالک است. `WebGL.md` هم همه‌جا `out/build/webgl-release/bin/` شد؛ `--build-dir` checker
  و packager از اول همان را می‌دادند.
- **دروازۀ همین نشست (نه عددِ سندِ قبلی):** `bash Tools/run_tests.sh -j 8` ⇒ exit 0،
  `kimia_tests` **۷۲۰/۷۲۰**، `KTests` **۲۶ سبز / ۰ قرمز / ۱ پرش**، `0` خط `warning:`؛
  `check_release_versions.py` **۴۶/۴۶**، `check_world_assets.py` **۶۳ ارجاع در ۶ دنیا**،
  `check_obj_materials.py assets/street` **۸ OBJ**. `asan/tsan/debug` **اجرا نشدند**.
- **باز مانده (تصمیم/کار مالک):** تستِ اختصاصیِ «کلیپ روی بدنۀ فیزیکی پخش می‌ماند»
  نوشته نشده؛ تکلیف حق بازتوزیع سه تکسچر IFS قبل از انتشار عمومی؛ گام ۱ نقشه (جرم
  توپ/جعبه — با تنشِ «پیش‌فرض ۱٫۰» که در گام نوشته شده)؛ اجرای دستگاه‌ها؛ و نسخۀ
  درایوِ «اسناد/».


## وضعیت تازه — 2026-11-15، موتور 0.43.0

- شاخهٔ مبدأ تا `b29ed39` دریافت و کامل ادغام شد؛ نام شاخهٔ کار همچنان از محیط
  نشست خوانده می‌شود. گام ۱ `KimiaRoadmap.md` در سطح بومی پذیرفته شد؛ گام بعد
  همان گام ۲ (قدرت اختصاصی AI و خواندن تماس) است، نه تغییر مسیر پروژه.
- `massKg()` توپ و جعبه با فرمول حجم و چگالی، تقدم جرم مثبت دستی و فعال‌سازی
  صریح `mass=0, density>0` وجود دارد. چگالی حذف‌شده صفر، پس فایل‌ها و جرم‌های
  قبلی حفظ شده‌اند. `density <ball> <crate>` روی پروفایل فقط بدنه‌های نام‌محور را
  تنظیم می‌کند؛ کامپوننت مستقل است. `density` روی BodyComponent نیز ذخیره می‌شود.
- SceneIO تا v4 می‌خواند. تنها صحنه/دنیای استفاده‌کننده از چگالی v4 می‌نویسد؛
  دنیای دارای چگالی پروفایل هم نسخه را بالا می‌برد تا موتور قدیمی آن را رد کند.
- دروازهٔ Release این نشست: ۷۳۳/۷۳۳ در شمارندهٔ C++ (۳ skip داخلی GL به‌علت
  نبود driver)، KTests برابر ۲۷ موفق، صفر شکست و صفر skip در سطح runner، صفر
  warning ساخت. قبل از تغییر ۷۲۰/۷۲۰ و همان ۲۷ case بود. FFmpeg موقت در PATH بود.
- شوت مرجع گلف عوض نشد (ورود گام ۲۱۴، یک ضربه)؛ اعداد و روش در `Perf.md`.
  این نتیجه تأیید Windows/APK/WASM یا نمایشگر واقعی نیست.

اعتبارسنجی تکمیلی همان گام: `bash Tools/run_tests.sh --sanitize -j 2` نیز
با ASan+UBSan موفق شد: شمارندهٔ C++ برابر ۷۳۳/۷۳۳ (۳ skip داخلی GL)، KTests
۲۷ موفق، صفر شکست، صفر warning ساخت و بدون گزارش sanitizer. TSan اجرا نشد.

## کارِ باز گام ۲ — 2026-11-15

زیرساخت runtime قدرت اختصاصی AI اضافه شده، ولی گام ۲ هنوز پذیرفته نشده است:
`setCharacterAiPower(id,power)` ضریب محدود [0,1] را اعتبارسنجی می‌کند؛ مقدار
حذف‌شده ۱ است و در مهارت پروفایل ضرب می‌شود. حرکت و تصمیم پاس/شوت و لمس توپ
در Ai.cpp آن را می‌خوانند. `randomizeCharacterAiPower(seed)` با hash عدد صحیح
روی seed و ID، مقدار دقیق دودویی [0.5,1) می‌سازد؛ توزیع استاندارد کتابخانه‌ای
و ساعت سیستم استفاده نمی‌شود. create/load دنیا ضرایب runtime را پاک می‌کند.
این API هنوز persistence ندارد و اجرای آن خودکار نیست؛ Arena.cpp نیز هنوز
مهارت جهانی دارد. کامپوننت شخصیت، seed ذخیره‌شونده و اتصال داور/تکل به
`nudgeCharacter()` و دریل رهاشدن توپ برای بستن این گام باقی‌اند.

اعتبارسنجی همین زیرگام: `bash Tools/run_tests.sh -j 2`، Release با -Werror،
صفر warning، ۷۳۶/۷۳۶ در شمارنده C++ (۳ skip داخلی GL)، KTests برابر ۲۶ موفق،
صفر شکست و ۱ skip صوت به‌علت FFmpeg غایب. سه تست `world_ai_power` اعتبارسنجی،
تفاوت حرکت واقعی و برابری دقیق مختصات دو اجرای seed یکسان در ۲۴۰ گام را
می‌سنجند. این نتیجه تضمین دترمینیسم میان معماری‌های متفاوت نیست.
نسخه و milestone تا تکمیل معیار خروج گام ۲ تغییر نکرده‌اند.


### ادامهٔ گام ۲ — کامپوننت و seed (2026-11-15، هنوز باز)

- `CharacterAiComponent::power` و توکن `ai-power` در SceneIO v5 اضافه شدند.
  این داده پایهٔ نقش Player/Keeper/Squad است؛ override اختصاصی runtime مقدم
  است. مقدار حذف‌شده ۱ و بازه [0,1] است. دخالت در Arena نیز به دقت نشانه‌گیری وصل شد.
- `ai-seed <u32>` اختیاری در پروفایل/دنیا ذخیره می‌شود؛ در آغاز PLAY و **پس از
  spawnSquads** قدرت‌های بدون مقدار صریح بازتولید می‌شوند. seed صفر تست شده؛
  seed نامعتبر به‌صورت اتمی رد می‌شود. نسخهٔ world دارای seed حتماً v5 است و
  چگالی پروفایل اجازهٔ downgrade آن به v4 ندارد.
- پنج تست تازه برای roundtrip، دادهٔ خراب، حفظ header، seed صفر و نقش صریح/
  تقدم override اضافه شد. دروازهٔ Release با -j2 و -Werror موفق: ۷۴۱/۷۴۱ در
  شمارنده C++ (۳ skip داخلی GL)، KTests ۲۶ موفق/صفر شکست/۱ skip صوت به‌علت
  نبود FFmpeg، صفر warning. ASan و دستگاه‌ها این نوبت اجرا نشدند.
- گام ۲ هنوز پذیرفته نشده: اتصال داور/تکل به nudgeCharacter و دریل عدددار
  رهاشدن توپ، ذخیرهٔ overrideهای اختصاصی و پایداری هویت در kickoffهای بعدی
  باقی‌اند (hash فعلی بر ID runtime است). نسخهٔ موتور و milestone تا پذیرش
  کامل تغییر نکرده‌اند؛ دادهٔ فرمت v5 بخشی از کارِ باز است، نه انتشار نهایی.


## جمع‌بندی تازه — 2026-11-15، 0.44.0

- گام ۲ AI در سطح بومی بسته شد: قدرت اختصاصی/پایهٔ نقش، seed، persistence و
  شناسهٔ تیم/جایگاه به‌جای ID solver؛ ثبات پس از گل/kickoff تست شده است.
  داور و AI به مسیر challengeCharacter → nudgeCharacter متصل‌اند؛ دریبل در
  stagger قطع می‌شود. دریل با حمل واقعی توپ و عددهای دقیق در Perf.md ثبت شد.
- Release: ۷۴۵/۷۴۵ در شمارندهٔ C++ (۳ skip داخلی GL)، KTests: ۲۷ موفق، صفر شکست،
  ۱ skip صوت به‌علت FFmpeg غایب؛ صفر warning. پنج تست مونتاژ IFS در suite اضافه شد.
- دستور تازهٔ مالک، اولویت بعدی را نسخهٔ کامل فوتبال با **تمام** IFS تعیین کرد.
  کل ۴۳۸ فایل/۹۷۹٬۲۱۳٬۸۵۵ بایت دریافت و پیش/پس از کپی hash-check شد؛ فایل بزرگ
  وارد Git نشد. ساخت تکرارپذیر و محدودیت‌ها در Games/street_iran_full/README.md.
- مونتاژ بومی ۶v۶ با ۱۲ مدل، انیمیشن، نقشهٔ اول، دروازه، تکسچر توپ و صدای رویداد
  ساخته و به PLAY رسید؛ ۱۳۱ ارجاع asset موجودند. این **بازی نهایی کامل نیست**:
  منوی نقشه/موسیقی، چرخهٔ موسیقی، داور/کلیپ‌های جایگزین، برخورد دقیق اسکن، بازبینی
  دیداری/شنیداری و دستگاه‌ها هنوز بازند. همهٔ فایل‌های خام حاضرند، اما همهٔ مصرف‌ها
  نهایی نیستند. این نکته را در گزارش بعدی پنهان نکنید.
- اشکال واقعی FBX شناسایی و اصلاح شد: واحد اسکلت روی rootِ حذف‌شده مانده بود؛
  واحدها اکنون مترند. همهٔ meshهای skinned یک شخصیت وارد می‌شوند، نه تنها کفش/سر.
  retarget نسبت به rest و texture شخصیت‌های posed نیز اصلاح شد.
- کد و دارایی خروجی زیر build/ مشتق‌شده و موقت‌اند؛ source pack در
  /home/user/IFS-assets-complete نیز ممکن است در محیط تازه نماند. ابزارهای tracked
  و manifest راه بازسازی‌اند. هیچ APK/WASM/EXE یا دستگاه واقعی تأیید نشده است.


اعتبارسنجی تکمیلی 0.44.0: دروازهٔ `--sanitize -j 2` نیز با ASan+UBSan موفق
شد؛ ۷۴۵/۷۴۵ در شمارندهٔ C++ (۳ skip داخلی GL)، KTests: ۲۷ موفق، صفر شکست،
۱ skip صوت به‌علت نبود FFmpeg، صفر warning ساخت و بدون گزارش sanitizer.
TSan و WASM/APK/EXE و دستگاه واقعی اجرا نشدند.


## آزمون واقعی مسیر انتشار مرورگر — 2026-11-15

دستور آخر مالک: **نقشهٔ راه تغییر نکند؛ کار عملی ادامه یابد.** هیچ Roadmap در
این گام ویرایش نشد. این کار APK نمی‌سازد و معنای native بودن KNG را عوض نمی‌کند.

از npm مجاز، دو بستهٔ نسخه‌قفل‌شدهٔ Lasm برای LLVM و هدرهای Emscripten دریافت
شدند؛ SHA-512 بسته و SHA-256 آرشیو داخلی تأیید شد. نصب SDK کامل ادعا نمی‌شود:
کتابخانه‌های آمادهٔ همراه wasm64 هستند. با هدرها و Clang واقعی، نمونهٔ کوچکِ
بدون libc/libc++ با Vec3 خود موتور به wasm32 کامپایل شد (`-nostdlib`, `-Werror`).
bootstrap بازتولیدپذیر در Tools/fetch_wasm_probe_toolchain.py و hashها در lock
کنار آن است؛ باینری ابزار وارد Git نشد.

نمونهٔ Examples/WasmPortabilityProbe از دو فایل ایستا تشکیل می‌شود؛ C++ شبیه‌سازی
۱۲۰ هرتز و WebGL2 رندر محلی را انجام می‌دهند. تست Node روی WASM واقعی: بدون
import میزبان، حرکت، replay دقیق، محدودسازی ورودی، bounds و reset موفق.
Chromium واقعی 153 از npm و Playwright 1.65.1 اجرا شدند؛ کتابخانه‌های Linux
موردنیاز از همان بستهٔ مرورگر استخراج شدند. با WebGL2/SwiftShader، ورودی راست
X را به 0.11666666666666665 رساند. پس از offline کردن context، tick از 16 به
28 رسید؛ تنها درخواست‌های برنامه HTML و WASM بودند، صفر خطای صفحه. این، streaming
نیست. cold-start آفلاین/PWA، GPU دستگاه، build کامل KIMIA و فوتبال اثبات نشده‌اند.

ساخت کامل موتور هنوز به مسیر سازگار برای libc/libc++، bindings و ports و
بسته‌بندی دارایی نیاز دارد؛ موفقیت نمونهٔ ۷۰۷بایتی را جای آن نگذارید. راهنمای
بازتولید در README نمونه است. دروازهٔ native در این گام دوباره اجرا نشد؛ کد
runtime موتور تغییر نکرد. فایل‌های تولیدی/مرورگر/SDK در build/ موقت و ignoredند.

### 2026-11-15 — actual WebGL engine, beyond the small WASM probe
Pinned source-based bootstrap `Tools/prepare_web_toolchain.py` was executed cleanly;
wasm32 libc/libc++ and the actual 75-step `kimia_webgl` build passed. Browser testing
found/fixed GLSL ES shadow-sampler precision and integer textureSize conversion.
`Tools/check_web_engine_browser.cjs` verifies engine-ready, WebGL2, actual World
player movement and continued movement with network disconnected (zero page
errors; seven static local requests). Independent bootstrap build passed the same
browser test; artifacts total 7,055,361 bytes. Instructions/limits: WebGL.md.
No APK, no roadmap edits. Not full IFS integration or finished football, not a
physical-device test, not KNG-native payload and not offline cold start. Native
test gate was not rerun in this step. Generated SDK/build/browser outputs ignored.
