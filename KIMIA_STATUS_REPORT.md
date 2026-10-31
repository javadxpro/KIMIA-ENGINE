# گزارش فنی وضعیت KIMIA

تاریخ ممیزی: ۲۰۲۶-۱۰-۲۸، ساعت حدود ۲۰:۴۶ به وقت Asia/Tehran. مبنای گزارش **فایل‌های فعلی ورک‌تری** و فرمان‌های همین نوبت است، نه صرفاً مستندات یا نتایج نشست‌های قبلی. `PASS` به محدودهٔ آزمایش گفته‌شده محدود است؛ `FAIL` شکست فرمان، `PARTIAL` تأیید بخشی، `NOT TESTED` اجرا نشده، `BLOCKED` ابزار لازم غایب و `UNKNOWN` شواهد ناکافی است. وجود فایل به‌تنهایی تأیید اجرای قابلیت نیست.

## ۱. خلاصه وضعیت فعلی

- **PARTIAL — ساخت و اجرای بومی:** از کپی مستقل همین ورک‌تری، همهٔ targetهای پیش‌فرض native با GCC، Release و `-Werror` ساخته شدند؛ تست‌ها و برنامهٔ `kimia_hello` اجرا شدند. اجرای `kimia_world --play` نیز یک world فوتبال را بار کرد، ساعت مسابقه را پیش برد و JPEG معتبر از رندر نرم‌افزاری ارائه داد. تعامل انسان با بازی و کل مسابقه تأیید نشده‌اند.
- **PARTIAL — تست‌ها:** KTests تعداد **۱۱ موفق، ۰ ناموفق و ۱ skip** گزارش داد. شمارندهٔ C++ خروجی **646/646** دارد، اما دو تست GL درون آن به علت نبود درایور از بدنهٔ تست خارج شدند؛ این دو را نباید اجراشده یا تأیید GL شمرد. تست صوت FFmpeg نیز skip شد.
- **BLOCKED — وب واقعی:** `emcc`, SDK و مرورگر یافت نشدند؛ build واقعی HTML/JS/WASM/data و اجرای WebGL/گوشی انجام نشده‌اند. preset موجود است، ولی configure واقعی به toolchain مفقود رسید.
- **PARTIAL — محتوا:** world سبک شامل مدل و انیمیشن منتخب است و مسیرهای asset در شش world موجودند؛ همهٔ ۴۳۸ فایل IFS در این محیط حاضر نیستند. ابزارهای fetch و بهینه‌سازی وجود دارند، ولی مونتاژ کامل IFS و کیفیت دیداری/شنیداری تأیید نشده است.
- **BLOCKED — Game Space موردنظر:** طبق `ROADMAP.md` و `Documentation/AgentContext.md` هنوز باید به‌عنوان فضای مستقلی از Play ویرایشگر ساخته شود؛ shell وب و حالت `--play` موجود هستند، اما معادل کامل و اثبات‌شدهٔ آن محصول نیستند.
- **PARTIAL — وضعیت Git:** شاخهٔ فعال درست است، اما HEAD محلی `366071a` و ورک‌تری بسیار تغییرکرده است. رأس همان شاخه در remote به `567ae91` اشاره می‌کند؛ شیء آن commit در Git محلی یافت نشد. محتوای کاری با checkout تمیز برابر نیست؛ وضعیت دقیق و فهرست فایل‌ها در پیوست آمده است. منشأ این تفاوت از دادهٔ فعلی به‌تنهایی قطعی نیست. هیچ reset، checkout، stash، commit یا push انجام نشد.

## ۲. مشخصات محیط

| مورد | وضعیت | مشاهدهٔ واقعی |
| --- | --- | --- |
| ریشه و شاخه | PASS | `/home/user/KIMIA-ENGINE`؛ `arena/76a3226d-kimia-engine` |
| HEAD | PASS | `366071ad6c68c0126c35fdbb20cdbe8a68ae41a9`، پیام `anim: event action clips play once over the gait`، زمان commit `2026-10-02 17:10:13 +0000` |
| remote | PARTIAL | `git ls-remote` روی شاخهٔ فعلی: `567ae91fe3018b664f4c34d9dea1b36bf7afcc38`؛ commit در local object database نیست. این مشاهده اختلاف را ثابت می‌کند، نه علت یا یکسان‌بودن فایل‌های کاری با remote را. |
| تغییرات هنگام شروع | PARTIAL | ۱۵۶ فایل tracked تغییرکرده، ۳۷ tracked حذف‌شده از ورک‌تری و ۸۴ فایل untracked؛ staging خالی. `git diff --shortstat`: ‏۱۹۳ فایل، ۶۳۶۵ insertion و ۱۳۰۳۴ deletion؛ باینری‌ها به صورت خط محاسبه نمی‌شوند. تمام وضعیت‌ها در پیوست هستند. |
| سیستم‌عامل / معماری | PASS | Debian GNU/Linux 12 bookworm؛ kernel `6.1.158+`؛ `x86_64`؛ دو CPU منطقی؛ Intel Xeon @ 2.60GHz طبق `lscpu` |
| منابع | PASS | `free -h`: حافظهٔ ۳٫۸ GiB، در ابتدای ممیزی ۳٫۶ GiB در دسترس، بدون swap؛ `df -h`: حجم ۲۱ GiB و حدود ۲۰ GiB آزاد در ابتدای ممیزی. `ulimit -n` برابر ۱۰۲۴؛ این‌ها تضمین ظرفیت سایر محیط‌ها نیستند. |
| GCC/G++ | PASS | `/usr/bin/gcc` و `/usr/bin/g++` نسخهٔ Debian `12.2.0-14+deb12u1`، معادل 12.2.0 |
| Clang/Clang++ | BLOCKED | در PATH یافت نشدند. |
| CMake | PARTIAL | در PATH اولیه نبود. برای اجرای همین ممیزی، فقط CMake در `/tmp/kimia-status-tools` با pip نصب شد: **3.31.10**؛ wheel دانلودی **27.8 MB** و نصب موقت حدود **75 MiB**. ابزار سراسری نصب نشد و `/tmp` پایدار نیست. |
| Ninja / Make | PARTIAL | Ninja در PATH نبود؛ GNU Make **4.3** موجود و برای build به کار رفت. preset لینوکس صراحتاً Ninja می‌خواهد، اما اجرای مستقیم CMake با Unix Makefiles موفق شد. |
| Python / Node | PASS | `/usr/bin/python3` نسخهٔ **3.11.2**؛ `/usr/local/bin/node` نسخهٔ **v22.22.3**. |
| Emscripten | BLOCKED | `EMSDK` خالی و `emcc`, `em++`, `emcmake` در PATH یافت نشدند؛ `emcc --version` واقعاً با exit 127 شکست خورد. نسخه نامعلوم است. |
| Blender / bpy | BLOCKED | `blender` در PATH نیست؛ `python3 -c 'import bpy'` خطای `ModuleNotFoundError: No module named 'bpy'` داد. نسخه و سایر وابستگی‌های احتمالی در این Python قابل تعیین نیست. |
| مرورگر | BLOCKED | `chromium`, `chromium-browser`, `google-chrome`, `google-chrome-stable`, `firefox` در PATH پیدا نشدند؛ نبود مرورگر در همهٔ مسیرهای ممکن سیستم ثابت نشده است. |
| سایر ابزارها | PARTIAL | ImageMagick `convert`/`identify` نسخهٔ **6.9.11-60 Q16**؛ OpenSSL **3.0.20**؛ Git **2.39.5**؛ `ffmpeg`, `pkg-config`, `file` در PATH نبودند. |
| SDL / GL | PARTIAL | configure آزمایشی با SDL روشن گزارش کرد `SDL2 not found: headless-only`; `kimia_world --gpuinfo` گزارش `libGL loaded: no`, `EGL context (3.3): no` و `SOFTWARE`. متغیرهای `DISPLAY` و `WAYLAND_DISPLAY` خالی بودند. |
| محدودیت شبکه | PARTIAL | دسترسی خروجی این محیط به میزبان‌های مجاز محدود است؛ نصب CMake از PyPI و خواندن ref از GitHub موفق شد. موفقیت دانلود SDK از سایر میزبان‌ها در این نوبت آزمایش نشد. |
| خروجی‌های build | PARTIAL | هنگام شروع، `build/`، cache، خروجی و log قبلی در checkout وجود نداشتند. build تازه و log آن در `/tmp/kimia-status-build/` و کپی سورس در `/tmp/kimia-status-source/` هستند و ممکن است پس از نشست پاک شوند. |

