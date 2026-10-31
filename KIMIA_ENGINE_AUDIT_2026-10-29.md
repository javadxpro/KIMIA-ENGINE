# ممیزی پایهٔ KIMIA Engine و برنامهٔ تکمیل قابلیت‌های مصوب

تاریخ بررسی: ۲۰۲۶-۱۰-۲۹، ساعت حدود ۱۵:۵۸ به وقت تهران. این گزارش بر اساس **فایل‌های موجود ورک‌تری فعلی**، خروجی Git و آزمون‌های همین نوبت است. گزارش قبلی و مستندات فقط نقطهٔ شروع بودند. دامنه: ممیزی و برنامه‌ریزی موتور؛ هیچ قابلیت تازه یا توسعهٔ اصلی فوتبال انجام نشده است. مطابق دستور مالک، تا تأیید تمام قابلیت‌های مصوب موتور، شروع توسعهٔ اصلی بازی مجاز نیست.

**معنی برچسب‌ها:** `PASS` فقط همان محدودهٔ آزموده را تأیید می‌کند؛ `PARTIAL` یعنی بخشی وجود دارد یا تست شده اما معیار مصوب کامل نیست؛ `FAIL` یعنی شکست قابل مشاهده؛ `BLOCKED` یعنی امکان اجرای آزمون ضروری به‌علت محدودیت فراهم نبود؛ `NOT TESTED` یعنی آزمایش انجام نشده؛ `UNKNOWN` یعنی شواهد برای نتیجه‌گیری کافی نیست.

## ۱. خلاصهٔ اجرایی

- **PASS — build بومی محدود:** کپی مستقل همین ورک‌تری با GCC 12.2، CMake موقت 3.31.10، Make، Release و `-Werror` ساخته شد؛ log ساخت صفر خط `warning:` داشت.
- **PARTIAL — تست‌ها:** KTests خروجی `12 passed, 0 failed, 1 skipped` داد؛ تست audio optimizer به علت نبود FFmpeg اجرا نشد. شمارندهٔ C++ عبارت `646/646 tests passed` دارد، اما دو بدنهٔ آزمون GL به علت نبود درایور skip شدند و نباید تست گرافیک موفق محسوب شوند.
- **PARTIAL — اجرا:** `kimia_hello` فریم نرم‌افزاری 640×480 و `kimia_first3d` دو فریم ساختند؛ هیچ پنجره، GPU، دستگاه ورودی یا تعامل دیداری واقعی در این محیط تأیید نشد. خروجی گرفتن نمونهٔ سه‌بعدی با پسوند PNG یک اشکال واقعی دارد: محتوا JPEG است.
- **PARTIAL — معماری/قابلیت:** هسته، حلقه، صحنه، فیزیک، رندر، ورودی، دارایی و AI اختصاصی فوتبال وجود دارند و تست‌هایی دارند. جرم خودکار از حجم/چگالی، قدرت تصادفی AI با قانون و seed، و ابزار دوربین سینمایی عمومی با شواهد فعلی تکمیل‌شده نیستند. ارتباط انیمیشن و فیزیک و استقلال معماری موتور نیز نیازمند تکمیل و پذیرش مستقل‌اند.
- **BLOCKED — عبور به بازی:** تمام قابلیت‌های مصوب KIMIA و اجرای صحنهٔ تعاملی روی پلتفرم قابل‌استفاده تأیید نشده‌اند؛ بنابراین شرط شروع توسعهٔ اصلی بازی برقرار نیست.
- **PARTIAL — Git:** `HEAD` محلی و رأس branch روی remote متفاوت‌اند و checkout کم‌عمق است. نسبت نیا/فرزندی و محتوای remote از اطلاعات محلی مشخص نیست. وضعیت شروع شامل ۱۵۶ فایل modified، ۳۷ فایل deleted، ۸۷ فایل untracked و هیچ فایل staged بود؛ فهرست کامل در پیوست است.

## ۲. مخزن، شاخه، تاریخچه و حفاظت

- مخزن: `https://github.com/javadxpro/KIMIA-ENGINE.git`؛ مسیر `/home/user/KIMIA-ENGINE`؛ شاخهٔ فعال `arena/76a3226d-kimia-engine`.
- HEAD محلی: `366071ad6c68c0126c35fdbb20cdbe8a68ae41a9`، پیام `anim: event action clips play once over the gait`، زمان commit `2026-10-02T17:10:13+00:00`.
- شاخه‌های local: شاخهٔ فعال فوق و `main` در `7ee4ccd3b118e617716260acadfa9f1793d0e0eb`. ردیابی local تنها `origin/main` و `origin/HEAD` را نشان داد.
- `git ls-remote --heads origin` در این نوبت چهار رأس را برگرداند:
  - `arena/01a080a4-ai-codespace` → `6e60a078862bb503654695e1872b4a89040dc5ff`
  - `arena/01a0c3a7-kimia-engine` → `366071ad6c68c0126c35fdbb20cdbe8a68ae41a9`
  - `arena/76a3226d-kimia-engine` → `567ae91fe3018b664f4c34d9dea1b36bf7afcc38`
  - `main` → `7ee4ccd3b118e617716260acadfa9f1793d0e0eb`
- `git rev-parse --is-shallow-repository` برابر `true` است؛ هر دو commit قابل مشاهده در `git log --all`، grafted هستند و شیء `567ae91…` در مخزن محلی موجود نبود. بنابراین `git log` محلی فقط دو رأس `366071a` و `7ee4ccd` را نشان داد، نه تاریخچهٔ کامل. **UNKNOWN:** علت تفاوت، رابطهٔ ancestry و تفاوت دقیق محتوا با remote. هیچ fetch یا عملیات ادغام برای حدس‌زدن انجام نشد.
- `git diff --shortstat` برای trackedها: ۱۹۳ فایل، ۶۴۰۵ insertion و ۱۳۰۳۴ deletion؛ فایل‌های untracked در آن آمار نیستند و باینری‌ها به‌صورت خط محاسبه نمی‌شوند. `git diff --check` موفق بود. staging خالی بود.
- فایل‌های `Tools/check_obj_materials.py`, `Tests/test_obj_material_check.py`, افزودهٔ `Tests/engine.kgltest` و بخش‌هایی از `ROADMAP.md` و `Documentation/Assets.md` در گام پیشین همین عامل ایجاد/ویرایش شدند؛ `KIMIA_STATUS_REPORT.md` هم خروجی ممیزی پیشین همین عامل است. این انتساب به آن **بخش‌ها** است، نه ادعای مالکیت کل فایل‌های قبلاً تغییرکرده. منشأ سایر تغییرات از وضعیت فعلی قطعی نیست و همگی محافظت می‌شوند.
- پیش از ساخت، ۲۸۰ ردیف status در فایل موقت ثبت و source در `/tmp/kimia-engine-audit.0G2eUG/source` کپی شد. پس از آزمون، SHA-256 تعداد **۳۵۹ فایل tracked/untracked موجود** میان ورک‌تری و کپی یکسان بود؛ صفر تفاوت و صفر فایل موجودِ جاافتاده. status اصلی پیش از ایجاد همین گزارش دقیقاً با ابتدای ممیزی برابر بود. فایل‌های حذف‌شده از ورک‌تری عمداً احیا نشدند.
- هیچ `reset`, `clean`, `stash`, checkout، تغییر شاخه، commit، push یا حذف تغییرات انجام نشد. تنها فایل تازه در ورک‌تری این گزارش است؛ خروجی ساخت و نصب موقت خارج از مخزن‌اند.

