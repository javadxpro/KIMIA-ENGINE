# اجرای موتور KIMIA روی Termux (اندروید)

این راهنما فرض می‌کند یک گوشی اندروید با **Termux** داری و می‌خواهی موتور را همان‌جا بسازی و اجرا کنی — بدون نصب APK، بدون کامپیوتر؛ همان باینری `kimia_world` که روی لینوکس/ویندوز اجرا می‌شود، روی خود گوشی.

> **چطور کار می‌کند:** `kimia_world` یک سرور وب کوچک بالا می‌آورد. مرورگر گوشی صفحهٔ `http://127.0.0.1:8080` را باز می‌کند؛ آن صفحه فریم‌ها را به‌صورت JPEG از `/frame.jpg` می‌گیرد و لمس‌ها/دکمه‌ها را به موتور برمی‌گرداند. موتور اول سعی می‌کند GPU گوشی را از راه `libEGL`/`libGLESv3` سیستم (بدون پنجره) بگیرد؛ اگر اندروید اجازه نداد، همان صحنه را با رسترایزر CPU می‌کشد. تصویر در هر دو حالت یکی است، فقط سرعت فرق می‌کند؛ `--gpuinfo` می‌گوید کدام فعال است.
>
> APK بومی (با `SurfaceView`) مسیر دیگری است و در [Android.md](Android.md) توضیح داده شده.

---

## ۱. پیش‌نیاز

- **Termux از F-Droid** (یا GitHub Releases خود Termux). نسخهٔ Play Store قدیمی است و مخازنش کار نمی‌کند.
- اینترنت برای `pkg` و `git clone`.
- **حدود ۲ گیگابایت** فضای آزاد (clang + cmake + سورس + بیلد).
- گوشی **ARM64** (عملاً هر گوشی ۲۰۱۸ به بعد). RAM کم (۳–۴ گیگابایت)؟ مشکلی نیست، فقط بیلد را با `--jobs=2` بزن (بخش ۴).

## ۲. آماده‌سازی Termux (یک بار)

```bash
pkg update -y && pkg upgrade -y
pkg install -y git clang cmake ninja
```

همین چهار بسته کافی است. (`python` فقط برای اسکریپت‌های کمکی `Tools/*.py` لازم است، نه برای ساختن و اجرای موتور.)

اختیاری:

```bash
termux-wake-lock        # سرور با خاموش شدن صفحه نخوابد (یک بار در هر نشست)
termux-setup-storage    # فقط اگر می‌خواهی فایل‌های خروجی را روی حافظهٔ گوشی ببینی
```

## ۳. کلون کردن ریپو

موتور کامل روی شاخه‌های `arena/*` است؛ `main` فقط اسکلت اولیه را دارد. شاخهٔ کنونی **`arena/76a3226d-kimia-engine`** است:

```bash
cd ~
git clone https://github.com/javadxpro/KIMIA-ENGINE.git
cd KIMIA-ENGINE
git checkout arena/76a3226d-kimia-engine
```

- clone قبلی داری؟ `cd ~/KIMIA-ENGINE && git fetch origin && git checkout arena/76a3226d-kimia-engine && git pull`
- ZIP شاخه را از GitHub دانلود کرده‌ای (پوشهٔ `KIMIA-ENGINE-arena-76a3226d-kimia-engine`)؟ کار می‌کند، ولی برای گرفتن تغییرات بعدی باید دوباره دانلود کنی؛ با `git clone` یک `git pull` کافی است.
- نام شاخه عوض شده؟ `git branch -r | grep arena` و آخرین `arena/*` را checkout کن. (اسکریپت بیلد هم اگر ببیند روی شاخهٔ اشتباهی هستی، خودش به شاخهٔ `arena/*` می‌رود.)

## ۴. بیلد (یک دستور)

```bash
bash Tools/termux_build.sh
```

اسکریپت به ترتیب:

