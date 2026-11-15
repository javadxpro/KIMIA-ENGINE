# KIMIA

موتور بازی C++17 و ویرایشگر گزینه‌محور **KIMIA World** — از صفر، بدون وابستگی اجباری و بدون کتابخانهٔ غیرآزاد.

نسخهٔ فعلی موتور: **`0.42.2`** (در `Engine/Core/include/kimia/Version.h`؛ تاریخچهٔ کامل در [CHANGELOG.md](CHANGELOG.md)).

> انشعاب کاری موتور: یک شاخهٔ `arena/*` (شاخهٔ کنونی `arena/76a3226d-kimia-engine`)؛ `main` فقط اسکلت ابتدایی دارد.

---

## در یک نگاه

| قابلیت | خلاصه |
| --- | --- |
| هسته | انواع عددی، گزارش، پروفایلر، گام ثابت |
| ریاضی | `Vec2/3/4`، `Mat4`، `Quat`، دوربین — همگی header-only |
| صحنه | موجودیت‌ها با هندل ۱‌مبنا + فرمت متنی `SceneIO` (خواننده v1 تا v3؛ نویسنده کهنه‌ترین نسخه‌ای که صحنه را بیان کند) |
| فیزیک | گام ثابت ۱/۱۲۰، کره/جعبه/صفحه، برخورد دینامیک-دینامیک، باد، آب‌وهوا، کنترل‌گر کاراکتر، **تماس نفر‌به‌نفر** (وزن از جثه + سرعت ⇒ هل، تلوتلو، افتادن؛ `contact on`) |
| رندر | GL 3.3 / GLES3 / WebGL2 / D3D11 + رسترایزر نرم‌افزاری تضمینی؛ PBR، سایه، تون‌مپ |
| دارایی | OBJ، FBX، PNG/JPG، WAV/MP3/OGG/FLAC + ابزار خط فرمان |
| بازی | چهار بازی داخلی (گلف، فوتبال خیابانی، چمن، بتل گراند) فقط با فایل پروفایل |
| ویرایشگر | KIMIA Editor به سبک Unity (WebWorkbench) + منطق بصری بدون کدنویسی |
| خروجی | EXE، APK و **بستۀ لینوکس** (`.deb` با پنجرۀ بومی، یا `.tar.gz` آفلاین) تک‌فایلیِ دارایی‌جاسازی‌شده؛ صفحۀ وب/`.wasm`؛ رندر آفلاین path tracer به PNG |

## خروجی‌های آماده

«آماده» یعنی **مسیر ساختش در مخزن هست و کار می‌کند**. «روی دستگاه تأیید شده» را فقط سطری
می‌گوید که اجرا روی همان دستگاه ثبت شده باشد — و امروز تنها لینوکس چنین ثبتی دارد.

- **Windows** — یک `kimia_world.exe` خودکفا (D3D11 روی کارت گرافیک، fallback نرم‌افزاری). ساختش `pwsh Tools/package_pc_release.ps1` روی **ویندوز** است؛ **اجرای ویندوزی از این محیط تأیید نشده**.
- **Android** — یک APK بومی که روی `SurfaceView` با **GLES3** رندر می‌گیرد (fallback نرم‌افزاری)؛ بدون WebView. شمارۀ نسخۀ APK از همین `Version.h` خوانده می‌شود، پس نمی‌تواند از موتور عقب بماند. **روی گوشی تأیید نشده** — `gradle` + NDK این‌جا در دسترس نیست.
- **Linux** — دو شکل: بستۀ آفلاین `release/kimia-all-<version>.tar.gz` (با دارایی‌ها و فیلم اینترو) و بستۀ سیستمی `build-deb/kimia_<version>_amd64.deb` که برنامۀ **بومی** با پنجرۀ خودش را نصب می‌کند (مرورگر لازم نیست) + ورودی منو؛ ساخت بستۀ دوم `libsdl2-dev` را لازم دارد و بی‌آن می‌ایستد. ساخت و اجرای بومی‌اش در باکس توسعه ثبت شده (تاریخچۀ عدد در `DEMO_WORKLOG.md`)؛ **پنجرۀ واقعی روی X11/Wayland هنوز دیده نشده** — آزمونِ آن پوشه بی‌نمایشگر بود.
- **Web** — `kimia_webgl.html` + `.wasm` از preset `webgl-release`؛ با Emscripten ساخته می‌شود و اجرای مرورگرِ واقعیاش جدا از ساختش تأیید می‌خواهد.
- هر دو پیش‌تر روی **GitHub Actions** ساخته می‌شدند (آرتیفکت‌ها: `kimia-world-windows-x64` و `kimia-world-debug-apk`)؛ از 0.30 به درخواست مالک پروژه workflowها `.disabled` شده‌اند و ساخت ویندوز/اندروید دستی است.
- گیت مرجع کیفیت، اجرای محلی است: `bash Tools/run_tests.sh` (و `--sanitize` / `--tsan`).