برای جلوگیری از بازنویسی فایل‌های کاربر، build و smoke در کپی مجزا انجام شد. چون CMake هدف `kimia_generate_assets` را در هر build به `Tests/assets` می‌نویسد (`CMakeLists.txt:395-402`)، build مستقیم روی ورک‌تری برای ممیزی انتخاب نشد. پس از ساخت، SHA-256 تعداد **۳۵۶ فایل tracked/untracked موجود** بین کپی و ورک‌تری اصلی مقایسه شد: **۰ تفاوت یا فایل مفقود**. فایل‌های generated مخصوص تست در کپی مستثنا هستند؛ شمارش وضعیت Git اصلی قبل از نوشتن گزارش تغییر نکرد.

## ۳. ساختار و معماری پروژه

- **PARTIAL — هسته و runtime:** `Engine/Core`, `Engine/Math`, `Engine/Runtime/src/RuntimeLoop.cpp`, `Engine/Scene/src/SceneIO.cpp` انواع، زمان، گام ثابت و صحنه/serialization را فراهم می‌کنند. `WorldEditor` هنوز هم منطق بازی و هم بخش‌هایی از ویرایشگر را نگه می‌دارد؛ جداشدن UI از منطق به معنی runtime مستقل از کلاس ویرایشگر نیست.
- **PARTIAL — ورودی و ارائه:** `Engine/Platform/src/InputState.cpp`, `Engine/View/src/InputRouter.cpp`, `CameraController.cpp`, `RenderSceneBuilder.cpp` ورودی را به world و scene را به renderer متصل می‌کنند. در `Examples/WorldEditorApp.cpp:837-889` مسیر واقعی input → fixed tick → scene builder → camera → GL/software renderer دیده می‌شود.
- **PARTIAL — دارایی و انیمیشن:** `Engine/Assets/src/AssetPipeline.cpp`, `AssetManager.cpp`, `Engine/Graphics/src/Animator.cpp`, `Engine/World/src/Animation.cpp` بارگذاری، کش، اسکلت و bind/sample را پیوند می‌دهند. `RenderSceneBuilder.cpp:428-509` texture متریال/texture منتخب را به draw وصل می‌کند.
- **PARTIAL — فیزیک و فوتبال:** `Engine/Physics/src/Physics.cpp`, `Engine/World/src/World.cpp`, `Ai.cpp`, `Rules.cpp` پیاده‌سازی دارند و تست بومی اجرا شده؛ فیزیک عمومی کامل یا پایان یک مسابقهٔ انسانی از این نتیجه استنباط نمی‌شود.
- **PARTIAL — رندر:** `Engine/Renderer/src/SoftwareRenderer.cpp`, `Renderer.cpp`, `Shaders.cpp`, `EGL.cpp` مسیرهای نرم‌افزاری و GL/WebGL را تعریف می‌کنند؛ D3D11 در شاخهٔ Windows (`D3D11Renderer.cpp`) است. فقط مسیر نرم‌افزاری در این محیط تست واقعی شد.
- **PARTIAL — شبکه و ابزار:** `Engine/Net` شامل MQTT، لابی و `NetSession` است. `Web/webrtc-peer.js` برای مرورگر DataChannel دارد؛ `CMakeLists.txt:220-245` سوکت TCP native را در Emscripten کنار می‌گذارد. دو دستگاه، NAT و سرویس signaling واقعی آزمایش نشدند. `Engine/KGL`, `Tools/src/kimia_kgl.cpp`, `Tools/src/kimia_ktests.cpp` به‌ترتیب validator و runner تست‌اند؛ `Tests/engine.kgltest` suite را تعریف می‌کند.
- **PARTIAL — وابستگی‌ها:** C++17، C11، Threads و vendorهای `ThirdParty/ufbx`, `stb`, `dr` در CMake مشخص‌اند. SDL2 برای پنجرهٔ native اختیاری است؛ GL/EGL به محیط گرافیکی وابسته است و fallback نرم‌افزاری دارد. target وب به SDK Emscripten و WebGL2 نیاز دارد؛ سازگاری نهایی dependencyها با WASM بدون build واقعی نامعلوم است.

## ۴. جدول وضعیت قابلیت‌ها