1. چک می‌کند سورس کامل موتور هست (`Engine/World/`)؛ اگر نبود، به شاخهٔ `arena/*` سوئیچ می‌کند.
2. هر ابزاری که نصب نبود را با `pkg install` نصب می‌کند (و cmake خراب را تعمیر می‌کند).
3. `cmake -B build -DKIMIA_WERROR=ON -DCMAKE_BUILD_TYPE=Release` با Ninja.
4. `cmake --build build -jN` — روی Termux حداکثر ۴ کامپایل هم‌زمان، تا گوشی از RAM خالی نشود.
5. `build/bin/kimia_tests` را اجرا می‌کند؛ باید سبز بگوید (نسخهٔ 0.42.2: **720/720**).

زمان: روی یک گوشی میان‌رده حدود ۱۰ تا ۳۰ دقیقه. اگر وسط کار قطع شد، همان دستور را دوباره بزن — `build/` می‌ماند و از همان‌جا ادامه می‌دهد.

گزینه‌ها:

| گزینه | کار |
| --- | --- |
| `--jobs=2` | کامپایل‌های هم‌زمان کمتر (گوشی‌های ۳–۴ گیگابایتی، یا وقتی بیلد با `Killed` قطع شد) |
| `--run` | بعد از بیلد و تست، همان‌جا `kimia_world` را اجرا کن |
| `--port=9090` | پورت دیگری برای `--run` (پیش‌فرض 8080) |
| `--clean` | اول `build/` را پاک کن (بیلد تمیز) |

## ۵. اجرا

از **ریشهٔ ریپو** (`~/KIMIA-ENGINE`) اجرا کن؛ `assets/`، `Worlds/` و `Profiles/` نسبت به همان‌جا پیدا می‌شوند:

```bash
./build/bin/kimia_world --port 8080
```

خروجی:

```
KIMIA World 0.31.4 serving on port 8080 | GL: ... | D3D11: off | games: ...
intro: ...
```

حالا در مرورگر گوشی (Chrome یا Firefox) باز کن:

```
http://127.0.0.1:8080
```

صفحه تصویر موتور را با منوی آن نشان می‌دهد و همه‌چیز **با دکمه‌های همان صفحه** انتخاب می‌شود:

- **دنیای جدید** → «زمین آزاد» (صحنهٔ خالی)، چهار بازی داخلی (گلف کیمیا، فوتبال خیابونی، زمین چمن، بتل گراند) یا هر `*.kimiaprofile` خودت در `Profiles/` → صفحهٔ سازنده: افزودن جسم، مدیریت اجسام، محیط، **بازی (PLAY)**، ذخیره.
- **باز کردن دنیا** → فایلی که با `--world` داده‌ای (پیش‌فرض `my_world.kimia`).
- بدون هیچ گزینه‌ای، دموی `Worlds/street_kids.kimia` بار می‌شود تا ویرایشگر خالی نباشد.

ویرایشگر کامل (Workbench: Hierarchy / Inspector / Project / قوانین / کنترل‌ها) هم روی همین سرور است:

```
http://127.0.0.1:8080/bench
```

### دنیای آمادهٔ بی‌نیاز از منابع: کوی ابوذر

برای بازی‌ای که هیچ مدل/تکسچر/صدای اضافه نمی‌خواهد، نقشهٔ ۶۶۶-قطعه‌ایِ کوی
ابوذر را باز کن. لابی و مسابقه در همان کوچه‌اند:

```bash
./build/bin/kimia_world --world Worlds/kooche_abuzar.kimia --port 8080 --width 480 --height 360 --fps 20
```

مرورگر گوشی را به `http://127.0.0.1:8080` ببر؛ در بازیِ بازشده «بازی» را انتخاب
کن. راهنمای کامل نقشه/مکانیک: [KoocheAbuzar.md](KoocheAbuzar.md).