جزئیات نصب و اجرا: [GettingStarted](Documentation/GettingStarted.md).

نقشهٔ قابل‌بازیِ مستقل از پکِ دارایی: [«کوی ابوذر»](Documentation/KoocheAbuzar.md) — اجرا با `kimia_world --world Worlds/kooche_abuzar.kimia`؛ ۶۶۶ قطعهٔ درونی، ۵v۵، لابی روی جدول و قانونِ گلِ طلایی.

---

## ساخت و تست

```bash
cmake -B build -DKIMIA_WERROR=ON      # بدون build type = Release
cmake --build build -j4
build/bin/KTests run Tests/engine.kgltest --root . --build-dir build
# KTests runs the suite declared in KGL syntax; CTest is not used.
```

یک دستور برای همهٔ چرخه (همان چیزی که CI اجرا می‌کند):

```bash
bash Tools/run_tests.sh              # Release + -Werror + KTests suite
bash Tools/run_tests.sh --sanitize   # همان تست‌ها زیر ASan + UBSan
bash Tools/run_tests.sh --tsan       # همان تست‌ها زیر ThreadSanitizer
cmake --build build --target check   # بیلد + اجرای کل تست‌ها از داخل بیلد
```

بستۀ سیستمی لینوکس (پنجرۀ بومی + ورودی منو):

```bash
sudo apt-get install -y libsdl2-dev
cmake --preset linux-deb && cmake --build --preset linux-deb
cpack --preset deb          # build-deb/kimia_<version>_amd64.deb
```

جزئیات CI، گزینه‌های بیلد و معنی هر job: [CI](Documentation/CI.md).

بیلد headless (بدون SDL2، مسیر WebViewer):

```bash
cmake -B build-nosdl -DKIMIA_ENABLE_SDL2=OFF -DKIMIA_WERROR=ON
cmake --build build-nosdl -j4
./build-nosdl/bin/kimia_world --port 8080   # سپس http://localhost:8080
```

## چهار بازی، یک موتور

همهٔ قابلیت‌ها در خود موتورند؛ هر بازی فقط یک **پروفایل** است (فایل متنی `Profiles/*.kimiaprofile` که بدون C++ قابل ویرایش است):

| بازی | پروفایل | زمین (X×Z) | توپ | ویژگی |
| --- | --- | --- | --- | --- |
| گلف کیمیا | `golf` | ۱۰×۲۴ | دقیق | حالت شوت، چند سوراخ، پار |
| فوتبال خیابانی: کوی ابوذر | `street` | ۱۶×۵ | فانتزی | ۵v۵، حرکات نمایشی |
| زمین چمن: کوی ابوذر | `grass` | ۴۰×۲۵ | دقیق | ۱۱v۱۱، قوانین، استقامت |
| بتل گراند | `battleground` | ۴۰×۴۰ | دقیق | آرنا ۴v۴، تیراندازی |

