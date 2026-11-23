# گزارش ممیزی فنی موتور KIMIA

**تاریخ گزارش:** ۲۰۲۶-۱۱-۱۵  
**نسخهٔ موتور:** `0.44.0`  
**مبنای کد:** `833bdff0a5af6e9973c95f0300522852ac867b31`  
**شاخه:** `arena/7b3064db-kimia-engine`

## ۱. نتیجهٔ اصلی

KIMIA صرفاً یک اسکلت، مجموعهٔ فایل یا نمایش تصویر از سرور نیست: موتور C++ قابل‌ساخت، فیزیک و منطق قابل‌آزمون، واردکنندهٔ مدل و انیمیشن، رندر نرم‌افزاری و مسیر WebGL2/WASM واقعی دارد. با این حال **برای اعلام «موتور عمومی کامل و آمادهٔ انتشار بدون قید» شواهد کافی وجود ندارد**. تست‌های فعلی سبزند، ولی آزمون‌های هدفمند همین ممیزی چند نقض واقعی قرارداد را آشکار کردند؛ مهم‌ترینشان در تأیید KNG، اعتماد به کش استخراج، شناسهٔ صحنه، مصرف رویدادهای وب و تغییر وضعیت بازی شبکه‌ای است. یک ایراد مهم طول‌عمر اشاره‌گر در مسیر رندر GL نیز با تحلیل کد مشخص شد.

خلاصهٔ تصمیم مهندسی:

- **قابل اتکا در محدودهٔ آزموده‌شده:** ساخت Release لینوکس، بسیاری از رفتارهای واحد فیزیک/منطق/دارایی و اجرای محلی هدف فعلی وب.
- **نیازمند اصلاح قبل از اتکای محصولی:** یافته‌های A01 تا A06، به‌خصوص اعتبارسنجی واقعی KNG و طول‌عمر منابع رندر و همگامی شبکه.
- **تکمیل‌نشده یا هنوز تأییدنشده:** برابری قابلیت‌های backendها، تجربهٔ کامل فوتبال با تمام IFS، اجرای دو دستگاه واقعی، عملکرد روی گوشی/GPU، بازیابی desync و شروع آفلاین از نصب سرد.
- **نقشه‌راه تغییر نکرد؛ APK ساخته نشد؛ در این ممیزی کد اجرایی اصلاح نشده است.** پیشنهادهای انتهای گزارش تصمیم یا تغییر نقشه‌راه نیستند.

## ۲. دامنه و روش؛ «بررسی کامل» دقیقاً به چه معناست؟

### دامنهٔ پوشش

کل درخت tracked `Engine/` فهرست‌برداری و از نظر ساختار، وابستگی‌های include، اندازه و الگوهای پیاده‌سازی پویش شد: **۱۴۳ فایل و ۳۸٬۵۴۰ خط فیزیکی**، شامل header، C++ و HTML ویرایشگر. سطر خالی و توضیحات نیز در شمارش هستند؛ این عدد معیار میزان قابلیت نیست.

همچنین مسیرهای اتصال مهم در `Examples/`، `Web/`، `CMakeLists.txt`، `Tools/`، `Tests/`، wrapperهای پلتفرمی و وضعیت workflowها بررسی شدند. تمرکز خواندن عمیق و بازتولید روی runtime، صحنه/serialization، KNG، شبکه، رندر، دارایی و اتصال بازی به وب بود.

**این گزارش ادعای اثبات صوری، بازبینی دستی تک‌تک ۳۸ هزار خط با عمق یکسان، پوشش صددرصد شاخه‌های اجرایی یا نبود باگ دیگر ندارد.** فهرست تمام فایل‌ها در [engine-inventory.csv](engine-inventory.csv) است؛ SHA256 هر فایل، تعداد خط و includeهای پروژه ثبت شده تا معلوم باشد مبنای گزارش دقیقاً چه بوده است. حضور فایل در این فهرست به معنی تأیید سالم‌بودن تمام رفتارهای آن نیست.

| بخش همراه | فایل tracked | فایل کد/اسکریپت/HTML | خط فیزیکی کدِ شمارش‌شده |
|---|---:|---:|---:|
| Engine | 143 | 143 | 38,540 |
| Examples | 17 | 12 | 2,681 |
| Tools | 42 | 39 | 6,626 |
| Tests | 83 | 61 | 24,478 |
| Web | 6 | 5 | 3,320 |
| Android | 9 | 3 | 1,994 |
| cmake | 2 | 1 | 52 |
| ThirdParty | 13 | 12 | 82,033 |

اعداد جدول آخر بر اساس پسوندهای کد رایج محاسبه شده‌اند، نه تمام محتویات متنی پروژه. سورس vendorها در مرز وابستگی و تنظیمات build بررسی شد؛ **ممیزی خط‌به‌خط upstream، بررسی CVE و تأیید حقوقی لایسنس‌ها انجام نشد**. build/cache، باینری‌ها و مجموعه‌دادهٔ IFS جزو سورس موتور شمرده نشده‌اند.

### سطح شواهد

- **بازتولیدشده:** فرمان یا برنامهٔ کوچک نتیجه را در همین نوبت نشان داده است.
- **تحلیل ایستا:** مسیر مشخص کد علت را نشان می‌دهد، ولی سناریوی نهایی روی پلتفرم هدف اجرا نشده است.
- **شکاف طراحی/پوشش:** قابلیت یا تضمینی که پیاده‌سازی فعلی آن را اثبات نمی‌کند؛ با crash قطعی یکی نیست.
- **P1:** اولویت بالا پیش از انتشار مسیر مربوط؛ **P2:** نقص معتبر یا محدودیت مهم؛ **P3:** سخت‌سازی، تشخیص‌پذیری یا هزینهٔ نگهداری. این سطوح CVSS و ادعای آسیب‌پذیری قابل‌سوءاستفاده از اینترنت نیستند.

شماره‌خط‌های گزارش به commit مبنا مربوط‌اند. گزارش‌های قدیمی ریشهٔ مخزن سابقه‌اند، نه منبع وضعیت فعلی؛ برای مثال «وب مسدود است» در گزارش مهر/اکتبر دیگر توصیف درست این نسخه نیست.