| قابلیت | وضعیت | شواهد | آزمایش انجام‌شده |
| --- | --- | --- | --- |
| پیکربندی و build native | PASS | `CMakeLists.txt`, `/tmp/kimia-status-build/configure.log`, `build.log` | Release، GNU Make، `-Werror`، خروجی ۱۰۰٪، صفر خط `warning:` |
| تست موتور | PARTIAL | `Tests/engine.kgltest`, `Tests/src/main.cpp`, `Tests/src/RendererTests.cpp:342-399` | شمارنده 646/646، ولی دو تست GL عملاً skip شدند؛ KTests موتور واقعی `kimia_tests` را اجرا کرد. |
| مدل OBJ/FBX | PARTIAL | `Engine/Assets/src/AssetPipeline.cpp`, `Tools/src/kimia_assets.cpp` | `goal_small.obj` با ۲۴۰ مثلث و `kid_simple.fbx` با ۲۰۴ مثلث بار شدند؛ تمام مدل‌های پک کامل آزمایش نشدند. |
| متریال و تصویر | PARTIAL | `AssetPipeline.cpp:136-178,286-298`, `RenderSceneBuilder.cpp:428-509`, `RendererTests.cpp:505-628` | تست‌های بارگذاری و raster نرم‌افزاری در suite؛ در نمونهٔ OBJ متریال `paint` بدون texture و FBX منتخب بدون material گزارش شد. خروجی بصری هدف نهایی آزموده نشد. |
| نور و سایه | PARTIAL | `Engine/Renderer/src/Shaders.cpp:87-146`, `SoftwareRenderer.cpp:161-176` | تست‌های نرم‌افزاری اجرا شدند؛ دو بدنهٔ GL به دلیل driver skip شدند؛ WebGL و سایهٔ GPU تأیید نشده‌اند. |
| دوربین | PARTIAL | `Engine/View/src/CameraController.cpp`, `Examples/WorldEditorApp.cpp:837-843` | تست‌های View در C++ suite و فریم نرم‌افزاری؛ کنترل دوربین با دستگاه واقعی آزموده نشد. |
| انیمیشن و retarget | PARTIAL | `Engine/World/src/Animation.cpp:91-112,243-313`, `Engine/Graphics/src/Animator.cpp:171-205`, `Tests/src/WorldModelTests.cpp:265-291` | `kid_simple` با ۲۰ bone، `Soccer Pass` با ۶۹ bone و یک clip خوانده شدند؛ تست bind ده clip اجرا شد. `retargetable` صرف وجود حداقل یک نام bone مشترک است، نه تضمین کیفیت ژست. |
| فیزیک و gameplay | PARTIAL | `Engine/Physics/src/Physics.cpp`, `Engine/World/src/World.cpp`, `Rules.cpp`, `Ai.cpp`, `Tests/src/PhysicsTests.cpp`, `WorldMatchTests.cpp` | تست‌های C++ و پیشرفت ساعت مسابقه در smoke بومی؛ رفتار کل مسابقه، حس بازی و سخت‌افزار واقعی تأیید نشده‌اند. |
| دمو فوتبال native | PARTIAL | `Worlds/street_iran.kimia`, `Examples/WorldEditorApp.cpp:611-617,812-889` | `--play` اجرا شد، `/stats` حالت PLAY و ۳۳ object را نشان داد، clock از 3:00 به 2:59 رسید و `/frame.jpg` معتبر بود؛ مرورگر/ورودی انسان تست نشد. |
| حالت بدون UI ویرایشگر | PARTIAL | `World.cpp:1683-1687`, `WorldEditorApp.cpp:766-778` | `--play`: ‏`/bench` برابر 404 و API ویرایش `published game` برگرداند؛ در داخل هنوز از کلاس `WorldEditor` استفاده می‌شود. |
| Game Space مستقل مورد درخواست | BLOCKED | `ROADMAP.md:150`, `Documentation/AgentContext.md:14`; جست‌وجوی نام در سورس فقط مستندات را پیدا کرد. | محیط اختصاصی با این نام/قرارداد پیاده‌سازی و اجرا نشده؛ وجود web shell یا `--play` جایگزین اثبات آن نیست. |
| کیبورد و gamepad native | PARTIAL | `Engine/Platform/src/SDLWindow.cpp`, `Engine/View/src/InputRouter.cpp:42-145`, `Tests/src/ViewTests.cpp:156-198` | تست routing مصنوعی اجرا شد؛ SDL2 در این سیستم یافت نشد و keyboard/gamepad واقعی در پنجره امتحان نشد. |
| لمس وب | PARTIAL | `Web/webgl-shell.html:145-155,192-218`, `Web/touch-stick.js`, `Examples/WebGLApp.cpp:212-216` | تست Node با pointer شبیه‌سازی‌شده موفق؛ تست گوشی/مرورگر/WASM انجام نشد. |
| WebGL/WASM | BLOCKED | `CMakePresets.json:75-89`, `CMakeLists.txt:659-754`, `Examples/WebGLApp.cpp` | `emcc` یافت نشد و preset واقعی شکست خورد؛ صرف configure بومی با `EMSCRIPTEN=ON` تأیید build وب نیست. |
| شبکه و چندنفره | PARTIAL | `Engine/Net/src/NetSession.cpp`, `Web/webrtc-peer.js`, `Examples/WebGLApp.cpp:154-185,219-235` | تست C++ و mock Node موفق؛ تبادل واقعی بین دو مرورگر، NAT و یک مسابقهٔ شبکه‌ای آزموده نشد. `iceServers: []` در وب به معنای STUN/TURN پیکربندی‌شده نیست. |
| صدا | PARTIAL | `Engine/Assets/src/Audio.cpp`, `Engine/App/src/WebViewer.cpp:935-943,1120`, `Tools/optimize_audio.py` | تست‌های native صوت در suite؛ تست optimizer صدا skip به علت نبود FFmpeg؛ پخش حقیقی WebAudio/گوشی آزموده نشد. |
| دریافت کامل IFS | PARTIAL | `Tools/fetch_ifs_assets.py`, `Tools/ifs_source_manifest.json`, `Tests/test_ifs_fetch.py` | fixtureهای استخراج/هش موفق؛ دریافت واقعی این نوبت انجام نشد و پک کامل در مسیر شناخته‌شده موجود نیست. |

## ۵. نتایج واقعی build و test

### موفقیت‌ها