## ۳. محیط و نتایج قابل تکرار

| مورد | وضعیت و مشاهده |
| --- | --- |
| میزبان | Debian 12، Linux `6.1.158+`، `x86_64`، دو CPU منطقی؛ RAM کل ۳٫۸ GiB و ۳٫۶ GiB در دسترس هنگام شروع؛ بدون swap. |
| فضای دیسک | ۲۱ GiB کل، حدود ۲۰ GiB آزاد هنگام شروع؛ این اندازه، حافظهٔ runtime یا peak build نیست. |
| C/C++ | GCC/G++ 12.2.0، GNU Make 4.3، C++17. Clang و Ninja در PATH یافت نشدند. |
| CMake | در PATH اولیه نبود؛ `cmake==3.31.10` از PyPI فقط به مسیر `/tmp/.../tools` نصب شد، دانلود wheel حدود ۲۷٫۸ MB و نصب ۷۵ MiB. نصب سراسری انجام نشد. |
| Python / Node | Python 3.11.2 و Node v22.22.3. |
| گرافیک/ورودی | `DISPLAY` و `WAYLAND_DISPLAY` خالی؛ `--gpuinfo` گزارش داد `libGL loaded: no`, `EGL context (3.3): no`, `SOFTWARE` و با کد ۱ تمام شد. configure جداگانه با `KIMIA_ENABLE_SDL2=ON` گفت `SDL2 not found: headless-only`. این‌ها به محیط کنونی مربوط‌اند. |
| FFmpeg / Blender / مرورگر | `ffmpeg`, `blender`, `chromium`, `chromium-browser`, `google-chrome`, `firefox` در PATH یافت نشدند؛ غیبت از تمام filesystem اثبات نشده است. کاربردهای نیازمند آن‌ها در این نوبت تأیید نشدند. |
| پلتفرم‌های دیگر | Windows، Android و GPU واقعی در این نوبت build/run نشدند؛ پلتفرم نهایی پروژه هنوز انتخاب و تأیید نشده است. WebGL از اولویت جاری کنار گذاشته شده و این ممیزی برای بازگرداندن آن نیست. |
| منابع مصرفی ممیزی | کپی source حدود ۳۴ MiB، build حدود ۴۰ MiB، CMake موقت حدود ۷۵ MiB، configure تشخیصی SDL حدود ۱٫۶ MiB. RAM اوج و زمان CPU دقیق اندازه‌گیری نشدند؛ هزینهٔ پولی این ابزارها در این محیط اندازه‌گیری نشده و فرض نشده است. |

### نتایج اجرا

1. `bash Tools/run_tests.sh --build-dir /tmp/kimia-engine-audit.0G2eUG/build -j 2` در کپی: configure/build و KTests موفق؛ `Release`, `KIMIA_WERROR=ON`, `KIMIA_ENABLE_SDL2=OFF`, sanitizer خاموش. flags نمونه: `-O3 -DNDEBUG -std=c++17 -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Wdouble-promotion -Werror`.
2. KTests از `Tests/engine.kgltest` با نحو KGL اجرا شد: **۱۲ موفق، ۰ ناموفق، ۱ skip**. مورد skip: `asset audio optimizer (missing ffmpeg)`. case ابزار OBJ نیز شامل **۱۳ تست Python موفق** بود. تست‌های موجود Web-related فقط برای جلوگیری از رگرسیون اجرا شدند و به معنی بازگشت آن پلتفرم به نقشهٔ راه نیستند.
3. C++ suite چاپ کرد `646/646 tests passed`، ولی دو پیام `SKIP: no EGL/OpenGL driver on this machine` از دو تست GL درون همان شمارنده صادر شد. پس این دو آزمون اجرا/تأیید نشدند. سایر تست‌های داخل suite به‌طور دسته‌ای موفق گزارش شدند؛ نمی‌توان از شمارنده نتیجهٔ هر سناریوی دستگاه واقعی را گرفت.
4. `kimia_hello`: `GL: no | window: no`, سپس `hello window OK (640x480 frame rendered)`, exit 0. تأیید فریم headless است، نه پنجرهٔ کاربر.
5. `kimia_first3d --frames 2 --capture .../first.png`: خروجی `GL: no | window: no | web: no`, `done: 2 frames`, exit 0. فایل ۱۰٬۳۸۵ بایتی با magic `ffd8ff...` یعنی **JPEG** بود، نه PNG؛ خطای پسوند/محتوا در بخش ۵ ثبت شده است.
6. `python3 Tools/check_obj_materials.py --root . assets/street` در کپی: هشت OBJ بدون خطای وابستگیِ بررسی‌شده. `python3 Tools/check_world_assets.py --root . Worlds/*.kimia`: ‏۶۳ ارجاع در شش world، exit 0؛ این فقط وجود ارجاعات است نه کیفیت محتوا یا ظاهر.
7. فراخوانی تشخیصی `kimia_world --gpuinfo` به علت دسترس‌نبودن GL/EGL با exit 1 پایان یافت؛ بنابراین shell تستی که پس از آن دستور اضافه داشت نیز exit 1 گرفت. **این exit، شکست build یا KTests نیست.** تست OBJ و world در فراخوانی جداگانه اجرا شدند.

### فرمان تکرار بدون بازنویسی ورک‌تری

```sh
cd /home/user/KIMIA-ENGINE
AUDIT_SRC=$(mktemp -d /tmp/kimia-check-source.XXXXXX)
AUDIT_BUILD=$(mktemp -d /tmp/kimia-check-build.XXXXXX)
# اگر cmake 3.25+ حاضر است این نصب لازم نیست. فقط مقصد موقتِ جدید بسازید:
AUDIT_TOOLS=$(mktemp -d /tmp/kimia-check-tools.XXXXXX)
python3 -m pip install --no-cache-dir --target "$AUDIT_TOOLS" 'cmake==3.31.10'
export PATH="$AUDIT_TOOLS/cmake/data/bin:$PATH"
tar --exclude='./.git' --exclude='./build' --exclude='./build-*' \
    --exclude='./out' --exclude='./release' -cf - . | tar -xf - -C "$AUDIT_SRC"
cd "$AUDIT_SRC"
bash Tools/run_tests.sh --build-dir "$AUDIT_BUILD" -j 2
"$AUDIT_BUILD/bin/kimia_hello"
"$AUDIT_BUILD/bin/kimia_first3d" --frames 2 --capture "$AUDIT_BUILD/frame.png"
python3 -c 'from pathlib import Path; import sys; print(Path(sys.argv[1]).read_bytes()[:8].hex())' "$AUDIT_BUILD/frame.png"
"$AUDIT_BUILD/bin/kimia_world" --gpuinfo
python3 Tools/check_obj_materials.py --root . assets/street
```

`--gpuinfo` در محیط فاقد GL ممکن است با exit غیرصفر برگردد؛ برنامه‌های بعدی را در shellی که `set -e` دارد جداگانه اجرا کنید. `kimia_generate_assets` در سورس کپی fixture تولید می‌کند (`CMakeLists.txt:395-402`) و import بعضی FBXها ممکن است texture را کنار مدل بنویسد (`Engine/Assets/src/AssetPipeline.cpp:193-250`)؛ برای حفاظت از فایل‌های کاربر، build/import نوشتنی را در checkout اصلی اجرا نکنید. مسیرهای `/tmp` موقت‌اند و شواهد پایدار انتشار نیستند.