## ۳. آزمون‌های انجام‌شده

### ۳.۱ ساخت و suite بومی

فرمان‌ها:

```sh
cmake --build build -j2
build/bin/KTests run Tests/engine.kgltest --root "$PWD" --build-dir "$PWD/build"
```

- تنظیمات cache: `Release`، `KIMIA_WERROR=ON`، sanitizer خاموش؛ ساخت incremental پس از تغییرات آخر موفق شد. این را build کاملاً پاک از صفر نمی‌نامیم.
- خروجی C++: **745/745 tests passed**.
- در خروجی همین suite **سه پیام `SKIP: no EGL/OpenGL driver on this machine`** وجود دارد؛ runner آزمون‌هایی را که زود return می‌کنند همچنان passed می‌شمارد. بنابراین 745 به معنی 745 بدنهٔ کاملاً اجراشده، خصوصاً برای GL، نیست (`Tests/src/main.cpp:23-27`).
- خروجی KTests: **27 passed, 0 failed, 1 skipped**؛ مورد skip‌شدهٔ سطح suite، audio optimizer به علت نبود FFmpeg است.
- بررسی نسخه/قرارداد بسته: **46/46**.
- این suite شامل تست‌های Node/Python، KNG smoke بومی، بررسی KWG و بخشی از ابزارهای دارایی است؛ تست WebRTC آن mock است، نه تماس دو دستگاه واقعی.

لاگ‌های محلی: `build/audit-2026-11-15/native-build.log` و `native-tests.log`. لاگ‌های build موقت و ignored هستند. پیشوند اشتباه `kimia_ktests` در اولین تلاش help پیدا نشد؛ فرمان واقعی با نام `KTests` اجرا و نتیجهٔ بالا از همان فرمان گرفته شد.

### ۳.۲ مرورگر واقعی

```sh
node Tools/check_web_engine_browser.cjs build/wasm-browser \
  http://127.0.0.1:18087/kimia_webgl.html build/audit-2026-11-15/webgl.png
python3 Tools/check_webgl_artifacts.py --build-dir build-web-repro/bin --target webgl
node Tests/WasmPortabilityProbeTests.cjs build/wasm-portability-probe/probe.wasm
```

خروجی موجودِ ساخته‌شده از commit مبنا دوباره در Chromium 153 اجرا شد؛ در این نوبت build پاک وب تکرار نشد. نتیجهٔ آزمون واقعی:

- دنیای `Kooche Abuzar` آماده، WebGL2 فعال و صفر خطای JavaScript صفحه.
- X بازیکن: `0 → 0.6392200095251203`.
- پس از قطع شبکه، Z: `7.2 → 6.241709985720367`؛ حرکت محلی ادامه داشت.
- فقط هفت درخواست فایل از همان میزبان: HTML، سه JS کمکی، JS موتور، data و wasm؛ خبری از دریافت فریم استریم‌شده نبود.
- packaging: **7,055,361 bytes** در HTML/JS/WASM/data؛ این عدد شامل هزینهٔ نصب ابزارهای توسعه نیست و معیار سرعت اجرا هم نیست.
- probe کوچک مستقل نیز no-import/fixed-step/replay/clamp/bounds/reset را گذراند. یک تلاش اولیه با نام اشتباه `kimia-probe.wasm` خطای ENOENT داد؛ مسیر درست `probe.wasm` بود و سپس تست پاس شد.

نتیجهٔ قابل‌حمل در [browser-result.json](browser-result.json). رندر این مرورگر در محیط آزمون نرم‌افزاری است؛ این موفقیت معادل FPS مناسب گوشی یا تأیید GPU فیزیکی نیست. در این smoke ورودی از export حرکت وارد می‌شود، نه از لمس فیزیکی؛ لمس/peer جداگانه mock-test دارند.

### ۳.۳ آزمون‌های هدفمند ممیزی

[repro.cpp](repro.cpp) و [world-repro.cpp](world-repro.cpp) بدون تغییر سورس موتور ساخته و اجرا شدند. نتایج در دو فایل `*-results.txt` کنار گزارش ثبت است:

```text
scene duplicate restored 9 then 2: find=9 (expected 2)
scene wrap: old=1 new=1 stored name=old
FixedTimeStep(NaN) accepted, steps=0
runtime .25 sec at 60Hz: executed=8 droppedSteps=0
decoded hostile axis=-1.00787 (expected >= -1)
KNG altered same-size entry survives extraction=1 skipped=2
KNG run(dryRun) accepts altered extracted cache=1
undrained one whistle: first=1 second=2
queued events=1
online R before=2,1,2 after=0,0.15,0 (no ledger frame applied)
```

بستهٔ آزمایشی دیگری نیز با payload متنی shell و checksumهای معتبر ساخته شد؛ `kimia_kng verify` به اشتباه آن را «native image for linux-x64» نامید و dry-run پذیرفت. **payload آن آزمایش اجرا نشد.** بازتولید آن در [REPRODUCE.md](REPRODUCE.md) آمده است.

## ۴. معماری و بررسی ماژول‌به‌ماژول

جریان اصلی فعلی:

```text
پلتفرم/مرورگر → InputState → InputRouter → WorldEditor
                                           ↓
                          RuntimeLoop → update → Physics / AI / Rules / Logic
                                           ↓
                      RenderSceneBuilder + CameraController → RenderScene
                                           ↓
                            GL / WebGL2 / D3D11 / Software
```

`AssetManager` مسیر cache بارگذاری Mesh/Image/SkinnedAsset است. `SceneIO` و `WorldIO` داده را نگهداری می‌کنند. `NetSession` فریم ورودی تجمیعی می‌سازد، ولی هش آن فعلاً هش وضعیت فیزیکی دنیا نیست. `KNG` ظرف اجرایی بومی وابسته به هدف است؛ `KGL` validator/manifest و `KWG` بسته‌بندی وب است. این سه را نباید با هم یا با «زبان جدید گیم‌پلی» یکی گرفت.