1. **PASS — configure native:** روی کپی `/tmp/kimia-status-source` با `Tools/run_tests.sh --build-dir /tmp/kimia-status-build -j 2`. CMake 3.31.10، GCC 12.2.0، Release، SDL2=OFF، sanitizer=OFF، Unix Makefiles؛ خروجی `Configuring done`, `Generating done`.
2. **PASS — ساخت هدف‌های پیش‌فرض native:** exit 0 و صفر `warning:` در log؛ فایل‌های `kimia_world`, `kimia_hello`, `kimia_first3d`, `kimia_golf`, `kimia_tests`, `KTests`, `kimia_assets_cli` و سایر ابزارها در `/tmp/kimia-status-build/bin/` تولید شدند. برای کد first-party نمونهٔ flags شامل `-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Wdouble-promotion -Werror` است؛ این build از WebGL و Windows نیست.
3. **PARTIAL — `Tools/run_tests.sh` و `cmake --build ... --target check`:** هر دو exit 0، نتیجهٔ KTests: `11 passed, 0 failed, 1 skipped`. مورد skip: `asset audio optimizer (missing ffmpeg)`. عبارت `646/646 tests passed` از شمارندهٔ C++ صادر شد، ولی `gl_pipeline_when_available_or_skipped` و `gl_dynamic_mesh_is_reuploaded_when_its_vertices_change` با `SKIP: no EGL/OpenGL driver on this machine` بازگشت زودهنگام داشتند. KTests زبان suite را می‌خواند و تست engine واقعی را اجرا می‌کند؛ suite خود KTests/KGL را subject تست نمی‌کند.
4. **PASS — برنامهٔ کوچک:** `kimia_hello` چاپ کرد `KIMIA HelloWindow | GL: no | window: no` و `hello window OK (640x480 frame rendered)`، exit 0؛ این خروجی پنجرهٔ قابل مشاهده یا GPU را اثبات نمی‌کند.
5. **PARTIAL — smoke بازی:** اجرای کوتاه `kimia_world --play Worlds/street_iran.kimia` روی کپی با `--bind 0.0.0.0` و token آزمایشی، 320×240، 10fps؛ `GET /stats`، HTTP 200: `PLAY | world StreetIran | game street | env asphalt | objects 33 | match 0-0 | clock 3:00` و بعد `2:59`; `/frame.jpg` HTTP 200، `image/jpeg`، ۱۰٬۳۰۵ بایت با امضاهای ابتدا/انتهای JPEG؛ `/bench` HTTP 404؛ API transport پاسخ `{"ok":false,"error":"published game"}` داد. پروسه پایان داده شد. این smoke فقط از طریق HTTP انجام شد، نه مرورگر یا ورودی انسانی.
6. **PASS — بررسی فایل‌های world:** `python3 Tools/check_world_assets.py --root . Worlds/*.kimia` → `63 references in 6 world(s)`، exit 0. بررسی فقط existence ارجاعات مستقیم است، نه صحت محتوا، ارجاعات داخل FBX/MTL یا render. `kimia_kgl validate Games/street_iran.kgame --root .` نیز exit 0 و ۳۲ ارجاع شمارش‌شده داد؛ روش و محدودهٔ شمارش این validator با checker مستقل متفاوت است.
7. **PASS — JavaScript واحد:** `node Tests/WebGLPeerTests.cjs` و `node Tests/WebGLTouchStickTests.cjs` موفق شدند؛ این‌ها mock/واحد هستند، نه WebRTC یا لمس واقعی.
8. **PARTIAL — asset نمونه:** CLI روی کپی `goal_small.obj` → ۶۰۰ رأس، ۲۴۰ مثلث، یک material؛ روی `kid_simple.fbx` → ۴۰۸ رأس، ۲۰۴ مثلث، بدون material؛ `--skeleton` برای کاراکتر ۲۰ bone/۰ clip و `Soccer Pass.fbx` ۶۹ bone/۱ clip گزارش کرد. `Tests/src/WorldModelTests.cpp` بارگذاری و شرط سازگاری ده clip را بررسی می‌کند.

### شکست‌ها و محدودیت‌های مشاهده‌شده

- **FAIL — اجرای `emcc --version`:** `emcc: command not found`, exit 127؛ علت قطعی نبود executable روی PATH است، نه اثبات نبود آن در تمام filesystem.
- **FAIL — configure واقعی preset وب:** در کپی، `cmake --preset webgl-release`، exit 1: `Could not find toolchain file: /upstream/emscripten/cmake/Modules/Platform/Emscripten.cmake`. علت مستقیم `EMSDK` خالی و ابزار غایب است. پیام‌های بعدی `CMAKE_MAKE_PROGRAM is not set` و `CMAKE_C_COMPILER not set` نیز ظاهر شدند؛ Make و GCC برای native واقعاً در دسترس‌اند، بنابراین این پیام‌های پس از خطای toolchain را به‌تنهایی دلیل نبود کامپایلر/Make ندانید.
- **FAIL — checker روی خروجی native:** `Tools/check_webgl_artifacts.py --build-dir /tmp/kimia-status-build/bin --target street`، exit 1، فایل‌های `kimia_street_demo.html/.js/.wasm/.data` را missing گزارش کرد. این دایرکتوری native است، پس این شکست نبود خروجی وب را نشان می‌دهد، نه خرابی artifact وب تولیدشده.
- **FAIL — `import bpy`:** `ModuleNotFoundError: No module named 'bpy'`. در این Python ماژول نصب نیست. `libXrender.so.1`, `libGL.so.1`, `libEGL.so.1` در مسیر معمول Debian نیز موجود نبودند؛ چون wheel مربوط به bpy اکنون نصب نیست، خطای dynamic-link آن در این نوبت بازتولید نشده و وابستگی بعدی قطعی اعلام نمی‌شود. `Documentation/IFS.md` یک خطای libXrender در محیط قبلی ثبت کرده است، نه آزمایش تازهٔ این نشست.
- **BLOCKED — audio optimizer:** executable `ffmpeg` موجود نیست؛ تست مستقیم Python نیز `OK (skipped=2)`، نه اجرای دو تست، چاپ کرد.

## ۶. وضعیت دارایی‌ها و ابزارهای سه‌بعدی

- **PARTIAL — موجودی فعلی:** `python3 Tools/asset_intake.py assets --mobile`، exit 0: ۳۷ فایل، حدود ۲۱٫۶۳ MiB؛ سه فایل اصلی IFS بزرگ‌تر از ۱۰۲۴px: آسفالت و پیاده‌رو 1254×1254، توپ 1774×887. خروجی audit گزارش‌دهنده است و exit 0 به معنی رعایت بودجه نیست. نسخه‌های `assets/ifs/mobile/` به‌ترتیب 1024×1024، 1024×1024 و 1024×512 هستند.
- **PARTIAL — انتخاب فعلی:** `assets/characters/kid_simple.fbx`، ده فایل انیمیشن موجود، مدل‌های OBJ و MTL زیر `assets/street/` و سه texture اصلی و سه variant موبایل حاضرند. `Worlds/street_iran.kimia` به انتخابی از آن‌ها ارجاع می‌دهد. ارجاعات worldها موجودند، اما هر file، UV، material و بافت تعبیه‌شده در این ممیزی جداگانه رندر و ارزیابی نشده است.
- **PARTIAL — پک کامل:** manifest دارای ۴۳۸ رکورد و مجموع **979,213,855 bytes** است؛ این اندازهٔ محتوای ثبت‌شده است، نه حجم دانلود فشرده. `/home/user/IFS-assets` و `/tmp/kimia-ifs-verified` در محیط فعلی غایب‌اند. آمار و importهای مدل‌های کامل در `Documentation/IFS.md` تاریخی‌اند و در این نوبت با خود پک تکرار نشدند. دریافت از `Tools/fetch_ifs_assets.py`، بدون overwrite و بیرون repo، راه تکرار است؛ برای آن فضای کافی و شبکه لازم است.
- **PARTIAL — ارتباط متریال:** engine از MTL/FBX اطلاعات diffuse و مسیر تصویر می‌خواند و scene builder می‌تواند آن را به draw بدهد؛ تست‌های نرم‌افزاری موجودند. `goal_small.obj` تست‌شده متریال رنگی داشت اما texture نداشت؛ مدل `kid_simple.fbx` در خروجی CLI فاقد material بود. وجود فایل MTL لزوماً نمایش درست روی GPU را ثابت نمی‌کند.
- **PARTIAL — جایگزین ساختاری Blender:** `kimia_assets_cli`, `--skeleton`, `check_world_assets.py`، `asset_intake.py` و تست‌های engine می‌توانند import، ابعاد، بعضی ارجاعات و سازگاری ابتدایی نام bone را بررسی کنند. هیچ‌کدام جای مشاهدهٔ رندر، ارزیابی وزن پوست، scale/axis یا کیفیت clip در Blender/مرورگر را نمی‌گیرند.
- **PARTIAL — ابزارها:** `Tools/optimize_assets.py` با ImageMagick نسخهٔ کپی‌محور PNG/JPEG می‌سازد و دو تست آن پاس شد. `Tools/optimize_audio.py` به FFmpeg/libvorbis نیاز دارد و در این نوبت اجرا نشد. ابزار decimation معتبر مش/انیمیشن در این ممیزی شناسایی یا اجرا نشد. `AssetPipeline.cpp:193-250` برای texture تعبیه‌شده تلاش به ایجاد فایل کنار FBX می‌کند؛ بنابراین برای import دستی، منبع را در کپی آزمایشی استفاده کنید.
- **UNKNOWN — مجوز:** وجود فایل و گفته‌های قبلی کاربر به‌تنهایی مجوز توزیع تک‌تک دارایی‌ها را اثبات نمی‌کند؛ `assets/ifs/README.md` و `Documentation/IFS.md` این مرز را ثبت کرده‌اند.