## ۴. نقشهٔ معماری و وابستگی‌های واقعی

```text
Core (Types, Time, Log, Profiler) ─┬─> Runtime (fixed step)
Math (Vec, Mat4, Quat) ──────────┼─> Scene / SceneIO (entities + components)
                                  ├─> Physics (sphere, AABB box, character)
                                  ├─> Assets / Graphics (mesh, texture, FBX, Animator)
Profile + Scene + Physics + Assets + Net ─> World (world/editor + game logic)
Assets + Math ─> Renderer (GL / software / D3D11 platform-dependent)
Assets + Math ─> Platform (InputState + SDL when available)
World + Renderer + Platform ─> View (InputRouter, CameraController, RenderSceneBuilder)
Platform + Renderer + Runtime ─> App (Engine, WebViewer, server)
App + World + View ─> Examples/WorldEditorApp.cpp (kimia_world)
World ─> KGL validator + separate KTests runner; Tests/engine.kgltest is the suite
```

- شواهد linkهای واقعی: `CMakeLists.txt:175-245,258-323,426-483,516-579`. کتابخانه‌های vendored شامل `ThirdParty/ufbx`, `stb`, `dr` و `Threads` هستند؛ SDL2 اختیاری است.
- `Engine/Runtime` گام ثابت و محدودکردن گام دارد؛ `Engine/Scene` موجودیت/کامپوننت و serialization؛ `Engine/Physics` bodies و برخورد؛ `Engine/Assets` بارگذاری/کش و `Engine/Graphics` mesh، اسکلت و انیمیشن.
- `Engine/View` ورودی، دوربین و تبدیل دادهٔ world به scene رندر را تفکیک می‌کند. اما `CameraController::update(const WorldEditor&, ...)` (`Engine/View/src/CameraController.cpp:34`) و target `kimia_world` همراه با منطق بازی داخل `Engine/World` نشان می‌دهند استقلال کامل موتور از بازی و ویرایشگر هنوز ثابت نیست.
- `Engine/Net` شامل لابی، MQTT و lockstep است، ولی چندنفرهٔ بازی هدف فعلی موتور نیست و تست واقعی شبکه در این ممیزی اجرا نشده است. `Engine/KGL` manifest و فایل suite موجود را پشتیبانی می‌کند؛ زبان مستقل تازه یا compiler اختصاصی **داخل دامنهٔ فعلی نیست**.
- مسیرهای `Android/`, D3D11 و Web-related در سورس وجود دارند؛ صرف وجود سورس به معنی build/اجرای واقعی در این محیط نیست. اسناد قدیمی مانند `Documentation/AgentContext.md` دربارهٔ هدف قبلی وب هستند و بر دستور جدید مالک غلبه ندارند؛ در این نوبت آن اسناد را بازنویسی نکردیم.

## ۵. جدول قابلیت‌های مصوب: وضعیت، مشکل، راه‌حل و تست پذیرش