| ماژول | فایل / خط | آنچه واقعاً پیاده شده | ارزیابی و محدودیت |
|---|---:|---|---|
| Core | 10 / 387 | انواع، log با mutex، profiler، زمان ثابت، قواعد متن، نسخه | کوچک و قابل فهم؛ اعتبارسنجی زمان پایین‌سطح و آمار افت زمان ایراد دارد. profiler singleton ظرفیت/قفل داخلی ندارد؛ هم‌زمانی آن تضمین نشده است. |
| Math | 7 / 671 | Vec/Quat/Mat4، دوربین، PBR و ابزار ریاضی؛ header-only | هزینهٔ وابستگی کم و قابل استفاده در WASM؛ صحت تست‌شده به معنی ایمنی تمام ورودی‌های NaN/ماتریس تکین نیست. |
| Runtime | 2 / 92 | جداسازی ساعت شبیه‌سازی از رندر، pause، cap و clamp | جداسازی مفید است؛ شمارندهٔ droppedSteps در مسیر cap گزارش درست نمی‌دهد. |
| Scene | 5 / 1,264 | entity با هندل، index نام، کامپوننت‌های داده‌ای، serialization نسخه‌دار | دو باگ هندل/index بازتولید شد. این یک ECS archetype-based نیست؛ map از EntityData با optionals است. ذاتاً اشکال نیست، ولی محدودیت مقیاس دارد. |
| Physics | 2 / 2,189 | sphere/box/plane، تماس تکراری، اصطکاک و spin، sweep، character controller و تماس نفر‌به‌نفر | پیاده‌سازی واقعی و تست‌دار؛ boxها axis-aligned و بدون چرخش‌اند. کنترل‌گر کاراکتر عمداً شیب مایل را نادیده می‌گیرد (`Physics.h:121-130`). نباید موتور عمومی rigid-body کامل خوانده شود. حلقه‌های جفت‌به‌جفت با افزایش بدن‌ها هزینه دارند. |
| Graphics | 11 / 2,219 | mesh، تصویر، فونت bitmap، skeleton، sample/blend/skin و Animator | CPU skinning/retarget موجود است. سازگاری retarget با یک نام استخوان مشترک true می‌شود؛ تضمین کیفیت ژست نیست. فونت bitmap تنها 95 نویسهٔ ASCII دارد؛ مسیر HTML فارسی با این renderer یکسان نیست. |
| Assets | 6 / 1,725 | OBJ/MTL و FBX با ufbx، تصویر، WAV/MP3/OGG/FLAC، cache موفقیت و شکست | واردکننده واقعی است. بارگذاری عمدتاً synchronous و نگهداری داده در حافظه است؛ streaming/LOD خودکار از این کد ثابت نمی‌شود. resolve پروژه، sandbox امنیتی نیست: absolute path و cwd اولویت دارند. |
| Renderer | 17 / 3,303 | GL/GLES3/WebGL2، depth shadow، متریال/نور/شفافیت، نرم‌افزار، D3D11 | تنوع backend نقطهٔ قوت است؛ parity کامل ندارند. GL برای چند dynamic mesh خطر اشاره‌گر معلق دارد و hash کامل بافت به ازای draw هزینه‌ساز است. D3D11 برای normal با scale ناهمسان با GL اختلاف دارد. |
| Platform | 7 / 571 | پنجرهٔ SDL اختیاری، کیبورد/ماوس/pad و edge/held | abstraction مفید است؛ نبود SDL نباید به «پنجرهٔ native آزموده‌شده» تعبیر شود. enum/indexهای ورودی API داخلیِ trusted هستند؛ اعتبارسنجی عمومی همهٔ indexها وجود ندارد. |
| App | 7 / 1,645 | بوت موتور، انتخاب backend، WebViewer HTTP، ورودی و دارایی جاسازی‌شده | WebViewer استریم native با WASM متفاوت است. دفاع‌های موجود شامل loopback پیش‌فرض، الزام token برای bind غیرloopback، کنترل Origin/Host، timeout سه‌ثانیه، سقف 64 اتصال و upload 32MiB است. این‌ها مثبت‌اند، نه تأیید نفوذپذیری‌نداشتن کل API. |
| View | 8 / 1,217 | ساخت draw list، دوربین، route ورودی و pump رویداد | رندر از World جدا شده، ولی APIها هنوز به WorldEditor گره دارند. route ورودی ترکیبی از edit/play است؛ اتصال وب/شبکه باید مرز action را رعایت کند. |
| Profile | 2 / 1,200 | پروفایل داده‌ای توپ، زمین، تیم/نقش، تماس و AI | امکان تنظیم بدون تغییر کد را واقعاً فراهم می‌کند؛ وجود presetها اثبات balancing بازی نیست. parser/tuning با تست‌های profile پوشش دارد. |
| World | 31 / 13,977 | دنیا/ویرایشگر، فوتبال و AI، قواعد، animation، منطق بصری، HUD، dialogue، ذرات، blueprint/stage و Studio API | بزرگ‌ترین بخش، حدود 36٪ خطوط Engine. شکستن فایل‌ها مفید بوده، ولی `World.cpp` هنوز 3,226 خط و `World.h` سطح API بزرگی دارد؛ مالکیت state هنوز عمدتاً یک کلاس است. جداسازی کامل runtime مستقل از ویرایشگر انجام نشده است. |
| Net | 8 / 2,804 | TCP غیرمسدود، MQTT، broker/client، lobby و lockstep ledger | اجرا و تست واقعی محلی دارد؛ peer واقعی دو گوشی، TLS در TCP/MQTT و بازیابی snapshot اثبات نشده‌اند. hash فقط ورودی را می‌سنجد، نه world. فشار حافظه و هویت seat نیازمند سخت‌سازی است. |
| Golf | 2 / 638 | بازی مرجع گلف، زمین، charge، امتیاز/undo و فایل صحنه | پیاده‌سازی بازی مرجع است، نه هستهٔ الزامی هر بازی؛ صحت آن جدا از فوتبال است. بخشی از مفاهیمش با World/shot mode هم‌پوشانی دارد. |
| Raytracer | 2 / 603 | رندر آفلاین، BVH مثلث، RNG و PBR/GI | ماژول واقعی برای خروجی آفلاین؛ نه شتاب‌دهی سخت‌افزاری ray tracing و نه تضمین realtime. هزینهٔ ساخت/نگهداری داده برای صحنهٔ بزرگ باید جدا سنجیده شود. |
| KGL | 7 / 1,412 | lexer، manifest validator، suite runner و KWG bundling | `KGL.cpp:26-27` ترکیب world/target پشتیبانی‌شده را محدود می‌کند. KGL فعلی زبان عمومی C++-مانند نیست. KWG تستی ماژول stub 103بایتی دارد؛ با خروجی موتور 1MiB+ یکی نیست. |
| KNG | 9 / 2,623 | recipe/frontend، build با کامپایلر واقعی، container/index/checksum، runtime استخراج و اجرا | مسیر native smoke کار می‌کند؛ دو نقض جدی verify/cache و نقص argv ویندوز ثبت شد. FNV برای فساد تصادفی است، نه امضای ناشر. دستگاه بازی به کامپایلر نیاز ندارد، اما payload همچنان وابسته به OS/CPU است. |