- `--play FILE` = «بازی منتشرشده»: مستقیم وارد بازی می‌شود و `/bench` و API ویرایش را اصلاً سرو نمی‌کند.
- `--world FILE` = همان فایل داخل ویرایشگر باز می‌شود (و «ذخیره» روی همان فایل می‌نویسد). اگر فایل وجود نداشته باشد، اولین ذخیره آن را می‌سازد.
- فایل‌های دیگر: `street_iran`, `street_kids`, `street_match`, `anim_demo`, `kimia_poster`. برخی صحنه‌های قدیمی به پکِ Mixamo اشاره می‌کنند؛ کوی ابوذر مستقل است و با clone معمولی کامل کار می‌کند.

## ۶. تنظیم برای گوشی (داغی و باتری)

همهٔ این‌ها گزینهٔ خود `kimia_world` هستند (`./build/bin/kimia_world --help` فهرست کامل را می‌دهد):

```bash
./build/bin/kimia_world --port 8080 --width 480 --height 360 --fps 20 --quality 60 --no-intro
```

| گزینه | پیش‌فرض | اثر |
| --- | --- | --- |
| `--width N` / `--height N` | 640 / 480 | ابعاد فریم؛ کوچک‌تر = خنک‌تر و روان‌تر (مخصوصاً وقتی رسترایزر CPU فعال است) |
| `--fps N` | 30 | سقف فریم روی وب |
| `--quality N` | 80 | کیفیت JPEG (۱۰ تا ۱۰۰)؛ پایین‌تر = ترافیک و CPU کمتر |
| `--no-intro` | — | فیلم اینترو را رد کن |

GPU فعال است یا CPU؟

```bash
./build/bin/kimia_world --gpuinfo
```

خروجی `renderer : HARDWARE OpenGL` یا `renderer : SOFTWARE` را نشان می‌دهد. حالت SOFTWARE خطا نیست؛ فقط فریم کوچک‌تر بگیر.

## ۷. همهٔ راه با یک دستور

```bash
bash Tools/termux_build.sh --run            # بیلد + تست + اجرا روی 8080
bash Tools/termux_build.sh --run --port=9090
```

Ctrl+C سرور را می‌بندد. برای اجرای بعدی دیگر بیلد لازم نیست — فقط دستور بخش ۵.

## ۸. دسترسی از دستگاه دیگر روی همان Wi-Fi

به‌طور پیش‌فرض سرور فقط روی `127.0.0.1` گوش می‌دهد و از بیرون دیده نمی‌شود. برای بقیهٔ دستگاه‌ها:

```bash
# IP گوشی Termux
ip addr show | grep -w inet

# باز کردن روی شبکه — بدون --auth بالا نمی‌آید
./build/bin/kimia_world --port 8080 --bind 0.0.0.0 --auth yektoken-tasadofi
```

و روی دستگاه دیگر: `http://<IP گوشی>:8080/?token=yektoken-tasadofi` (توکن در یک کوکی HttpOnly می‌نشیند و از URL بعدی حذف می‌شود).

### اتاق آنلاین روی هات‌اسپات (فوتبال خیابونی ایران)

گوشی میزبان هات‌اسپات را روشن می‌کند و بروکر و بازی را بالا می‌آورد؛ مهمان‌ها با
IP میزبان (روی هات‌اسپات اندروید معمولاً `192.168.43.1`) و کد اتاق می‌نشینند:

```bash
# میزبان: اول هات‌اسپات اندروید را روشن کن؛ بروکر روی گوشیِ میزبان است
./build/bin/kimia_broker --port 1883 > broker.log 2>&1 &
./build/bin/kimia_world --world Worlds/kooche_abuzar.kimia --broker 127.0.0.1 --name رضا --port 8080 --width 480 --height 360 --fps 20
#   → hosting room XXXXXX ... — کدِ واقعی را به دوستان بده
# روی گوشی میزبان مرورگر را باز کن: http://127.0.0.1:8080

# مهمان: به همان هات‌اسپات وصل شود؛ IP میزبان را بررسی کن (معمولاً 192.168.43.1)
./build/bin/kimia_world --world Worlds/kooche_abuzar.kimia --broker 192.168.43.1 --room XXXXXX --name سارا --port 8080 --width 480 --height 360 --fps 20
# روی گوشی مهمان هم مرورگر خودش: http://127.0.0.1:8080
```