## ۷. وضعیت WebGL و WebAssembly

- **BLOCKED — toolchain واقعی:** `CMakePresets.json:75-89` مسیر toolchain را از `EMSDK` می‌گیرد؛ `Examples/WebGLApp.cpp` شامل Emscripten API و `CMakeLists.txt:659-754` دو target وب است. غیبت SDK باعث شکست configure واقعی شد؛ compile/link سازگاری تمام dependencyها تأیید نشده است.
- **PARTIAL — فقط configure ایستا:** اجرای native CMake با `-DEMSCRIPTEN=ON` در `/tmp/kimia-status-emscripten-config` موفق شد. link commandهای تولیدشده چهار جفت preload برای Kooche و چهار جفت برای Street را نشان دادند؛ سه variant موبایل به نام‌های اصلی `/assets/ifs/...` نگاشت شده‌اند. این کامپایل em++، فایل data واقعی، یا درستی runtime path نیست.
- **BLOCKED — خروجی واقعی:** `out/build/webgl-release` در شروع نبود؛ در native build نیز چهار artifact وب وجود ندارند. checker فقط وجود، غیرخالی بودن و رشتهٔ ارجاعات را می‌سنجد (`Tools/check_webgl_artifacts.py:20-42`) و fixture آن حتی bytes ساختگی دارد؛ موفقیت fixture به معنی WASM معتبر نیست.
- **NOT TESTED — مرورگر و WebGL2:** console، ایجاد context، اجرا، shader، بارگذاری منابع، heap، GPU، سازگاری Windows/Android، کنترل‌ها و نرخ فریم در مرورگر واقعی آزموده نشده‌اند. هیچ ادعای سلامت نهایی یا تجربهٔ قابل بازی نمی‌توان کرد.
- **PARTIAL — URL و MIME:** preset و CMake مسیرهای preload را تعیین می‌کنند؛ HTML helperهای JS نسبی را ارجاع می‌دهد. `python3` در محیط حاضر `mimetypes.guess_type('app.wasm')` را `application/wasm` و `.js` را `text/javascript` گزارش کرد؛ MIME و fetch واقعی سرور/مرورگر برای artifactهای موجودنبودۀ بازی آزمایش نشده‌اند. `file://` و HTTPS/secure context باید با بستهٔ واقعی بررسی شوند.
- **PARTIAL — ورودی‌ها:** callback کیبورد و bridge joystick در `Examples/WebGLApp.cpp:59-97,128-131,212-216` هستند. در جست‌وجوی entrypoint و shell، ثبت mouse callback یا خواندن physical browser gamepad API دیده نشد؛ input router از mouse/gamepad پشتیبانی می‌کند ولی اتصال سخت‌افزار آن‌ها به این entrypoint ثابت نیست. تست pointer شبیه‌سازی‌شده مستقل از WebGL است.
- **PARTIAL — شبکه:** `Web/webrtc-peer.js:326-331` از secure context و `RTCPeerConnection({iceServers: []})` استفاده می‌کند؛ تست mock پاس شده، اما LAN دو دستگاه، اینترنت، TURN/STUN، قطع/وصل و بازی کامل اثبات نشده‌اند. آنلاین نباید به سرور دائمی اختصاصی بازی وابسته شود؛ signaling/relay ثالث در صورت نیاز باید جداگانه طراحی و آزمون شود.

## ۸. وضعیت Game Space و کنترل‌ها

- **BLOCKED — تعریف هدف:** در خواستهٔ فعلی، Game Space محیط اجرای بازی کنار و مستقل از Play ویرایشگر است؛ `ROADMAP.md:150` آن را باز ثبت می‌کند. در کد فعلی نام و entrypoint مستقل با این قرارداد پیدا نشد. این نتیجه به معنای نبود تمام زیرساخت اجرایی نیست.
- **PARTIAL — اجرا بدون UI ویرایشگر:** native `--play` world را از `WorldEditor::startPublished` بار و مستقیم وارد play می‌کند؛ `/bench` و API ویرایش را در آزمون رد کرد. این محیط همچنان بر کلاس `WorldEditor` و در این smoke بر سرور WebViewer و stream JPEG متکی است؛ آن را Game Space مستقل و WebGL تلقی نکنید.
- **PARTIAL — shell بازی وب:** `Web/webgl-shell.html` joystick و دکمه‌های پرش، دویدن، دریبل، پاس و دو حرکت نمایشی دارد. `Web/touch-stick.js` ورودی آنالوگ را نرمال و از طریق `kimiaWebMove` به محورهای `InputState` می‌فرستد؛ `routeEditorInput` از آن محور به حرکت world می‌رسد. ارتباط سورس وجود دارد و منطق helper با Node تست شده، اما کل مسیر در مرورگر واقعی تست نشده است.
- **PARTIAL — ورودی فیزیکی:** native SDLWindow دارای mapping کیبورد/gamepad است و InputRouter در C++ تست شده؛ SDL در این محیط وجود ندارد. برای WebGL کیبورد callback دارد؛ gamepad واقعی و mouse برای این entrypoint نیازمند بررسی/اتصال و تست واقعی‌اند.
- **NOT TESTED — کنترل‌های ویرایشگر در عمل:** `Engine/World/web/editor.html` صفحهٔ `/bench` است و `Examples/WorldEditorApp.cpp:895-919` کنترل‌های تعریف‌شده را هنگام playing روی فریم native رسم می‌کند. نمایش/تعامل آن‌ها در مرورگر این نوبت آزموده نشد. این رفتار نباید با Game Space مورد درخواست یا تضمین نمایش joystick توسط دکمهٔ Play ویرایشگر یکی دانسته شود.
- **PARTIAL — حداقل کار تا نمونهٔ قابل بازی:** تعریف entrypoint/مرز اجرایی Game Space مستقل؛ انتخاب world و assetهای سالم، اتصال loop و ورودی واقعی و HUD، build و سرو bundle، سپس آزمون یک نفر با حرکت، پاس/شوت، گل و پایان روی مرورگر و گوشی. جزئیات و ترتیب در بخش ۱۰ است.