### نکات مثبت نگهداری

۱. C++17 و C11، strict warnings یکپارچه و `WERROR` پیش‌فرض، نسخهٔ header/CMake همگام و گزینهٔ sanitizer در سطح build وجود دارد.  
۲. استفاده از کتابخانه‌های vendor مشخص و fallback نرم‌افزاری وابستگی محیطی را کاهش می‌دهد.  
۳. تبدیل input به fixed-step، جداسازی draw list و منطق قابل‌آزمون، و فرمت‌های نسخه‌دار تصمیم‌های درست‌اند.  
۴. fail-closed برای suiteای که هیچ تستی اجرا نکرده در `KGLTest.cpp:395-405` وجود دارد. در مقابل، skip بدنهٔ تست‌های GL هنوز در عدد passed پنهان می‌شود.  
۵. ابزارهای intake، fetch با hash و check بسته/دارایی از «فایل هست پس بازی کار می‌کند» فراتر رفته‌اند؛ با این حال gateهای موجود همهٔ اتصال‌های محصول را نمی‌سنجند.

## ۵. یافته‌های اولویت‌دار

### A01 — P1 — verify عمومی KNG بومی‌بودن payload را تأیید نمی‌کند

**شاهد:** `Engine/KNG/src/KngRuntime.cpp:88-113`، `Engine/KNG/src/KngRuntimeMain.cpp:64-74`؛ در مقابل `Engine/KNG/src/KngFormat.cpp:734-769` تابع سخت‌گیرانه‌تر `verifyPackage` را دارد.

`inspect` بایت‌ها/checksum و تعداد payload را بررسی می‌کند، اما `payloadMatchesTarget`/`imageForTarget` را صدا نمی‌زند. CLI برای verify از همین inspect استفاده می‌کند و متن موفقیتش ادعا می‌کند payload تصویر native است؛ `run` نیز به inspect تکیه می‌کند.

**بازتولید:** payload smoke با متن `#!/bin/sh\nexit 0\n` و padding هم‌اندازه جایگزین، checksum entry و index دوباره محاسبه شد. فرمان verify با exit صفر پیام `payload is a native image for linux-x64` داد؛ run با dry-run نیز پذیرفت.

**اثر:** قرارداد ضد تغییرپسوند KNG در reader/launcher یکسان اعمال نمی‌شود؛ build سالم بودن، سلامت تمام ورودی‌های بعدی reader را تضمین نمی‌کند. این نتیجه «شکستن امضای رمزنگاری» نیست؛ فرمت اساساً امضای ناشر ندارد.

**پیشنهاد:** یک مسیر اعتبارسنجی واحد و مشترک برای build، verify، inspect و run؛ آزمون رد ELF/PE خراب، ماشین اشتباه و متن checksum-valid. عبور از checksum نباید جای تأیید فرمت را بگیرد.

### A02 — P1 — اعتماد به اندازهٔ کش استخراج، بدون سنجش محتوای فایل اجراشونده

**شاهد:** `Engine/KNG/src/KngRuntime.cpp:129-138` و تنظیم `skipSameSize = !options.fresh` در `run`.

اگر فایل مقصد هم‌اندازهٔ entry باشد، استخراج skip می‌شود. بررسی پیشین بسته، فایل موجود در پوشهٔ `.run` را بررسی نکرده است.

**بازتولید:** یک بایت فایل استخراج‌شده عوض شد، اندازه ثابت ماند؛ استخراج دوباره آن را دست‌نخورده گذاشت و `run(dryRun)` پذیرفت. خروجی probe: `survives extraction=1` و `accepts altered extracted cache=1`.

**اثر:** اجرای بعدی می‌تواند نسخهٔ قدیمی/خراب/تغییریافتهٔ کش را به جای payload تأییدشده برگزیند. داشتن دسترسی نوشتن به پوشهٔ اجرا پیش‌شرط سناریوی دست‌کاری است؛ ادعای حملهٔ بدون این دسترسی نداریم.

**پیشنهاد:** checksum محتوا پیش از reuse، بازنویسی اتمی و تأیید فایل نهایی، پوشهٔ version/content-addressed و خصوصی. تست same-size mutation و تغییر permission نیز لازم است. `--fresh` workaround است، نه اصلاح پیش‌فرض.

### A03 — P1 — اشاره‌گرهای ذخیره‌شدهٔ dynamic mesh با رشد vector نامعتبر می‌شوند

**شاهد:** `Engine/Renderer/src/Renderer.cpp:160-167, 275-285`، `Renderer.h` عضو `std::vector<GpuMesh> dynamicMeshes_`؛ استفادهٔ بعدی از `uploads` در pass سایه و رنگ.

`render` نشانی مرجع برگشتی `meshFor(object)` را در `uploads` نگه می‌دارد. برای dynamic object بعدی، `dynamicMeshes_.emplace_back()` می‌تواند vector را جابه‌جا کند و اشاره‌گرهای قبلی را معلق کند. رزرو `uploads` از جابه‌جایی **dynamicMeshes_** جلوگیری نمی‌کند.