هر دو مرورگر خودشان را روی `http://127.0.0.1:8080` باز می‌کنند و کوچه را با
بچه‌های نشسته روی جدول می‌بینند. `kimia_broker --verbose` همهٔ پیام‌ها را نشان
می‌دهد و `kimia_lobby --broker <IP> --host علی --bots --start 1` بی‌بازی یک اتاق
می‌سازد تا بروکر را پیش از دورهمی بیازمایی. جزئیات در
[StreetIran.md](StreetIran.md) بخش ۳.

---

## Troubleshooting

| علامت | علت | راه‌حل |
| --- | --- | --- |
| `cmake: command not found` یا خطای `CMAKE_ROOT` | نصب نیست یا نیمه‌کاره آپدیت شده | `pkg install -y cmake`؛ برای `CMAKE_ROOT`: `pkg uninstall -y cmake && pkg install -y cmake` (اسکریپت خودش این را انجام می‌دهد) |
| بیلد وسط `World.cpp`/`WorldAiTests.cpp`/`ufbx.c` با `Killed` یا `signal 9` قطع می‌شود | RAM تمام شده (اندروید کامپایلر را می‌کشد) | `bash Tools/termux_build.sh --jobs=2` (یا `--jobs=1`)؛ از همان‌جا ادامه می‌دهد |
| `No space left on device` | فضای Termux پر است | `pkg clean`؛ فضا آزاد کن؛ `--clean` فقط اگر لازم شد |
| `this checkout has no KIMIA World` | روی `main` هستی | اسکریپت خودش سوئیچ می‌کند؛ دستی: `git checkout arena/76a3226d-kimia-engine` |
| تست‌ها قرمز شدند | از پوشهٔ دیگری اجرا شده یا سورس ناقص است | `cd ~/KIMIA-ENGINE && git pull && bash Tools/termux_build.sh`؛ اگر باز هم: `--clean` |
| `Address already in use` | پورت 8080 گرفته است | `--port 9090` (و همان پورت در مرورگر) |
| مرورگر سفید است | صفحه بالا نیامده یا حفاظت مرورگر | اول `http://127.0.0.1:8080/frame.jpg` را باز کن — اگر تصویر داد، سرور سالم است؛ در Firefox حالت Enhanced Tracking Protection را برای این آدرس خاموش کن |
| فریم‌ها کند هستند / گوشی داغ می‌کند | رسترایزر CPU یا فریم بزرگ | `--width 480 --height 360 --fps 20 --quality 60`؛ `--gpuinfo` را ببین |
| `--gpuinfo` می‌گوید `SOFTWARE GL (a CPU rasteriser behind EGL)` یا `glxinfo -B` می‌گوید `Accelerated: no` | GL هست ولی GPU نیست: Mesa با `llvmpipe` روی CPU می‌کشد، و مسیر GLِ موتور هم همان CPU است با یک readPixele اضافه | چیزی برای بردن نیست؛ فریم را کوچک کن. GPU واقعی از دو راه می‌آید: build wasm/WebGL2 که مرورگر می‌کشدش (`Tools/kwg_wasm.sh`)، یا EGL بومیِ APK (`KIMIA_BUILD_ANDROID_JNI=ON`) — هر دو بیرونِ chroot |
| سرور با خاموش شدن صفحه می‌میرد | اندروید Termux را می‌خواباند | `termux-wake-lock` بزن و در تنظیمات اندروید بهینه‌سازی باتری Termux را خاموش کن |
| `--bind 0.0.0.0` بالا نمی‌آید | `--auth` نداده‌ای | این عمدی است؛ `--auth <token>` اضافه کن (بخش ۸) |