## ۹. موانع به ترتیب اولویت

اولویت P0 در این بخش مخصوص هدف **نمونهٔ قابل بازی WebGL/Game Space** است؛ اجرای headless بومی مستقل از بعضی از آن‌ها همین حالا ممکن است.

### P0

1. **BLOCKED — SDK و مرورگر وب واقعی**
   - شواهد/علت: خطاهای واقعی بخش ۵؛ `CMakePresets.json:79`; `emcc` روی PATH و EMSDK موجود نیست، مرورگر شناخته‌شده نیز روی PATH نیست. وابستگی‌های سیستم خاص SDK و خطای نهایی compile هنوز UNKNOWN هستند.
   - راه‌حل: فراهم‌کردن SDK فعال و مرورگر WebGL2 در محیط مجاز یا ماشین هدف؛ build هر دو target، بررسی artifact و console، سپس تست Android/Windows.
   - وابستگی/حجم: اندازهٔ دانلود SDK و مرورگر به نسخه و platform وابسته است؛ در این نوبت اندازهٔ معتبر اندازه‌گیری نشد. دانلود SDK از مسیرهای مجاز این sandbox نیز تأیید نشده.
   - محیط فعلی: **BLOCKED** برای build واقعی و مرورگر؛ بررسی ایستا ممکن است.
   - معیار: `emcc --version` موفق؛ `cmake --preset webgl-release` و target موردنظر موفق؛ چهار فایل واقعی و helperها موجود؛ مرورگر world را بدون خطای console نمایش داده و ورودی را تغییر دهد.
2. **BLOCKED — Game Space هدف وجود ندارد**
   - شواهد/علت: جست‌وجوی نام، `ROADMAP.md:150`؛ نیاز هنوز قابلیت تکمیل‌شده نیست. `--play` و web shell پایه‌اند، اما جداسازی تجربهٔ کاربری و قرارداد تعامل هنوز اثبات نشده.
   - راه‌حل: طراحی و ساخت entrypoint مستقل و نحوهٔ انتقال پروژه/بازی از editor، سپس اتصال کنترل‌ها به همان runtime؛ لازم نیست از `WorldEditor` داخلی تا پیش از جداسازی معماری کاملاً بی‌نیاز باشد، ولی UI و state آن باید روشن و آزمون شوند.
   - وابستگی/حجم: معماری ورودی و asset انتخابی؛ دانلود وابستگی جدید قطعی نیست.
   - محیط فعلی: **PARTIAL** برای طراحی/کدنویسی و تست native، **BLOCKED** برای تأیید مرورگر/گوشی.
   - معیار: خروجی مستقل باز شود، بدون زدن Play ویرایشگر world بازی را اجرا کند و joystick/دکمه‌ها در آن واقعاً به رفتار پاسخ دهند؛ آزمون دستگاه و عدم نمایش API ویرایش.
3. **PARTIAL — ناهمخوانی HEAD محلی و remote، ورک‌تری پر از تغییر**
   - شواهد/علت: بخش ۲ و پیوست؛ `ls-remote` و `git status`. علت بازسازی یا منشأ وضعیت **UNKNOWN** است و نباید حدس زد یا آن را با reset اصلاح کرد.
   - راه‌حل: پیش از تغییر Git، snapshot/تطبیق غیرمخرب محتوا و commitهای remote با همکاری کاربر؛ هیچ reset/stash/rebase/force push روی وضعیت فعلی.
   - وابستگی/حجم: خواندن ref GitHub در این نوبت موفق شد؛ حجم fetch احتمالی نامعلوم است.
   - محیط فعلی: **PARTIAL**؛ بررسی read-only شدنی است، عملیات پرخطر نباید خودکار انجام شود.
   - معیار: موجودی تغییرات و نسخهٔ مورد توافق ثبت و بدون حذف حتی یک فایل کاربر حفظ شود؛ پیش از هر عملیات بعدی صحت تطبیق تأیید شود.

### P1

1. **PARTIAL — کامل نبودن بسته و اتصال دارایی‌های IFS:** manifest و انتخاب محدود حاضرند، کل پک نیست (`Tools/ifs_source_manifest.json`, `Worlds/street_iran.kimia`). علت قطعی نبود پوشهٔ کامل در مسیرهای بررسی‌شده است؛ سلامت/مجوز دیگر فایل‌ها **UNKNOWN**. دریافت تأییدشده به مسیر جداگانه، بررسی ریگ/MTL/UV و انتخاب asset برای world لازم است. حجم محتوای manifest حدود **934 MiB**؛ حجم دانلود فشرده نامعلوم. این محیط فضای کافی اولیه و دسترسی قبلی GitHub دارد، ولی دانلود کامل در این ممیزی انجام نشد. معیار: همهٔ فایل‌های انتخاب‌شده hash/loader سالم، ارجاع درست، مقیاس و رندر تأییدشده و حقوق توزیع مشخص داشته باشند.
2. **PARTIAL — کنترل‌ها و چرخهٔ واقعی مسابقه:** ورودی تست‌شده مصنوعی است (`InputRouter.cpp`, `WebGLTouchStickTests.cjs`)، مسابقهٔ انسانی کامل انجام نشده. اتصال مرورگر و سخت‌افزار/کامل‌بودن واکنش‌ها **UNKNOWN** است. راه‌حل: آزمون move، jump، pass، shoot، HUD، گل، ساعت و نتیجه در Game Space. بدون مرورگر/گوشی **BLOCKED** برای پذیرش نهایی؛ دانلود اضافی فقط در صورت نیاز به ابزار هدف و اندازه‌اش نامعلوم. معیار: یک مسابقهٔ ثبت‌شده از شروع تا نتیجه روی هدف با کنترل‌های عملیاتی.
3. **PARTIAL — چندنفره و بازیابی:** `Web/webrtc-peer.js`, `Engine/Net`, mock tests؛ دو مرورگر واقعی، reconnect، NAT و signaling آنلاین اثبات نشده‌اند. راه‌حل: تست LAN دو دستگاه، سپس signaling قابل تعویض و STUN/TURN ثالث بدون سرور بازی دائمی. وابستگی: مرورگر، دستگاه و احتمالاً سرویس ثالث؛ حجم دانلود معتبر نامعلوم. معیار: مسابقهٔ چندنفره ثبت‌شده و مدیریت قطع/وصل با مستندات RTT/loss.
4. **PARTIAL — صدا، متن فارسی و ابزار رسانه:** audio loader و WebViewer cue وجود دارند؛ FFmpeg و پخش واقعی مرورگر/کیفیت شنیداری در این نشست غایب/تست‌نشده‌اند. `Documentation/Assets.md` و `ROADMAP.md` را ببینید. راه‌حل: نصب هدفمند FFmpeg با libvorbis در محیط توسعه، تست optimizer، سپس صوت/browser و فونت/RTL. حجم دانلود به بسته وابسته و نامعلوم؛ قابلیت پیاده‌سازی/تست fixture تا حدی ممکن است اما پذیرش صوت مرورگر **BLOCKED**. معیار: صدا در بازی و پس از تعامل مجاز مرورگر شنیده و فارسی درست دیده شود.
5. **PARTIAL — وابستگی گرافیک native/Blender:** SDL2 پیدا نشد، GL/EGL واقعی در GPU probe ناموجود و `bpy` نصب نیست. راه‌حل: نصب کتابخانه‌های مناسب محیط هدف و Blender یا Python سازگار، سپس آزمون `import bpy` و `ldd` خود binary؛ نام دقیق همهٔ کتابخانه‌های بعدی تا نصب واقعی **UNKNOWN** است. حجم وابسته به بسته‌ها و نامعلوم؛ بدون دسترسی به بستهٔ مناسب در این sandbox پذیرش **BLOCKED**. معیار: import `bpy` و بازکردن asset، context GL و دو تست GL بدون skip.