**قطعیت:** تحلیل ایستای مستقیم بر اساس قواعد invalidation استاندارد vector؛ crash تحت GL واقعی/ASan در این نوبت بازتولید نشد، چون تست‌های GL بومی driver ندارند و smoke فعلی وب سناریوی چند mesh پویا را الزام نمی‌کند.

**اثر:** use-after-free بالقوه هنگام اولین فریم با چند mesh پویا یا افزایش تعداد کاراکترهای poseشده؛ دقیقاً برای اتصال پک کاراکتر/انیمیشن مهم است.

**پیشنهاد:** پیش‌شماری و reserve/resize پیش از گرفتن نشانی‌ها، نگهداری index، یا container با نشانی پایدار. تست الزامی با چند کاراکتر و افزایش تعداد drawها بین فریم‌ها؛ سپس ASan با GL و مرورگر واقعی.

### A04 — P1 — کلید reset محلی می‌تواند بازی شبکه‌ای را خارج از ledger تغییر دهد

**شاهد:** `Examples/WebGLApp.cpp:149`، `Engine/View/src/InputRouter.cpp:53`، `Engine/World/src/World.cpp:1494-1507`.

router پیش از اجرای فریم canonical فراخوانی می‌شود و کلید R مستقیماً `resetBall()` را صدا می‌زند. این تابع guard شبکه ندارد و در match حتی kickoff و صف whistle را تغییر می‌دهد. بعضی actionهای دیگر مانند pass/trick/curl guard دارند؛ بنابراین ادعای «تمام actionها بدون guardند» درست نیست.

**بازتولید:** World واقعی بار شد، `setNetSeat(1)` اعمال شد؛ توپ در `(2,1,2)` قرار گرفت. route ورودی R بدون هیچ `applyNetTick` آن را به `(0,0.15,0)` برد.

**اثر:** دو طرف می‌توانند ورودی canonical یکسان ولی جهان متفاوت داشته باشند. ترکیب با A08 ممکن است DESYNC ظاهری را نیز فعال نکند.

**پیشنهاد:** مرز جدا برای کنترل‌های محلی UI و فرمان‌های شبیه‌سازی؛ reset یا در شبکه ممنوع شود یا در پروتکل canonical بیاید. تست integration هم‌زمان router + دو World + NetSession لازم است؛ تست خود ledger کافی نیست.

### A05 — P2 — overflow شناسهٔ صحنه می‌تواند هندل موجود را دوباره برگرداند

**شاهد:** `Engine/Scene/src/Scene.cpp:9-12,35-47` و پذیرش بیشینهٔ u32 در `SceneIO.cpp:139-150`.

پس از `restore(UINT32_MAX, ...)` شمارنده به ۱ برمی‌گردد. `create` نتیجهٔ `entities_.emplace` را بررسی نمی‌کند.

**بازتولید:** entity قدیمی handle=1؛ restore بالاترین شناسه؛ create بعدی باز هم 1 برگرداند و `get(1)` هنوز نام entity قدیمی داشت.

**اثر:** نقض قرارداد «شناسه یک‌بار صادر می‌شود»، ارجاع اشتباه ابزار/دنیا و ایجاد ظاهراً موفق بدون entity جدید. لازم نیست میلیاردها entity بسازیم؛ فایل با ID بزرگ برای تحریک کافی است.

**پیشنهاد:** سیاست exhaustion مشخص، جلوگیری از wrap و fail صریح هنگام عدم درج؛ تست max و max-1 و scene load چنین شناسه‌هایی.

### A06 — P2 — هدف WebGL رویدادهای gameplay را مصرف نمی‌کند؛ منطق تکرار و hookها جا می‌مانند

**شاهد:** `Examples/WebGLApp.cpp:145-207` در مقایسه با `Examples/WorldEditorApp.cpp:883-885`؛ `Engine/World/src/World.cpp:2087,3007-3010` و `Engine/View/src/GameplayEvents.cpp`.

حلقهٔ وب update/render دارد ولی `pumpGameplayEvents`، `drainEvents` و `drainTriggeredSounds` ندارد. در مقابل native pump می‌کند. `runLogic` در هر update همهٔ `events_` باقی‌مانده را دوباره به LogicInput می‌دهد. رویدادها فقط برای صدا نیستند: pump، trigger کامپوننت انیمیشن/دیالوگ را هم فعال می‌کند.

**بازتولید:** یک rule شمارنده برای whistle به World واقعی افزوده شد؛ با یک reset فقط یک whistle در صف بود، ولی دو update بدون drain، شمارنده را `1 → 2` کرد.

**اثر:** تکرار اثر rule، رشد صف در جلسهٔ طولانی و اجرا نشدن بخشی از hookهای رویدادی در مسیر وب. نبود audio sink در هدف فعلی وب نیز از وجود decoderهای Audio در Engine برطرف نمی‌شود. این را نقص دارایی‌های صوتی IFS نمی‌نامیم؛ نقص اتصال runtime است.

**پیشنهاد:** مصرف رویداد در مرز ثابت هر simulation tick، با event ID یا دو صف مستقل برای logic/presentation؛ سپس sink صدا و hookهای وب. حتی native با چند fixed-step در یک render باید از نظر تکرار رویداد آزموده شود؛ این حالت در این نوبت جدا بازتولید نشد.

### A07 — P2 — index نام برای restore نامرتب قرارداد lowest-handle را نقض می‌کند

**شاهد:** `Engine/Scene/src/Scene.cpp:44-48,125-129`؛ قرارداد در `Scene.h` و تست فعلی `Tests/src/SceneTests.cpp:366`.

`names_.emplace` اولین درج را نگه می‌دارد، نه کوچک‌ترین handle را. درج create معمولاً صعودی است؛ restore الزاماً این‌گونه نیست.

**بازتولید:** restore نام یکسان با handleهای 9 سپس 2؛ `find` مقدار 9 داد. چون cache hit نام معتبر بود، rebuild برای اصلاح اتفاق نیفتاد.