| قابلیت مصوب | وضعیت واقعی و شواهد | نقص / راه‌حل پیشنهادی | تست پذیرش قابل بررسی |
| --- | --- | --- | --- |
| ساخت موفق و تکرارپذیر | **PARTIAL:** Release با `-Werror` در کپی و CMake 3.31.10 موفق؛ `Tools/run_tests.sh`, `CMakeLists.txt`. | CMake سراسری و Ninja غایب؛ CIهای repo پسوند `.disabled` دارند. تکرار روی محیط هدف و ثبت toolchain لازم است. | دو build تمیز مستقل از کپی/checkout مصوب، با نسخهٔ ابزار ثابت، صفر warning جدید و KTests بدون failure؛ ثبت اختلاف وابستگی و skip. |
| صحنهٔ ساده و تعاملی | **PARTIAL:** `kimia_first3d` دو فریم نرم‌افزاری ساخت؛ `Examples/First3DScene.cpp`; تعامل انسانی آزموده نشد. | این مثال در help صفحه وعدهٔ a/d/r می‌دهد، اما حلقهٔ نمونه فقط `buildScene(time)` را رندر می‌کند و input را برای دوربین نمی‌خواند؛ capture با نام PNG واقعاً JPEG است. رفع محدود و افزودن یک صحنهٔ عمومیِ ورودی‌پذیر پیشنهاد می‌شود. | ساخت و اجرای صحنه؛ ورودی واقعی/شبیه‌سازی‌شده وضعیت جسم یا دوربین را با مقدار قابل‌مشاهده تغییر دهد؛ capture از نظر فرمت با پسوند هم‌خوان باشد؛ روی یک دستگاه هدف با کاربر تکرار شود. |
| موجودیت و اشیاء | **PARTIAL:** `Engine/Scene/include/kimia/Scene.h`, `SceneIO.cpp`, `Tests/src/SceneTests.cpp`; create/destroy/serialize در suite. | چند مسیر world هنوز وابسته به قراردادهای بازی/ویرایشگر است؛ سناریوی ساخت/ذخیره/بارگذاری صحنه در UI واقعی اجرا نشد. | ایجاد، تغییر، حذف و save/load موجودیت و اجزای آن از ابزار واقعی؛ round-trip و سازگاری فایل قبلی. |
| چرخهٔ اجرا | **PARTIAL:** `Engine/Runtime/include/kimia/RuntimeLoop.h`, `Tests/src/RuntimeTests.cpp`: fixed tick، pause و clamp تست‌شده‌اند. | استقلال حلقهٔ عمومی از `WorldEditor` در یک پروژهٔ مستقل و عملکرد طولانی‌مدت اثبات نشده است. | ۱۰۰۰ tick معین با نرخ فریم‌های متفاوت، pause/resume، محدودیت catch-up و رفتار قابل‌تکرار در نمونهٔ عمومی؛ عدم رگرسیون تست‌ها. |
| ورودی و کنترل اشیاء | **PARTIAL:** `Engine/Platform/InputState`, `Engine/View/InputRouter`, `Tests/src/InputTests.cpp` و `ViewTests.cpp`؛ تزریق ورودی مصنوعی تست شد. | SDL2/دستگاه واقعی غایب؛ ورودی end-to-end عمومی با صفحه/پنجره تأیید نشده است. | key press/hold/release واقعی روی پلتفرم منتخب، تغییر موقعیت یک شیء قابل سنجش، رهاسازی امن و بررسی keyboard/gamepad در صورت دامنهٔ مصوب. |
| منابع و دارایی‌ها | **PARTIAL:** `AssetManager`, `AssetPipeline`, `AssetsTests.cpp`; بارگذاری نمونه و تست cache/FBX/OBJ/image اجرا شد؛ ۸ OBJ از نظر وابستگی مصداقی بررسی شدند. | سلامت همهٔ دارایی‌ها و ظاهر نهایی ثابت نشده؛ FBX می‌تواند texture استخراج کند و خروجی CLI کنار منبع نوشته می‌شود. کنترل خطا و asset root بدون تخریب باید پایدار شود. | تست missing/corrupt، cache، حفظ دادهٔ منبع، load مش/texture/animation و نمایش صحیح روی پلتفرم منتخب؛ ثبت مجوز assetهای لازم. |
| ثبت خطا / عیب‌یابی | **PARTIAL:** `Engine/Core/include/kimia/Log.h`, `CoreTests.cpp:logger_sink_receives_message`, error stringهای asset و Studio. | جامع‌بودن گزارش خطا برای هر زیرسیستم و دسترس‌پذیری تشخیص خطا در اجرای تعاملی تأیید نشده است. | تزریق خطای build/load/input/physics و مشاهدهٔ خطای طبقه‌بندی‌شده و قابل‌فهم، بدون crash و با تست خودکار. |
| تست پایه و رگرسیون | **PARTIAL:** KTests ۱۲ پاس/۱ skip؛ C++ 646/646 با دو GL skip؛ `Tests/engine.kgltest`, `Tools/run_tests.sh`. | FFmpeg و گرافیک واقعی پوشش داده نشده؛ suite به زبان KGL است و ابزار جداگانه KTests آن را اجرا می‌کند. | تست‌های مرتبط همهٔ قابلیت‌های مصوب در محیط قابل‌اجرا پاس؛ skipها جداگانه حل/ثبت؛ build مجدد با `-Werror`. |
| برخورد و حرکت فیزیکی | **PARTIAL:** `Engine/Physics/include/kimia/Physics.h`, `PhysicsTests.cpp`: برخورد sphere/AABB، ground، کاراکتر، مواد و fixed-step تست‌شده‌اند. | `DynamicBox` چرخش ندارد و AABB است؛ فیزیک کامل جهان واقعی ادعا نمی‌شود. پارامترهای سناریوی فانتزی باید به قرارداد روشن برسند. | آزمون حرکت، برخورد متقابل، توقف و عدم نفوذ در سرعت‌های مصوب؛ کنترل نرخ فریم، edge cases و صحنهٔ قابل‌مشاهده روی دستگاه. |
| جرم و تعامل اشیاء | **PARTIAL:** `SphereBody::mass`, `DynamicBox::mass`, نسبت جرم در `Physics.cpp:431-461`; `physics_ball_knocks_dynamic_box_mass_ratio` تست شد. | جرم دستی است؛ نوع و ابعاد هندسه در همهٔ جسم‌ها به جرم خودکار وصل نیست. | دو جسم با جرم مشخص در برخورد انتقال سرعت متناسب و پایدار داشته باشند؛ مقادیر مرزی و save/load آزمایش شوند. |
| فیزیک قابل تنظیم / اغراق | **PARTIAL:** restitution، friction، wind، Magnus و پارامترهای surface در `Physics.h` و تست‌های فیزیک موجودند. | یک قرارداد عمومی، تنظیمات/ابزار سازنده و محدودهٔ ایمن برای سبک‌های مختلف هنوز به‌عنوان قابلیت مصوب تأیید نشده است. | دو preset قابل‌تعریف با رفتار قابل‌اندازه‌گیری متفاوت، یکسانی seed/گام و مرزهای معتبر؛ سناریوی نمونه بدون تغییر سورس داخلی. |
| انیمیشن + فیزیک | **PARTIAL:** `World.cpp:486-526,597-700,1237-1239`, `Animator.cpp`, تست `world_gait_follows_real_velocity_not_input` و blend. | ارتباط gait با سرعت و رخدادها وجود دارد، اما تماس دقیق، جهت/حرکت و جلوگیری از تعارض در سناریوی عمومی و اتصال پا/توپ از این تست اثبات نمی‌شوند. | سناریوی مستقل با حرکت/برخورد و clip، بررسی وضعیت گام و زمان تماس، عدم دو بار اعمال حرکت/نفوذ، کیفیت دیداری روی دستگاه و رگرسیون animation. |
| AI و تصمیم‌گیری | **PARTIAL:** `Engine/World/src/Ai.cpp` نقش، هدف و تصمیم فوتبال دارد؛ `Tests/src/WorldAiTests.cpp` از جمله `world_ai_decision_is_a_pure_function_of_the_world` اجرا شد. | طراحی فعلی به `WorldEditor` و فوتبال وابسته است؛ API عمومی رفتار/شخصیت و تشخیص تصمیم برای پروژه‌های دیگر اثبات نشده. | دو عامل مستقل با رفتارهای قابل‌تعریف، وضعیت یکسان/تصمیم قابل‌تکرار، trace توضیح‌پذیر و تست شرایط مرزی. |
| قدرت‌های تصادفی قابل‌تکرار | **NOT TESTED / PARTIAL:** در جست‌وجوی `Ai.cpp`, `World.h`, `WorldTuning.h` سامانهٔ عمومی قدرت تصادفی با seed و قوانین قابل تنظیم یافت نشد؛ seed ذرات چیز دیگری است. | نیازمند تعیین قرارداد، محدودیت، seed و diagnostics؛ دربارهٔ طراحی gameplay تصمیم بدون مالک گرفته نشود. | seed یکسان، وقایع و تصمیم یکسان بدهد؛ seedهای مختلف در محدودهٔ مجاز تغییر کنند؛ محدودیت و توازن با تست ثبت شود. |
| جرم از ابعاد و چگالی | **PARTIAL:** `BodyComponent.mass` دستی و `SphereBody.radius`/`DynamicBox.halfExtents` موجودند؛ `SceneIO.cpp` جرم را ذخیره می‌کند. | محاسبهٔ عمومی mass = volume × density و override آن در جست‌وجوی مسیرهای صحنه/فیزیک مشاهده نشد. پیشنهاد: نخست قرارداد واحد، شکل، scale و مقادیر نامعتبر. | برای box/sphere، محاسبهٔ جرم از ابعاد و density طبق واحد مصوب؛ override دستی، scale، ورودی نامعتبر و serialization round-trip. |
| دوربین عمومی و تعقیب | **PARTIAL:** `CameraController`, `OrbitCamera`, تست‌های `ViewTests.cpp`; orbit، zoom، chase و target وجود دارند. | کنترلر فعلی `WorldEditor` را می‌پذیرد و ابزار مستقل چندصحنه‌ای یا تعامل سخت‌افزاری تست نشده است. | موقعیت، زاویه، حرکت، follow و قطع follow برای چند صحنهٔ غیر فوتبالی؛ نتایج view و pick با هم سازگار باشند. |
| دوربین سینمایی | **NOT TESTED / PARTIAL:** chase/broadcast و camera target وجود دارد؛ جست‌وجوی مسیرهای runtime شواهد کافی از timeline، keyframe دوربین و سازوکار فیلم‌سازی عمومی نداد. | قرارداد نما، زمان‌بندی و انتقال دوربین برای رویداد/تریلر باید طراحی و به API مستقل متصل شود. | دو نما با مسیر/زمان قابل تنظیم، تعقیب هدف و انتقال در event؛ زمان‌بندی تکرارپذیر و خروجی فریم روی دستگاه هدف. بازپخش بازی در این مرحله الزام جداگانهٔ بازی است. |
| ماژولار بودن و توسعه‌پذیری | **PARTIAL:** targets جدا و View/Runtime وجود دارند؛ World و Controller هنوز اجزای عمومی را به editor/فوتبال وصل می‌کنند (`CMakeLists.txt:516-579`, `CameraController.cpp:34`). | مرز API عمومی و وابستگی معکوس مستند و به‌تدریج اصلاح شود، نه بازنویسی سراسری. | یک صحنهٔ نمونهٔ غیرفوتبالی با physics/input/camera از APIهای عمومی بدون وابستگی به state اختصاصی فوتبال؛ تست سازگاری. |
| ابزار ساخت/آزمایش صحنه | **PARTIAL:** Workbench و Studio در `Engine/World/web/editor.html`, `Engine/World/src/Studio.cpp` و تست‌های API وجود دارند. | این محیط در مرورگر واقعی و مسیر UI تا نتیجه در این نوبت تست نشد؛ پلتفرم آینده نیازمند تصمیم مالک است. | کاربر صحنه بسازد، شیء و مؤلفه اضافه کند، ذخیره و مجدداً باز کند و صحنه را اجرا کند؛ خطا و undo طبق قرارداد آشکار باشند. |
| مستندات فنی و رابط‌ها | **PARTIAL:** `Documentation/Architecture.md`, `Physics.md`, `Ai.md`, `Assets.md` و سورس. | بخشی از اسناد تصمیمات قدیمی و آمار قبلی را تکرار می‌کنند؛ مستندات فعلی با دستور جدید و حدود مؤلفه‌های عمومی یکسان نیستند. | build/run و API هر قابلیت با نسخه و نمونهٔ تکرارپذیر، فرضیات و محدودهٔ تست واقعی؛ بررسی شخص دوم یا اجرای دستورهای مستند. |