هر چهار بازی در منوی **دنیای جدید → کدام بازی؟** خود موتور هستند، درست بعد از «زمین آزاد» (صحنهٔ خالی)؛ فایل‌های `*.kimiaprofile` خودت پس از آن‌ها می‌آیند.

بازی بعدی روی همین موتور — **فوتبال خیابونی ایران**، چندنفرهٔ آنلاین بین دوستان — سند طراحی و نقشهٔ ساختش در [StreetIran](Documentation/StreetIran.md) است.

## ساختار

```
Engine/Core       هسته: انواع، گزارش، پروفایلر، گام ثابت
Engine/Runtime    RuntimeLoop: ساعت گام‌ثابت مشترک حلقهٔ بازی و ویرایشگر
Engine/Math       بردار، ماتریس، کواترنیون، دوربین (header-only)
Engine/Graphics   مش و پریمیتیوها، بیت‌مپ‌فونت، اسکلت و انیمیشن، Image
Engine/Assets     خط لولهٔ دارایی: OBJ/FBX، تصویر، صدا
Engine/Scene      صحنه و SceneIO (فرمت متنی v1–v3)
Engine/Physics    فیزیک گام‌ثابت + کنترل‌گر کاراکتر
Engine/Renderer   GL/GLES3/WebGL2/D3D11 + رسترایزر نرم‌افزاری
Engine/Platform   ورودی + پنجرهٔ اختیاری SDL2
Engine/App        بوت‌استرپ Engine + WebViewer + دارایی‌های جاسازی‌شده
Engine/View       نیمهٔ موتوریِ فریم: سازندهٔ صحنه، دوربین، مسیریاب ورودی، رویدادهای گیم‌پلی
Engine/Golf       بازی مرجع گلف
Engine/World      ویرایشگر گزینه‌محور و شبیه‌سازی بازی
Engine/Profile    پروفایل بازی (*.kimiaprofile)
Engine/Net        شبکه: MQTT 3.1.1 (کلاینت + بروکر)، TCP، لابی اتاق بازی
Engine/Raytracer  ردیاب پرتو آفلاین (PBR + GI + BVH)
Profiles/         فایل‌های بازی‌ها (قابل ویرایش)
Worlds/           صحنه‌های نمونه
Examples/         برنامه‌های نمونه و ورودی‌های CLI
Tests/            سوئیت تست
Tools/            ابزارهای بیلد/بسته‌بندی/تولید دارایی
Android/          پروژهٔ Gradle برای APK
Web/              پوستهٔ WebGL (Emscripten)
```

---

## مستندات