**پیشنهاد:** در indexName مقدار minimum نگهداری شود؛ تست restore نامرتب، rename به نام تکراری با handle کوچک‌تر و mutation مستقیم نام. تست‌های فعلی عمدتاً create صعودی را پوشش می‌دهند.

### A08 — P2 — ledgerHash برابری وضعیت بازی را اثبات نمی‌کند

**شاهد:** `Engine/Net/src/NetSession.cpp:135-143` و تعریف توضیحی `NetSession.h:34-45`.

هش روی body ورودی تجمیعی ساخته می‌شود؛ مکان/سرعت توپ، وضعیت بازیکنان، امتیاز، RNG، profile/world version و state منطق داخل آن نیست.

**نوع:** شکاف طراحی و دامنهٔ تشخیص، نه خطای الگوریتم hash ورودی. همان ورودی‌ها الزاماً به معنی همان state روی تمام CPU/backendها یا پس از action محلی نیستند.

**اثر:** واگرایی ناشی از action محلی مثل A04، اختلاف داده یا رفتار floating point می‌تواند با ledger یکسان باقی بماند. snapshot recovery نیز در API این ماژول پیاده نشده است.

**پیشنهاد:** state digest canonical دوره‌ای، شناسهٔ نسخه/پروفایل/دارایی در handshake، تست واگرایی عمدی دو World و سیاست resync. FNV ورودی، anti-cheat یا امضای امنیتی نیست.

### A09 — P2 — ادعاهای HASH آینده سقف/حذف تکراری ندارند

**شاهد:** `Engine/Net/src/NetSession.cpp:155-184,238-240`.

packet نوع H با طول ۱۳ پذیرفته و برای tick آینده بی‌قید به `peerClaims_` اضافه می‌شود. prune فقط گذشته را حذف می‌کند و execute هر بار کل vector را می‌گردد. برخلاف TICK که پنجرهٔ ۵۱۲تیکی دارد، این مسیر پنجرهٔ آینده ندارد.

**قطعیت:** تحلیل ایستا؛ حملهٔ فشار تا حد OOM عمداً اجرا نشد.

**اثر:** peer ناسالم/بدرفتار می‌تواند حافظه و هزینهٔ هر tick را افزایش دهد؛ بسته‌های تکراری آینده نیز نگهداری می‌شوند. علاوه بر آن receive هویت فرستنده را نمی‌گیرد؛ اعتماد به seat/host باید در لایهٔ transport اثبات شود، نه از قرارداد این API استنباط شود.

**پیشنهاد:** پنجره و سقف عددی، dedup با کلید tick/peer، رد tick نامعتبر پیش از تغییر state و سهمیهٔ transport. MQTT هم به budget اپلیکیشنی برای inbox/session/retained نیاز دارد؛ حد طول استاندارد MQTT جای budget بازی نیست.

### A10 — P2 — هزینهٔ رندر با بافت‌ها و مش‌های کامل مقیاس‌پذیری ضعیفی دارد

**شاهد:** `Engine/Renderer/src/Renderer.cpp:25-40,290-305`، `TextureSignature.h:14-32` و `GpuMesh.cpp:32-69`.

۱. امضای تمام بایت‌های تصویر **به ازای هر object بافت‌دار در هر frame** محاسبه می‌شود، حتی در cache hit. D3D11 یک cache امضای per-frame دارد، ولی GL این بهینه‌سازی را ندارد.  
۲. برای dynamic mesh، upload، GL object قبلی را destroy و buffer/VAO جدید ایجاد می‌کند؛ reusable بودن vector slot به معنی reuse خود GPU buffer نیست.  
۳. bounds سایه تمام vertexهای صحنه را هر frame پیمایش می‌کند.

**اثر:** مدل/بافت زیاد IFS ممکن است CPU، bandwidth و driver را محدود کند. مثال صرفاً محاسباتی: 100 draw با بافت مشترک RGBA 2048²، حدود 1.56GiB خواندن برای hash در هر frame ایجاد می‌کند؛ این benchmark اندازه‌گیری‌شدهٔ بازی نیست.

**پیشنهاد:** revision دارایی یا memoization per-frame برای hash، dirty flag، reuse buffer با streaming update و bounds cache. اندازه‌گیری روی GPU فیزیکی و سناریوی تمام پک لازم است؛ FPS محیط SwiftShader مبنای بودجهٔ گوشی نیست.

### A11 — P2 — قرارداد زمان پایین‌سطح و telemetry افت گام ناقص است

**شاهد:** `Engine/Core/src/Time.cpp:7-8`، `Engine/Core/include/kimia/Time.h:10-21` و `Engine/Runtime/src/RuntimeLoop.cpp:25-31`.

`FixedTimeStep` مقدار NaN و +Inf را رد نمی‌کند و `advance` ورودی منفی/NaN را مستقیماً انباشته می‌کند. wrapper جدید RuntimeLoop ورودی را بهتر کنترل می‌کند، ولی API پایین‌سطح همچنان عمومی و در ماژول‌های دیگر قابل استفاده است.

همچنین شرط `steps == 0 && hostSeconds >= fixedStep_` رویداد معمول حذف زمان بعد از رسیدن به cap را نمی‌شمارد؛ در حالت سالم fixedStep مثبت، چنین شرطی برای یک callback معتبر عملاً نمایندهٔ cap نیست.

**بازتولید:** `FixedTimeStep(NaN)` پذیرفته شد و هیچ گامی نزد. RuntimeLoop پیش‌فرض با 0.25 ثانیه فقط 8 گام اجرا کرد، زمان اضافه طبق کد حذف شد، ولی `droppedSteps=0` ماند.

**پیشنهاد:** finite/positive validation در پایین‌ترین API؛ گزارش مقدار واقعی زمان/گام‌های حذف‌شده از advance، نه حدس آن از تعداد گام صفر. تست NaN/Inf/negative و cap-frame.

### A12 — P2 — نرمال‌های D3D11 با scale غیرهمسان درست تبدیل نمی‌شوند

**شاهد:** `Engine/Renderer/src/D3D11Renderer.cpp:79-84` در برابر GL در `Renderer.cpp:221-222` و `Shaders.cpp:21-32`.