هیچ ردیف `PARTIAL` یا `NOT TESTED` را تأیید نهایی مالک یا تکمیل capability قلمداد نکنید.

## ۶. مشکلات به ترتیب اهمیت

1. **P0 / PARTIAL — حفظ وضعیت و مبنای Git:** تفاوت `366071a` محلی و `567ae91` remote، مخزن shallow، ۲۸۰ تغییر. علت و رابطهٔ commitها نامعلوم است. خطر: commit/push یا پاک‌سازی شتاب‌زده می‌تواند وضعیت مالک را جابه‌جا کند یا رد شود. راه‌حل: قبل از هر عملیات Git، مشخص‌کردن مبنا و روش snapshot/مقایسهٔ غیرمخرب با اجازهٔ مالک. هیچ restore/push در این ممیزی انجام نشد.
2. **P0 / BLOCKED — مسیر تعاملی قابل‌تأیید:** build و فریم نرم‌افزاری سالم‌اند، ولی نمایش/ورودی انسانی در این محیط ثابت نشده؛ SDL2، GL و display در دسترس نیستند. گزینه‌ها و ریسک‌ها در بخش ۸. محیط دیگری یا وابستگی‌های رایگان و تأییدشده لازم است؛ بدون شواهد نمی‌توان قابلیت را کامل نامید.
3. **P1 / FAIL — capture نمونهٔ سه‌بعدی:** `Examples/First3DScene.cpp:147,155` خروجی `encodeJPG()` را حتی با مسیر `first.png` می‌نویسد. آزمایش واقعی magic را `ffd8ff...` نشان داد. راه‌حل پیشنهادی: قرارداد فرمت صریح و سازگاری محتوا/پسوند، همراه تست خواندن magic و decode. این اشکال به build موتور یا تمام مسیرهای capture تعمیم داده نمی‌شود.
4. **P1 / PARTIAL — ورودی نمونهٔ First3D:** صفحه a/d/r را تبلیغ می‌کند (`Examples/First3DScene.cpp:110-120`) ولی حلقه طبق سورس از frame/time دوربین می‌سازد و ورودی را برای تغییر آن به کار نمی‌برد (`:127` به بعد). این بررسی ایستاست؛ رویداد واقعی کاربر در مرورگر آزمایش نشده است. راه‌حل: یا ورودی واقعی به کنترلر صحنه متصل شود یا توضیح گمراه‌کننده اصلاح گردد؛ تصمیم و تست end-to-end لازم است.
5. **P1 / PARTIAL — مرز عمومی موتور:** `World` هم منطق عمومی هم منطق فوتبال/editor دارد و `CameraController` به `WorldEditor` وابسته است. راه‌حل: اول نمونه و قرارداد عمومی قابل‌تست؛ سپس جداسازی هدفمند با پوشش رگرسیون، بدون rewrite.
6. **P1 / PARTIAL — قابلیت‌های مصوب ناقص:** محاسبهٔ جرم بر پایهٔ حجم/چگالی، AI عمومی/قدرت تصادفی قابل‌تکرار و دوربین سینمایی عمومی در شواهد فعلی کامل نیستند؛ ادغام انیمیشن-فیزیک هم ناقص تأیید شده. اجرای ترتیب پیشنهادی بخش ۷ و تست پذیرش هر ردیف لازم است.
7. **P2 / BLOCKED — فاصلهٔ پوشش تست:** دو test GL و یک test بهینه‌ساز صدا skip شدند. رفع وابستگی‌ها و اجرای مجدد روی محیط هدف لازم است؛ نصب نسخه/پکیج و حجم دانلود هنوز بررسی و تأیید نشده‌اند.
8. **P2 / PARTIAL — مستندات و workflow قدیمی:** context قدیمی دربارهٔ deliverable وب با دستور کنونی سازگار نیست؛ workflowهای checkout غیرفعال‌اند. پیشنهاد: بعد از تأیید مالک، اصلاح محدود اسناد جاری و بررسی سیاست CI، بدون حذف تاریخچه یا فعال‌سازی خودسرانه.

## ۷. برنامهٔ مرحله‌بندی‌شده برای تکمیل کیمیا

مراحل پیشنهادی داخل محدودهٔ موتور و مطابق شرط مالک‌اند؛ نیازهای بازی می‌توانند سناریوی آزمون باشند اما توسعهٔ اصلی بازی شروع نمی‌شود. هر گام با تغییر کوچک، test، مستندسازی و گزارش مستقل تکمیل شود؛ این فهرست مجوز عملیات Git پرخطر یا فرض تغییر پلتفرم نیست.

| گام | خروجی و وابستگی | معیار عبور |
| --- | --- | --- |
| ۰. تثبیت مبنا | inventory و مقایسهٔ غیرمخرب Git؛ انتخاب پلتفرم/محیط عملی؛ ابزار ساخت نسخه‌ثابت. | حفاظت و مبنای مورد توافق مالک؛ build از کپی پاک و نتایج تکرارپذیر. |
| ۱. پایهٔ تعاملی | بررسی و در صورت تصویب، رفع محدود capture/ورودی مثال یا ساخت مثال عمومی مستقل. | صحنهٔ عمومی با جسم قابل‌کنترل، ثبت خروجی واقعی و تست ورودی/فرمت روی محیط مصوب. |
| ۲. مرزهای موتور | مستندسازی و کاهش وابستگی ضروری Scene/Runtime/View به WorldEditor؛ بدون بازنویسی عمده. | مثال غیرفوتبالی با API موتور و suite بدون رگرسیون. |
| ۳. فیزیک و جرم | قرارداد واحد و parameter، mass/density/override، برخورد و سناریوهای فانتزی روی پایهٔ موجود. | تست‌های عددی volume و برخورد، scale/invalid/round-trip و دو تنظیم رفتاری قابل‌اندازه‌گیری. |
| ۴. انیمیشن و فیزیک | کنترل تقدم simulation/animation، رویداد برخورد، وضعیت حرکت و هماهنگی تماس. | تست عدم تعارض، تماس و زمان‌بندی، و بررسی دیداری مستقل روی دستگاه. |
| ۵. AI عمومی | قرارداد رفتار، وضعیت، trace تصمیم و توانایی تصادفی seedمحور با محدودیت. | تست seed ثابت/متفاوت، مرز قوانین و چند رفتار مستقل قابل تعریف و رفع خطا. |
| ۶. دوربین | API عمومی position/orientation/follow و نمای سینمایی با زمان‌بندی رویداد. | نمونهٔ چندصحنه‌ای، دو شات و گذار قابل‌تکرار؛ frame خروجی و تست ورودی/دوربین. |
| ۷. ابزار و مستندات | مسیر ساخت/ویرایش/اجرا و interface ماژول‌ها، راهنمای خطا و توسعه. | ساخت و save/load یک صحنه از ابزار واقعی؛ اسناد با اجرای مجدد تأیید شوند. |
| ۸. دروازهٔ نهایی موتور | کل تست‌های مصوب، build و اجرای دستگاه منتخب، ثبت خطا و محدودیت‌ها. | گزارش آمادگی موتور با شواهد و تأیید مالک. **فقط پس از آن** ورود به توسعهٔ اصلی فوتبال. |