| سند | موضوع |
| --- | --- |
| [GettingStarted](Documentation/GettingStarted.md) | نصب، بیلد و اجرا روی هر پلتفرم + خروجی‌های CI |
| [CI](Documentation/CI.md) | jobهای CI، گزینه‌های بیلد، اجرای تست در checkout تمیز |
| [Architecture](Documentation/Architecture.md) | لایه‌های موتور و جریان داده |
| [Rendering](Documentation/Rendering.md) | مسیرهای رندر و خط لولهٔ رنگ |
| [Physics](Documentation/Physics.md) | موتور فیزیک |
| [CharacterMotor](Documentation/CharacterMotor.md) | کنترل‌گر کاراکتر: حرکت، پرش، چرخش |
| [View](Documentation/View.md) | Engine/View: سازندهٔ صحنه، دوربین، ورودی و رویدادهای فریم |
| [AssetManager](Documentation/AssetManager.md) | کش دارایی حلقهٔ فریم |
| [Perf](Documentation/Perf.md) | کارایی: اندازه‌گیری و بودجه‌ها |
| [Ai](Documentation/Ai.md) | نقش‌ها، تصمیم امتیازدهی‌شده و ابزار دیباگ هوش مصنوعی |
| [Scene](Documentation/Scene.md) | صحنه، SceneIO و قراردادهای ریاضی |
| [WorldEditor](Documentation/WorldEditor.md) | ویرایشگر و رابط کاربری |
| [Games](Documentation/Games.md) | پروفایل‌ها، گیم‌پلی و کنترل‌ها |
| [StreetIran](Documentation/StreetIran.md) | «فوتبال خیابونی ایران»: سند طراحی، معماری آنلاین، آماده‌سازی پک دارایی و فازها |
| [GameTutorial](Documentation/GameTutorial.md) | آموزش قدم‌به‌قدم ساخت اولین بازی |
| [Logic](Documentation/Logic.md) | منطق بصری، HUD، ورودی، ذرات، انتشار |
| [Animation](Documentation/Animation.md) | اسکلت، retarget و آدمک |
| [Assets](Documentation/Assets.md) | خط لولهٔ دارایی |
| [Android](Documentation/Android.md) | APK بومی (GLES3) |
| [WebGL](Documentation/WebGL.md) | Emscripten / WebGL2 |
| [KGL](Documentation/GameLanguage.md) | تعریف و build پروژه‌های بازی با زبان KIMIA |
| [Windows](Documentation/Windows.md) | بیلد PC (D3D11) |
| [PS4](Documentation/PS4.md) | لینوکس روی PS4 |
| [Termux](Documentation/Termux.md) | بیلد و اجرا روی گوشی اندروید (Termux) |
| [GettingStarted](Documentation/GettingStarted.md) | (بخش «چهار خروجی از یک کلون») نقشۀ چهار خروجی با نسخۀ تثبیت‌شدۀ ابزارشان |
| [KimiaRoadmap](Documentation/KimiaRoadmap.md) | **نقشۀ راه موتور**: ترتیب کار داخل فاز اول، پروژهٔ ۱ — با «ضرورت» و «معیار خروج» برای هر گام |
| [LifeRoadmap](Documentation/LifeRoadmap.md) | نقشۀ راه شخصی حامد (مرجع؛ دست‌نخورده) |
| [KNG](Documentation/KNG.md) · [KWG](Documentation/KWG.md) · [KGL](Documentation/GameLanguage.md) | سه زیرسیستم: بازی بومی، bundle وب، و زبان/منیفست |
| [KGLDevices](Documentation/KGLDevices.md) · [DeviceResourcesAudit](Documentation/DeviceResourcesAudit.md) | دستگاه‌های هدف و ممیزی منابعشان |
| [DeviceVayu](Documentation/DeviceVayu.md) | پروندۀ گوشیِ حامد (قفل: بدون درخواست صریح ویرایش نشود) |
| [AgentContext](Documentation/AgentContext.md) | زمینۀ کاری نشست‌های بعد: قراردادها، مسیر فایل‌ها، عددهای ثبت‌شدۀ هر دروازۀ آخر |

نقشۀ راه: [LifeRoadmap](Documentation/LifeRoadmap.md) (مرجعِ ترتیب فازها) → [KimiaRoadmap](Documentation/KimiaRoadmap.md) (ترتیب کار داخل موتور)؛ [ROADMAP.md](ROADMAP.md) نقشۀ فنیِ قدیم است و مرجع نیست. تاریخچه: [CHANGELOG.md](CHANGELOG.md).

## سبک کد

همهٔ کد دست‌اول با `.clang-format` ریشهٔ ریپو قالب‌بندی شده (Google، تورفتگی ۲،
۱۱۰ ستون). روی فایل‌هایی که دست می‌زنید `clang-format -i` بزنید؛ `ThirdParty/`
دست‌نخورده می‌ماند. کامیتِ قالب‌بندی سراسری در `.git-blame-ignore-revs` ثبت
شده — یک بار این را اجرا کنید تا `git blame` از رویش بپرد:

```sh
git config blame.ignoreRevsFile .git-blame-ignore-revs
```