HLSL نرمال را در model سه‌درسه ضرب می‌کند؛ GL از inverse-transpose استفاده می‌کند. برای scale ناهمسان و نرمالی که روی یک محور نیست، normalize نهایی این اختلاف جهت را حل نمی‌کند.

**قطعیت:** تحلیل ریاضی/ایستا؛ خروجی بصری ویندوز در این محیط اجرا نشد.

**اثر:** نورپردازی نادرست بعضی مدل‌ها و عدم برابری دیداری backendها. پیشنهاد: normal matrix مشترک، تست non-uniform scale و screenshot مقایسه‌ای ویندوز/GL.

### A13 — P3 — argv ویندوز در launcher KNG از عضو اشتباه آغاز می‌شود

**شاهد:** `Engine/KNG/src/KngRuntime.cpp:257-265`.

vector شامل program به‌عنوان argv[0] ساخته می‌شود، اما `_spawnvp` با `argv.data() + 1` فراخوانی می‌شود. با آرگومان، اولین آرگومان کاربر نقش argv[0] می‌گیرد؛ بدون آرگومان، ابتدای آرایه null است و قرارداد CRT رعایت نمی‌شود.

**قطعیت:** تحلیل ایستا؛ MSVC/Windows این نوبت تست نشد. شدت محصولی وابسته به فعال‌بودن این مسیر است.

**پیشنهاد:** ارسال argv از ابتدای آرایه و تست executable چاپ‌کنندهٔ argc/argv روی Windows. smoke صرف `--version` برای این launcher کافی نیست.

### A14 — P3 — readHeader کل KNG را در حافظه می‌خواند، برخلاف قرارداد «header-only»

**شاهد:** `Engine/KNG/src/KngFormat.cpp:102-116,629-633` و توضیح API در `KngFormat.h`.

`readHeader` با readWholeFile ابتدا کل بسته را در string می‌گذارد؛ `ostringstream` و `text.str()` نیز هزینهٔ کپی دارند. استخراج/inspect/run می‌توانند همین کار را چند بار تکرار کنند؛ بررسی overlap نیز دوبه‌دو است.

**اثر:** بسته‌های نزدیک گیگابایت، مخصوصاً روی گوشی، قبل از خواندن یک entry می‌توانند فشار حافظهٔ بالایی بسازند. اینجا OOM عملی اجرا نشده و عدد peak RSS ادعا نمی‌شود.

**پیشنهاد:** خواندن header ثابت و index محدود از stream، اندازهٔ فایل از filesystem، اعتبارسنجی جمع‌ها به روش overflow-safe، و خواندن entry به‌صورت streaming. سقف per-file جای سقف کل بسته و بودجهٔ حافظه نیست.

## ۶. مشاهده‌های تکمیلی و محدودیت‌های محصول

### ورودی و مرز اعتماد

- decode محور در `NetSession.cpp:56-60` بایت 128 را به `-128/127 = -1.00787` تبدیل می‌کند؛ encoder خودی این بایت را تولید نمی‌کند، ولی ورودی بیرونی می‌تواند. بازتولید شد. رد یا clamp محدوده و رزرو بیت‌های buttons پیشنهاد می‌شود؛ اثر نهایی آن بر سرعت gameplay جدا اندازه‌گیری نشده است.
- AssetManager با وجود توضیحات root، absolute path را می‌پذیرد و ابتدا cwd را بررسی می‌کند (`AssetManager.cpp:75-95`). این رفتار برای سازگاری ابزار منطقی است، اما نباید sandbox فایل برای پروژهٔ غیرقابل اعتماد معرفی شود. containment مبتنی بر canonical symlink در این API تضمین نشده است.
- `Profiler` vector بدون سقف و بدون mutex دارد (`Profiler.cpp:10-15`). برای مصرف تک‌نخی با clear دوره‌ای قابل استفاده است؛ کاربرد چندنخی یا جلسهٔ بی‌clear باید سیاست جدا داشته باشد. race واقعی در این ممیزی با TSan اجرا نشده است.
- Logger callback را زیر mutex صدا می‌زند (`Log.cpp:17-23`)؛ sink بازگشتی که دوباره log کند خطر deadlock دارد. caller چنین sinkی در این نوبت اجرا نکرده؛ این نکتهٔ قرارداد API است، نه crash بازتولیدشدهٔ برنامهٔ فعلی.

### فارسی و UI

`BitmapFont.cpp:135-144,154-168` رشته را byte-by-byte با glyphهای ASCII می‌کشد؛ UTF-8 فارسی shaping/RTL ندارد. UI HTML می‌تواند فارسی را با مرورگر نمایش دهد، ولی این قابلیت خودکار به HUD پیکسلی native یا متن داخل canvas منتقل نمی‌شود. این تفاوت باید در acceptance UI فارسی لحاظ شود.

### دارایی و بازی کامل

وجود پک کامل IFS و مالکیت اعلام‌شدهٔ کاربر مورد تردید این گزارش نیست. اما هدف فعلی وب در `CMakeLists.txt:743-749` **یک world و سه بافت منتخب موبایل** preload می‌کند؛ مدل‌ها، کلیپ‌ها، موسیقی و همهٔ ۴۳۸ فایل پک از این target وارد بازی نمی‌شوند. پس «اجرای واقعی موتور در وب» درست است و «بازی کامل با کل IFS» از آن نتیجه نمی‌شود. در این ممیزی خود ۴۳۸ hash دوباره محاسبه نشد؛ تأیید دریافت قبلی با تأیید integration runtime فرق دارد.

`Animator::retargetable` در `Animator.cpp:171-179` با یک نام مشترک bone true می‌شود؛ کیفیت retarget کل مجموعه، کف پا، تماس با توپ و ظاهر تمام clipها باید جدا به‌صورت دیداری/عددی سنجیده شود. مقدار `retargetable=true` مدرک کیفیت انیمیشن نیست.

### انتشار و وابستگی‌ها