## ۸. انتخاب پیشنهادی پلتفرم و تصمیم‌های مالک

**انتخاب نهایی هنوز انجام نشده است.** گزینه‌ها باید با دستگاه واقعی مالک و امکان نصب/آزمایش سنجیده شوند:

- **پیشنهاد برای توسعهٔ اولیه: Linux بومی، C++/Make/CMake، SDL2 در صورت فراهم‌شدن display، با fallback نرم‌افزاری.** مزیت: ابزار پایه و build بومی همین حالا سنجیده شده؛ بدون وابستگی به SDK وب. محدودیت قطعی محیط فعلی: SDL2/display/GL در دسترس نیستند؛ بنابراین مسیر تعاملی آن فعلاً **BLOCKED** است. حجم نصب SDL و وابستگی‌های گرافیکی هنوز اندازه‌گیری نشده؛ نیاز به دسترسی نصب و یک دستگاه/نمایشگر یا محیط تست مناسب دارد.
- **مسیر موجود WebViewer برای آزمایش ابزار:** سرور بومی و رابط موجود می‌توانند راه آزمایش باشند، ولی مرورگر و تعامل واقعی در این نوبت وجود نداشت و این انتخاب، تأیید runtime بومی روی دستگاه هدف نیست. این گزینه بازگشت WebGL به نقشهٔ راه نیست.
- **Windows یا Android بومی:** کد/presetها وجود دارند ولی این نوبت ابزار و دستگاه آن‌ها فراهم نبود؛ دانلود SDK، هزینه و سازگاری باید جداگانه سنجیده شوند. از روی وجود سورس هیچ‌کدام را تأییدشده فرض نکنید.

**تصمیم‌های موردنیاز:**

1. دستگاه و سیستم‌عامل اولویت‌دار برای **توسعه و آزمایش تعاملی موتور** چیست؟ آیا Linux+SDL2 قابل تهیه است یا باید دستگاه دیگری هدف قرار گیرد؟
2. برای تطبیق و حفاظت تغییرات Git و تفاوت local/remote، چه snapshot و مقایسه‌ای مورد تأیید مالک است؟ پیش از هر commit/push اجازهٔ صریح لازم است.
3. مرز قابل‌قبول قابلیت‌های عمومی AI، شات سینمایی، و تنظیم فیزیک برای تأیید نهایی موتور چیست؟ جدول بخش ۵ معیار پیشنهادی است و به تأیید نیاز دارد.
4. آیا برای اجرای تست‌های مسدود، نصب هدفمند ابزار رایگان و دسترسی به نمایشگر/دستگاه تست مجاز و ممکن است؟ قبل از دانلود بسته‌های دیگر حجم و هزینهٔ آن‌ها بررسی می‌شود.
5. آیا پس از ممیزی، اصلاح محدود اشکال capture و تهیهٔ صحنهٔ تعاملی به‌عنوان نخستین گام تثبیت تأیید است؟ در این نوبت هیچ‌کدام پیاده‌سازی نشده‌اند.

## ۹. منابع، زمان و عدم‌قطعیت

- **واقعی:** ۲ CPU، ۳٫۸ GiB RAM، حدود ۲۰ GiB فضای آزاد؛ CMake موقت ۲۷٫۸ MB دانلود / ۷۵ MiB نصب؛ کپی source ۳۴ MiB و build ۴۰ MiB. مصرف اوج حافظه، هزینهٔ اتصال و کارایی بر دستگاه کاربر سنجیده نشده است.
- **پیش‌بینی با اطمینان پایین، نه وعده:** اگر ابزار و دستگاه تست در دسترس باشند و در مقایسهٔ Git مانع جدیدی پیدا نشود، ثبت مبنا و تثبیت یک اصلاح کوچک با تست ممکن است تقریباً **۲ تا ۶ ساعت کار فنی** بخواهد؛ فراهم‌کردن و آزمون مسیر صحنهٔ تعاملی ممکن است تقریباً **۴ تا ۱۲ ساعت کار فنی دیگر** بخواهد. این‌ها تخمین تجربی ابتدایی‌اند، نه زمان‌سنجی این build؛ نیاز به بازبینی بعد از اولین اجرای تعاملی دارند.
- **کل زمان تکمیل موتور UNKNOWN:** کیفیت نهایی، پلتفرم، دامنهٔ AI/سینمایی، وضعیت Git و نتایج دستگاه هنوز مشخص نیستند؛ اعلام تاریخ پایان یا عدد کل دقیق توجیه ندارد. یک برنامهٔ هفتگی پیشنهادی برای مالک: با ظرفیت **۵ تا ۱۰ ساعت در هفته**، هر هفته فقط یک بستهٔ کوچک قابل‌تست/بازبینی برداشته شود؛ زمان عامل و زمان بازبینی مالک لزوماً یکسان نیستند.
- **دانلود/هزینهٔ آینده UNKNOWN:** SDL2، driver، FFmpeg، SDKهای سایر پلتفرم‌ها و دستگاه تست به سیستم و روش تهیه وابسته‌اند. راهکار رایگان و سبک ابتدا بررسی می‌شود؛ در نبود راه‌حل قابل‌قبول، مانع و گزینه‌ها گزارش می‌شود و تغییر دامنه بدون اجازه انجام نمی‌شود.

## ۱۰. موارد اجرا یا اثبات‌نشده

- تعامل فیزیکی کاربر با صحنه روی صفحه/پنجره، GPU واقعی، SDL2، کنترلر فیزیکی و کیفیت دیداری انیمیشن؛ نبود نتیجه به معنی شکست قطعی هر مسیر نیست.
- اجرای FFmpeg optimizer، دو بدنهٔ GL skipشده، sanitizerها، Windows/D3D11، Android و بنچمارک حافظه/CPU روی دستگاه هدف.
- قابلیت عمومی AI با قدرت seedمحور، جرم مبتنی بر ابعاد/چگالی و دوربین سینمایی؛ صرف وجود بخش‌های مجاور یا test غیرمرتبط پذیرش آن‌ها نیست.
- رابطهٔ تاریخچهٔ محلی و remote و مالکیت دقیق همهٔ تغییرات موجود؛ حذف یا احیای فایل‌های ` D` بدون اجازه مجاز نیست.
- بازی فوتبال: در این ممیزی نه قابلیت جدید بازی ساخته شد و نه آزمون پذیرش بازی انجام شد. آماده‌سازی نیازمندی‌ها بعداً مجاز است، اما مرحلهٔ توسعهٔ اصلی تا تأیید موتور بسته است.