### P2

1. **PARTIAL — بهینه‌سازی runtime و دارایی:** کاهش triangle، textures تعبیه‌شده، صوت و بودجهٔ GPU هنوز کامل نیست (`Documentation/IFS.md`, `ROADMAP.md`). علت کمبود اندازه‌گیری/ابزار و کیفیت نهایی است، نه لزوماً وجود یک bug مشخص. راه‌حل: decimation با حفظ rig/UV، اندازه‌گیری حافظه و نرخ فریم بر روی دستگاه. وابستگی/حجم: Blender/ابزار و دستگاه؛ نامعلوم. محیط فعلی: audit و بهینه‌سازی تصویر شدنی، ارزیابی واقعی دستگاه **BLOCKED**. معیار: بودجهٔ تصویب‌شده، مقایسهٔ دیداری/شنیداری و profiling روی گوشی ضعیف.
2. **PARTIAL — checker خروجی وب فقط بسته‌بندی را می‌سنجد:** `Tools/check_webgl_artifacts.py` اعتبار executable WASM یا اجرای آن را بررسی نمی‌کند و fixture از bytes ساختگی استفاده می‌کند. راه‌حل پیشنهادی بعدی: بررسی magic/کامپایل و smoke واقعی مرورگر. وابستگی: artifact واقعی و runtime وب؛ حجم نامعلوم. محیط فعلی: تحلیل و تست fixture ممکن، پذیرش runtime **BLOCKED**. معیار: فایل ناقص رد، و صفحهٔ واقعی در browser load شود.
3. **PARTIAL — ناهماهنگی مستندات:** برای نمونه، متن قدیمی `Documentation/Assets.md` هنوز از «نسخه‌های کوچک‌تر تولید نشده‌اند» می‌گوید در حالی که `assets/ifs/mobile/` حاضر است؛ `ROADMAP.md` و متن‌های تاریخی ممکن است شمارندهٔ قدیمی داشته باشند. راه‌حل: پس از تثبیت status، مستندات جاری و تاریخچه را جدا کنید. وابستگی و دانلود: ندارد. محیط فعلی: ممکن است، ولی در این ممیزی طبق درخواست تغییر داده نشد. معیار: هر ادعای جاری با فایل و تست تازه هم‌خوان و تاریخچه حفظ شود.

## ۱۰. برنامهٔ پیشنهادی برای رسیدن به نمونهٔ واقعاً قابل بازی

1. **PARTIAL — ایمنی وضعیت Git:** با ثبت موجودی و مقایسهٔ غیرمخرب local/remote تصمیم بگیرید کدام tree مبناست؛ فایل‌های حذف‌شدهٔ tracked و untracked را بدون حذف یا بازنویسی حفظ کنید.
2. **BLOCKED — محیط هدف:** یک SDK Emscripten فعال و مرورگر WebGL2، و حداقل یک گوشی/دستگاه دسکتاپ فراهم کنید؛ نخست target سبک را بسازید، نه اینکه صرفاً configure بومی را build وب بنامید.
3. **PARTIAL — دارایی و world:** پک IFS را در فضای جداگانه و جدید دریافت/هش کنید؛ مواد/وابستگی‌ها/ریگ را بررسی کنید؛ یک set کوچک متناسب با بودجه را برای عمودیِ فوتبال متصل کنید. Blender یا جایگزین مناسب برای بررسی دیداری و متحرک‌سازی لازم است.
4. **BLOCKED — Game Space:** entrypoint و رابط مستقل کنار ویرایشگر تعیین شود؛ joystick و دکمه‌ها در فضای بازی متصل شوند، نه آنکه موفقیتشان از Play ویرایشگر فرض شود. keyboard، pointer/touch و gamepad واقعی به‌صورت جدا آزمون شوند.
5. **NOT TESTED — پذیرش تک‌نفره:** ثبت یک مسابقهٔ واقعی از شروع، حرکت، پاس/شوت و گل تا نتیجه؛ بررسی camera، animation، audio، افت فریم و فایل‌های بارگذاری‌شده. تست‌های native لازم‌اند، اما کافی نیستند.
6. **NOT TESTED — شبکه و کارایی:** بعد از پذیرش تک‌نفره، دو مرورگر LAN سپس شبکه‌های جدا با signaling/relay ثالث در صورت نیاز، reconnect و profiling را آزمایش کنید. هیچ سرور بازی اختصاصی دائمی پیش‌فرض نشود.

## ۱۱. فرمان‌های دقیق برای تکرار آزمایش‌ها

فرمان‌های زیر به منظور حفظ ورک‌تری، در مسیرهای جدید موقت اجرا می‌شوند. نصب CMake فقط برای محیطی لازم است که `cmake` ندارد؛ دانلود wheel در این نوبت 27.8 MB بود. نام مقصد موجود را هرگز overwrite نکنید.