- مسیر تازهٔ Emscripten از source pinned و LLVM hash-verified واقعاً ساخته شده؛ نسخهٔ مرورگر فقط فایل‌های استاتیک می‌خواهد. ابزار توسعه روی دستگاه بازیکن لازم نیست.
- این مسیر خروجی native KNG نیست؛ WASM را با تغییر پسوند نباید KNG معرفی کرد.
- `Tools/prepare_web_toolchain.py` نسخهٔ مستقیم dependencyهای npm را pin می‌کند، ولی lock ترانزیتی مخزن ندارد؛ build byte-for-byte/reproducible supply-chain هنوز از این موفقیت ثابت نمی‌شود. Linux x64 شرط فعلی bootstrap است.
- `.github/workflows/*.yml.disabled` واقعاً غیرفعال‌اند؛ طبق README همان پوشه تصمیم مالک برای سهمیه بوده است. این را بدون مجوز نباید فعال کرد. در نتیجه gate جاری محلی است، نه CI اجراشوندهٔ هر push.
- Windows/D3D11 و Android wrapper وجود دارند، اما وجود سورسشان تأیید runtime آن‌ها نیست. در این کار APK تولید نشده است.

## ۷. شکاف‌های آزمون و پیشنهاد پذیرش فنی

این جدول پیشنهاد بازبینی است، **نه ویرایش ROADMAP**:

| حوزه | آنچه باید به gate اضافه شود | چرا تست فعلی کافی نیست؟ |
|---|---|---|
| KNG reader | متن checksum-valid، تصویر ماشین اشتباه، کش هم‌اندازهٔ خراب، فایل permission-changed، argv ویندوز | smoke عمدتاً خروجی سالمی را که خود pipeline ساخته بررسی می‌کند. |
| GL lifetime | چند dynamic mesh، عبور از ظرفیت vector، اضافه‌شدن کاراکتر بین frameها | native GL skip است؛ smoke world فعلی لزوماً کاراکترهای پک کامل را render نمی‌کند. |
| Scene | restore نامرتب، ID بیشینه، rename به duplicate پایین‌تر | create صعودی همان شرایط restore را نمی‌سازد. |
| Web integration | یک رویداد → یک اجرای logic، sound/animation/dialogue sink، جلسهٔ طولانی | ready و حرکت بازیکن صدای بازی و مصرف صف را اثبات نمی‌کند. |
| Network integration | دو World واقعی با router، reset و commandهای محلی، state digest، قطع/وصل، jitter و snapshot | یکسان‌بودن بسته‌ها با یکسان‌بودن وضعیت دنیا متفاوت است. |
| Resource limits | flood بستهٔ H، inbox MQTT، رشد retained/session، مدل/تصویر بسیار بزرگ | آزمون پیام صحیح کوچک، مقاومت به ورودی پرحجم را ثابت نمی‌کند. |
| Performance | سناریوی تمام پک روی دستگاه/GPU واقعی، بودجهٔ RAM و frame-time p50/p95/p99 | artifact کوچک و رندر نرم‌افزاری تستگاه نتیجهٔ سخت‌افزار هدف نیستند. |
| Visual parity | scale ناهمسان، شفافیت، سایه، متریال و pose در GL/D3D/software | backendهای موجود feature parity کامل ندارند. |
| Portability | Windows argv/launcher، مرورگر موبایل، touch/gamepad واقعی | mock و build-only جای اجرای پلتفرم هدف را نمی‌گیرند. |
| Test reporting | شمارندهٔ skipped مستقل در runner C++ | return زودهنگام فعلاً به passed اضافه می‌شود. |

## ۸. جمع‌بندی نهایی

**موتور پایهٔ واقعی و قابل توسعه دارد، ولی تکمیل محصول و ایمنی همهٔ مسیرها هنوز اثبات نشده است.** بزرگ‌ترین ریسک‌ها دیگر «آیا اصلاً C++ به وب می‌رود؟» نیستند؛ این قسمت اجرا شده است. ریسک اصلی اکنون درست‌بودن مرزهای اعتماد و اتصال زیرسامانه‌هاست: reader/launcher KNG، منابع پویا در رندر، مصرف یک‌بارهٔ رویداد، و برابری وضعیت واقعی دو بازیکن.

ادامهٔ منطقی از نگاه این ممیزی: ابتدا رفع و regression-test موارد P1، سپس ID/رویداد/state-digest، بعد اندازه‌گیری با دارایی‌های کامل و سخت‌افزار هدف. تا آن زمان، عبارت دقیق وضعیت این است: **«موتور و مسیر محلی وب کار می‌کنند؛ آماده‌بودن عمومی برای انتشار کامل هنوز تأیید نشده است.»**

## پیوست‌ها

- [فهرست ۱۴۳ فایل موتور با SHA256](engine-inventory.csv)
- [دستورهای بازتولید و محدودیت ایمنی آزمون‌ها](REPRODUCE.md)
- [probe مستقل Core/Runtime/Scene/Net/KNG](repro.cpp) و [خروجی](repro-results.txt)
- [probe اتصال World/Input/Logic](world-repro.cpp) و [خروجی](world-repro-results.txt)
- [نتیجهٔ مرورگر واقعی](browser-result.json)

## تکمله: نتیجهٔ ASan/UBSan همین ممیزی

بازسازی incremental مسیر `build-san` با `KIMIA_SANITIZE=ADDRESS_UNDEFINED` و `WERROR=ON` به پایان رسید؛ سپس suite با `ASAN_OPTIONS=detect_leaks=1` اجرا شد. خروجی: **745/745** در runner C++ و **27 passed, 0 failed, 1 skipped** در KTests، exit صفر. سه skip داخلی GL و skip FFmpeg همچنان برقرار بودند. در فرمان‌های build بومی و sanitizer هیچ خط `warning:` ثبت نشد؛ در suite sanitizer نیز گزارشی از ASan/UBSan مشاهده نشد.

این نتیجه محدود به مسیرهای اجراشده است: سناریوهای probe ممیزی داخل suite استاندارد نبودند، GL بومی اجرا نشد، TSan اجرا نشد و سلامت Windows/GPU فیزیکی از آن نتیجه نمی‌شود. فایل‌های موقت شواهد: `build/audit-2026-11-15/san-build.log` و `san-tests.log`.