## `--gpuinfo` چه چیزی را اندازه می‌گیرد

```bash
./build/bin/kimia_world --gpuinfo
```

سه حالت دارد و فرقشان برای fps مهم است:

| خروجی | معنی |
| --- | --- |
| `EGL context (3.3) : no` → `renderer : SOFTWARE` | هیچ GL ای نیست (نه libGL، نه EGL). موتور با رسترایزر CPU خودش می‌کشد. روی اندروید/Termux و روی هر chroot بدون درایور طبیعی است؛ کد خروجی ۱ است. |
| `renderer : SOFTWARE GL (a CPU rasteriser behind EGL)` | EGL بالا آمد ولی پشتش `llvmpipe`/`softpipe`/`SwiftShader` است — یعنی **GL روی CPU**. موتور مسیر GL را انتخاب می‌کند و چیزی به‌دست نمی‌آورد (حتی می‌تواند کندتر باشد، چون readPixels هم اضافه می‌شود). کد خروجی ۰ است. |
| `renderer : HARDWARE OpenGL` + `GL renderer : Adreno …`/`radeonsi …` | GPU واقعی؛ همان که می‌خواهی. |

نامِ راسترایزر از `GL_RENDERER` می‌آید و تشخیصش در `kimia::glRendererIsSoftware` است (`Tests/src/RendererTests.cpp` آن را با نام‌های واقعیِ هر دو گروه قفل کرده) — چون «GL هست» با «GPU هست» یکی نیست، و `GL: yes (llvmpipe …, on CPU)` در سطر اولِ `kimia_world` هم همین را می‌گوید.

## تشخیص نسخه

```bash
./build/bin/kimia_world --version     # KIMIA 0.31.4
```

همان مقداری که در `Engine/Core/include/kimia/Version.h` است.

## گام بعدی

- **APK** نصب‌پذیر: [Android.md](Android.md).
- **EXE ویندوز**: [Windows.md](Windows.md).
- ساختار موتور و بقیهٔ راهنماها: [GettingStarted.md](GettingStarted.md).

---

## خلاصهٔ ۵ دقیقه‌ای

```bash
pkg update -y && pkg upgrade -y
pkg install -y git clang cmake ninja
cd ~ && git clone https://github.com/javadxpro/KIMIA-ENGINE.git
cd KIMIA-ENGINE && git checkout arena/76a3226d-kimia-engine
bash Tools/termux_build.sh --run          # RAM کم؟  bash Tools/termux_build.sh --jobs=2 --run
# سپس در مرورگر گوشی: http://127.0.0.1:8080   (ویرایشگر: /bench)
```


---

## Droidian (لینوکسِ دبیان‌مانند روی گوشی)

اگر روی گوشی به‌جای Termux یک ریشۀ دبیانی داری (Droidian و مانند آن)، لازم نیست
مسیر Termux را بروی: همان **مسیر لینوکس** کار می‌کند — `bash Tools/run_tests.sh`
برای تست، و `cmake --preset linux-deb` + `cpack --preset deb` برای بستۀ سیستمی
(`GettingStarted.md`). دو تفاوتِ واقعی را یادت باشد:

- `-j2`، نه `$(nproc)`. روی بردی که تاریخچۀ حرارتی دارد (مثل `vayu`/Poco X3 Pro —
  پروندۀ `DeviceVayu.md`) این انتخابِ سلیقه‌ای نیست.
- `tmux` روی خیلی از تصویرها نصب نیست؛ لازم هم نیست: کار را با `nohup … &` و
  `2>&1 | tee` به یک فایل بفرست، تا بستۀ پنجره هم کار را نکشد و هم متنش گم نشود.
  اگر ابزار ساخت را با `pip --user` نصب کرده‌ای، به کارِ پس‌زمینه `bash -lc` بده —
  PATHِ اضافه‌شدۀ دستی به پوستۀ غیرورودی نمی‌رسد.