## پیوست: فهرست کامل وضعیت Git در آغاز ممیزی

` M`: تغییر tracked در ورک‌تری؛ ` D`: فایل tracked که در ورک‌تری موجود نیست؛ `??`: فایل untracked. این علائم به معنی تغییر انجام‌شده در این نوبت نیستند. staging خالی بود. خود این گزارش بعد از گرفتن فهرست ایجاد شد.

<details>
<summary>نمایش فهرست کامل ۲۸۰ فایل</summary>

```text
 M .github/workflows/README.md
 M .github/workflows/ci.yml.disabled
 M Android/app/build.gradle
 M Android/app/src/main/cpp/jni_glue.cpp
 M Android/app/src/main/java/com/kimia/world/MainActivity.java
 M CHANGELOG.md
 M CMakeLists.txt
 M CMakePresets.json
 D Documentation/AgentBaseline.md
 D Documentation/AgentReview.md
 M Documentation/Ai.md
 M Documentation/Animation.md
 M Documentation/Architecture.md
 M Documentation/Assets.md
 M Documentation/CI.md
 M Documentation/Games.md
 M Documentation/GettingStarted.md
 M Documentation/Logic.md
 M Documentation/PS4.md
 M Documentation/Physics.md
 M Documentation/Termux.md
 M Documentation/View.md
 M Documentation/WebGL.md
 M Documentation/WorldEditor.md
 D Documentation/samples/bench_raw.html
 D Documentation/samples/main_raw.html
 M Engine/App/include/kimia/Engine.h
 M Engine/App/include/kimia/WebViewer.h
 M Engine/App/include/kimia/WorldServer.h
 M Engine/App/src/Engine.cpp
 M Engine/App/src/WebViewer.cpp
 M Engine/Assets/include/kimia/AssetManager.h
 M Engine/Assets/include/kimia/AssetPipeline.h
 M Engine/Assets/src/AssetManager.cpp
 M Engine/Assets/src/AssetPipeline.cpp
 M Engine/Assets/src/Audio.cpp
 M Engine/Core/include/kimia/Log.h
 M Engine/Core/include/kimia/Profiler.h
 M Engine/Core/include/kimia/TextFormat.h
 M Engine/Core/include/kimia/Time.h
 M Engine/Core/include/kimia/Types.h
 M Engine/Core/include/kimia/VendoredWarnings.h
 M Engine/Core/include/kimia/Version.h
 M Engine/Core/src/Log.cpp
 M Engine/Core/src/Profiler.cpp
 M Engine/Core/src/Time.cpp
 M Engine/Golf/include/kimia/Golf.h
 M Engine/Golf/src/Golf.cpp
 M Engine/Graphics/include/kimia/Animator.h
 M Engine/Graphics/include/kimia/BitmapFont.h
 M Engine/Graphics/include/kimia/Image.h
 M Engine/Graphics/include/kimia/Skeleton.h
 M Engine/Graphics/src/Animator.cpp
 M Engine/Graphics/src/BitmapFont.cpp
 M Engine/Graphics/src/Image.cpp
 M Engine/Graphics/src/Mesh.cpp
 M Engine/Graphics/src/Skeleton.cpp
 M Engine/Math/include/kimia/Mat4.h
 M Engine/Math/include/kimia/MathUtils.h
 M Engine/Math/include/kimia/OrbitCamera.h
 M Engine/Math/include/kimia/Quat.h
 M Engine/Math/include/kimia/Vec.h
 M Engine/Physics/include/kimia/Physics.h
 M Engine/Physics/src/Physics.cpp
 M Engine/Platform/include/kimia/InputState.h
 M Engine/Platform/include/kimia/Key.h
 M Engine/Platform/include/kimia/SDLWindow.h
 M Engine/Platform/include/kimia/Window.h
 M Engine/Platform/src/InputState.cpp
 M Engine/Platform/src/SDLWindow.cpp
 M Engine/Profile/include/kimia/GameProfile.h
 M Engine/Profile/src/GameProfile.cpp
 M Engine/Raytracer/include/kimia/Raytracer.h
 M Engine/Raytracer/src/Raytracer.cpp
 M Engine/Renderer/include/kimia/D3D11Renderer.h
 M Engine/Renderer/include/kimia/EGL.h
 M Engine/Renderer/include/kimia/GLFunctions.h
 M Engine/Renderer/include/kimia/GpuMesh.h
 D Engine/Renderer/include/kimia/Pbr.h
 M Engine/Renderer/include/kimia/Renderer.h
 M Engine/Renderer/include/kimia/Shader.h
 M Engine/Renderer/src/D3D11Renderer.cpp
 M Engine/Renderer/src/EGL.cpp
 M Engine/Renderer/src/GpuMesh.cpp
 M Engine/Renderer/src/Renderer.cpp
 M Engine/Renderer/src/Shader.cpp
 M Engine/Renderer/src/Shaders.cpp
 M Engine/Renderer/src/SoftwareRenderer.cpp
 M Engine/Runtime/include/kimia/RuntimeLoop.h
 M Engine/Runtime/src/RuntimeLoop.cpp
 M Engine/Scene/include/kimia/Scene.h
 M Engine/Scene/include/kimia/SceneIO.h
 M Engine/Scene/src/SceneIO.cpp
 M Engine/View/include/kimia/CameraController.h
 M Engine/View/include/kimia/InputRouter.h
 M Engine/View/include/kimia/RenderSceneBuilder.h
 M Engine/View/src/GameplayEvents.cpp
 M Engine/View/src/InputRouter.cpp
 M Engine/View/src/RenderSceneBuilder.cpp
 D Engine/World/include/kimia/Assets.h
 M Engine/World/include/kimia/Hud.h
 M Engine/World/include/kimia/Input.h
 M Engine/World/include/kimia/Logic.h
 M Engine/World/include/kimia/Particles.h
 M Engine/World/include/kimia/World.h
 M Engine/World/include/kimia/WorldIO.h
 M Engine/World/src/Ai.cpp
 M Engine/World/src/Animation.cpp
 M Engine/World/src/Arena.cpp
 D Engine/World/src/Assets.cpp
 M Engine/World/src/Camera.cpp
 M Engine/World/src/Dialogue.cpp
 M Engine/World/src/Hud.cpp
 M Engine/World/src/Logic.cpp
 M Engine/World/src/Particles.cpp
 M Engine/World/src/Rules.cpp
 M Engine/World/src/Studio.cpp
 M Engine/World/src/World.cpp
 M Engine/World/src/WorldBuilder.cpp
 M Engine/World/src/WorldIO.cpp
 M Engine/World/src/WorldInternal.h
 M Examples/First3DScene.cpp
 M Examples/GolfGame.cpp
 M Examples/HelloWindow.cpp
 M Examples/PCD3D11Smoke.cpp
 M Examples/RemoteView.cpp
 M Examples/WebGLApp.cpp
 M Examples/WorldEditorApp.cpp
 M README.md
 M ROADMAP.md
 M Tests/include/kimia_test.h
 M Tests/src/AndroidConfigTests.cpp
 M Tests/src/AssetManagerTests.cpp
 M Tests/src/AssetsTests.cpp
 M Tests/src/ComponentTests.cpp
 M Tests/src/CoreTests.cpp
 M Tests/src/GolfTests.cpp
 M Tests/src/GraphicsTests.cpp
 M Tests/src/InputTests.cpp
 M Tests/src/LogicTests.cpp
 M Tests/src/MathTests.cpp
 M Tests/src/ParticleTests.cpp
 M Tests/src/PhysicsTests.cpp
 M Tests/src/ProfileTests.cpp
 M Tests/src/RaytracerTests.cpp
 M Tests/src/RendererTests.cpp
 M Tests/src/RuntimeTests.cpp
 M Tests/src/SceneFileTests.cpp
 M Tests/src/SceneTests.cpp
 M Tests/src/SkeletonTests.cpp
 M Tests/src/StudioTests.cpp
 M Tests/src/ViewTests.cpp
 M Tests/src/WebTests.cpp
 D Tests/src/WorldTests.cpp
 M Tests/src/main.cpp
 M Tools/asset_intake.py
 M Tools/run_tests.sh
 M Tools/src/asset_gen.cpp
 M Tools/src/kimia_assets.cpp
 M Tools/src/kimia_bench_physics.cpp
 M Tools/src/kimia_raytrace.cpp
 M Tools/termux_build.sh
 M Web/webgl-shell.html
 M Worlds/street_iran.kimia
 D assets/animations/actions/Fallen Idle.fbx
 D assets/animations/actions/Falling.fbx
 D assets/animations/actions/Jumping.fbx
 D assets/animations/actions/Soccer Header.fbx
 D assets/animations/actions/Soccer Spin.fbx
 D assets/animations/actions/Soccer Trip.fbx
 D assets/animations/actions/Standing Up.fbx
 D assets/animations/dances/Hip Hop Dancing.fbx
 D assets/animations/dances/Silly Dancing.fbx
 D assets/animations/goalkeeper/Goalie Throw.fbx
 D assets/animations/goalkeeper/Goalkeeper Body Block Left.fbx
 D assets/animations/goalkeeper/Goalkeeper Body Block right.fbx
 D assets/animations/goalkeeper/Goalkeeper Catch On Chest.fbx
 D assets/animations/goalkeeper/Goalkeeper Catch Up.fbx
 D assets/animations/goalkeeper/Goalkeeper Drop Kick.fbx
 D assets/animations/goalkeeper/Goalkeeper Jump Catch.fbx
 D assets/animations/goalkeeper/Goalkeeper Miss.fbx
 D assets/animations/goalkeeper/Goalkeeper Placing Ball.fbx
 D assets/animations/goalkeeper/Goalkeeper Scoop.fbx
 D assets/animations/goalkeeper/Goalkeeper Sidestep Left.fbx
 D assets/animations/goalkeeper/Goalkeeper Sidestep Right.fbx
 D assets/animations/goalkeeper/Receiver Catch.fbx
 D assets/animations/goalkeeper/Throw In.fbx
 D assets/animations/pleyer move/Jog Backward.fbx
 D assets/animations/pleyer move/Jog Strafe Left.fbx
 D assets/animations/pleyer move/Jog Strafe Right.fbx
 D assets/animations/pleyer move/Jogging Stumble.fbx
 D assets/animations/pleyer move/Strike Foward Jog.fbx
 D assets/animations/pleyer move/Unarmed Walk Forward.fbx
?? .clang-format
?? .git-blame-ignore-revs
?? DEMO_WORKLOG.md
?? Documentation/AgentContext.md
?? Documentation/GameLanguage.md
?? Documentation/IFS.md
?? Documentation/KoocheAbuzar.md
?? Documentation/StreetIran.md
?? Engine/KGL/include/kimia/KGL.h
?? Engine/KGL/include/kimia/KGLTest.h
?? Engine/KGL/src/KGL.cpp
?? Engine/KGL/src/KGLTest.cpp
?? Engine/Math/include/kimia/Pbr.h
?? Engine/Net/include/kimia/Lobby.h
?? Engine/Net/include/kimia/Mqtt.h
?? Engine/Net/include/kimia/NetSession.h
?? Engine/Net/include/kimia/Tcp.h
?? Engine/Net/src/Lobby.cpp
?? Engine/Net/src/Mqtt.cpp
?? Engine/Net/src/NetSession.cpp
?? Engine/Net/src/Tcp.cpp
?? Engine/Renderer/src/TextureSignature.h
?? Engine/World/include/kimia/AssetScan.h
?? Engine/World/include/kimia/WorldTuning.h
?? Engine/World/src/AssetScan.cpp
?? Engine/World/web/editor.html
?? Games/street_iran.kgame
?? KIMIA_STATUS_REPORT.md
?? Tests/WebGLPeerTests.cjs
?? Tests/WebGLTouchStickTests.cjs
?? Tests/engine.kgltest
?? Tests/include/world_test_helpers.h
?? Tests/src/KoocheTests.cpp
?? Tests/src/LobbyTests.cpp
?? Tests/src/MqttTests.cpp
?? Tests/src/NetMatchTests.cpp
?? Tests/src/NetSessionTests.cpp
?? Tests/src/WorldAiTests.cpp
?? Tests/src/WorldArenaTests.cpp
?? Tests/src/WorldBuilderTests.cpp
?? Tests/src/WorldEntityTests.cpp
?? Tests/src/WorldGolfTests.cpp
?? Tests/src/WorldLobbyTests.cpp
?? Tests/src/WorldMatchTests.cpp
?? Tests/src/WorldModelTests.cpp
?? Tests/src/WorldPlayerTests.cpp
?? Tests/src/WorldPresentationTests.cpp
?? Tests/test_asset_intake.py
?? Tests/test_asset_optimizer.py
?? Tests/test_audio_optimizer.py
?? Tests/test_ifs_fetch.py
?? Tests/test_obj_material_check.py
?? Tests/test_package_street_web_release.py
?? Tests/test_serve_webgl_lan.py
?? Tests/test_webgl_artifact_checker.py
?? Tests/test_webgl_mobile_preload.py
?? ThirdParty/.clang-format
?? Tools/check_obj_materials.py
?? Tools/check_webgl_artifacts.py
?? Tools/check_world_assets.py
?? Tools/fetch_ifs_assets.py
?? Tools/gen_kooche.py
?? Tools/ifs_source_manifest.json
?? Tools/optimize_assets.py
?? Tools/optimize_audio.py
?? Tools/package_street_web_release.sh
?? Tools/serve_webgl_lan.py
?? Tools/src/kimia_broker.cpp
?? Tools/src/kimia_kgl.cpp
?? Tools/src/kimia_ktests.cpp
?? Tools/src/kimia_lobby.cpp
?? Web/touch-stick.js
?? Web/vendor/README.md
?? Web/vendor/qrcode-generator.js
?? Web/webrtc-peer.js
?? Worlds/kooche_abuzar.kimia
?? assets/animations/README.md
?? assets/ifs/README.md
?? assets/ifs/abuzar_asphalt_albedo.png
?? assets/ifs/abuzar_sidewalk_albedo.png
?? assets/ifs/football_ball_albedo_equirectangular.png
?? assets/ifs/mobile/README.md
?? assets/ifs/mobile/abuzar_asphalt_albedo.png
?? assets/ifs/mobile/abuzar_sidewalk_albedo.png
?? assets/ifs/mobile/football_ball_albedo_equirectangular.png
?? cmake/EmbedFile.cmake
?? skills/kimia-engine-dev/SKILL.md
```
</details>