```sh
cd /home/user/KIMIA-ENGINE
pwd; git branch --show-current; git log -1 --format='%H %ci %s'
git status --short --branch --untracked-files=all
git diff --shortstat; git diff --cached --stat
git ls-remote origin refs/heads/arena/76a3226d-kimia-engine

# فقط در صورت نبود CMake و با دسترسی مجاز به PyPI:
python3 -m pip install --no-cache-dir --target /tmp/kimia-status-tools 'cmake>=3.25,<4'
export PATH=/tmp/kimia-status-tools/cmake/data/bin:$PATH
cmake --version; gcc --version | head -1; python3 --version; node --version

# کپی مستقل؛ هیچ پوشهٔ موجودی را پاک یا بازنویسی نکنید.
AUDIT_SRC=$(mktemp -d /tmp/kimia-audit-source.XXXXXX)
AUDIT_BUILD=$(mktemp -d /tmp/kimia-audit-build.XXXXXX)
tar --exclude='./.git' --exclude='./build' --exclude='./build-*' \
    --exclude='./out' --exclude='./release' -cf - . | tar -xf - -C "$AUDIT_SRC"
cd "$AUDIT_SRC"
bash Tools/run_tests.sh --build-dir "$AUDIT_BUILD" -j 2
cmake --build "$AUDIT_BUILD" --target check -j 2
"$AUDIT_BUILD/bin/kimia_hello"
"$AUDIT_BUILD/bin/kimia_world" --gpuinfo
python3 Tools/check_world_assets.py --root . Worlds/*.kimia
"$AUDIT_BUILD/bin/kimia_kgl" validate Games/street_iran.kgame --root .
node Tests/WebGLPeerTests.cjs
node Tests/WebGLTouchStickTests.cjs
python3 Tools/asset_intake.py assets --mobile
python3 Tools/check_webgl_artifacts.py --build-dir "$AUDIT_BUILD/bin" --target street
```

`check_webgl_artifacts` روی پوشهٔ native انتظاراً شکست می‌خورد؛ از آن به‌عنوان تست وب موفق استفاده نکنید. `run_tests.sh` در کپی پنج fixture تولید می‌کند، پس اگر به‌جای کپی در checkout اصلی اجرا شود می‌تواند فایل‌های هم‌نام `Tests/assets` را بازنویسی کند.

برای تکرار smoke بومی، از همان shell و پوشهٔ کپی بالا، سرور را موقتاً فقط به loopback محدود کنید و پس از پیام آماده‌شدن سرور، فرمان‌های curl را اجرا کنید. این تنظیم امنِ محلی دقیقاً همان bind/auth آزمون اصلی نیست؛ در آزمون اصلی `0.0.0.0` با token موقت و درخواست‌های احرازشده استفاده شد. هیچ‌کدام آزمون مرورگر نیستند.

```sh
"$AUDIT_BUILD/bin/kimia_world" --bind 127.0.0.1 --port 18080 \
  --play Worlds/street_iran.kimia --no-intro --width 320 --height 240 --fps 10 \
  > "$AUDIT_BUILD/smoke.log" 2>&1 &
AUDIT_PID=$!
# پس از آماده‌شدن سرور؛ دو بار در فاصلهٔ زمانی جداگانه برای دیدن ساعت:
curl -i http://127.0.0.1:18080/stats
curl -i http://127.0.0.1:18080/stats
curl -i http://127.0.0.1:18080/bench
curl -sS -D "$AUDIT_BUILD/frame.headers" -o "$AUDIT_BUILD/frame.jpg" http://127.0.0.1:18080/frame.jpg
python3 -c 'import pathlib,sys; p=pathlib.Path(sys.argv[1]).read_bytes(); print(len(p), p[:2].hex(), p[-2:].hex())' "$AUDIT_BUILD/frame.jpg"
kill "$AUDIT_PID"
wait "$AUDIT_PID" 2>/dev/null || :
```

اگر پورت 18080 مشغول است پورت آزاد دیگری انتخاب کنید؛ قبل از کشتن PID دقت کنید فرمان همان پروسهٔ آزمون باشد.

برای تکرار خطای مشاهده‌شدهٔ وب در کپی، وقتی `EMSDK` واقعاً خالی است:

```sh
unset EMSDK
command -v emcc || echo 'emcc missing'
cmake --preset webgl-release                 # انتظار شکست تا نصب/فعال‌سازی SDK
python3 -c 'import bpy'                      # در این محیط ModuleNotFoundError
```

پس از فراهم‌شدن SDK، `source /path/to/emsdk/emsdk_env.sh` و `emcc --version` را در همان shell بررسی کنید؛ سپس طبق `Documentation/WebGL.md` build و checker را روی **دایرکتوری واقعی خروجی وب** اجرا کنید. بدون SDK/مرورگر این مرحله هنوز **BLOCKED** است.

## ۱۲. موارد بررسی‌نشده یا نامعلوم

- **BLOCKED:** ساخت/اجرای WASM، WebGL2 و تست مرورگر واقعی به علت نبود SDK و مرورگر؛ MIME، مسیر data، shader و ورودی روی artifact واقعی.
- **BLOCKED:** تست دو GL واقعی و پنجره/gamepad native به علت نبود GL/EGL و SDL2؛ آزمون Blender و bpy به علت نبود executable/module؛ تمام dependencyهای بعد از نصب bpy نامعلوم‌اند.
- **BLOCKED:** تست audio optimizer به علت نبود FFmpeg؛ پخش واقعی صدا، موسیقی، loop و کیفیت شنیداری آزموده نشد.
- **NOT TESTED:** دریافت کامل IFS در این نشست، تک‌تک مدل‌ها و assetهای کامل، حقوق توزیع، ظاهر نهایی، retarget تصویری و حافظهٔ GPU.
- **NOT TESTED:** Game Space مستقل، interaction انسان، کل مسابقه، بازی چندنفرهٔ واقعی، reconnect، موبایل و Windows/D3D11/Android. native HTTP smoke جای این‌ها نیست.
- **UNKNOWN:** دلیل اختلاف HEAD محلی، remote و ورک‌تری؛ سلامت نسخه‌های build قدیمی که در محیط فعلی نیستند؛ اندازهٔ دانلود دقیق SDK، Blender و مرورگر.

## پیوست: فهرست وضعیت Git هنگام شروع ممیزی

در فهرست زیر ` M` یعنی تغییر tracked در ورک‌تری، ` D` یعنی حذف tracked از ورک‌تری و `??` یعنی untracked؛ این‌ها عملیات انجام‌شده در این ممیزی نیستند. staging هنگام شروع خالی بود. خود فایل گزارش بعداً ساخته شد و در این فهرست اولیه نیست.

<details>
<summary>نمایش فهرست کامل ۲۷۷ فایل</summary>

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
?? Tests/test_package_street_web_release.py
?? Tests/test_serve_webgl_lan.py
?? Tests/test_webgl_artifact_checker.py
?? Tests/test_webgl_mobile_preload.py
?? ThirdParty/.clang-format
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
