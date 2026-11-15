# آموزش ساخت بازی با KIMIA

این راهنما فرض می‌کند با مفاهیم بازی‌سازی (از Unity/Godot یا جای دیگر) آشنایی.
تمرکزش این است که بفهمی KIMIA چطور فکر می‌کند و اولین بازی خودت را چطور بسازی،
اجرا کنی و تحویل بدهی.

> **قاعدۀ این سند:** هر دستوری که اینجا می‌آید در مخزن **وجود دارد** و همان‌طور
> که نوشته شده اجرا می‌شود. هیچ فرمان اختراعی در این آموزش نیست. هر ادعا هم
> برچسب وضعیت دارد؛ «ساخته شد» و «روی دستگاه دیده شد» دو چیز مختلف‌اند.

---

## ۰. چهار سطحی که نباید با هم قاطی شوند

| سطح | یعنی چه | در این آموزش |
| --- | --- | --- |
| طراحی‌شده | در سند نوشته شده، کدی ندارد | هیچ گامی از آموزش روی این سطح نیست |
| پیاده‌سازی‌شده | کد و تستش در مخزن است | همهٔ دستورهای بخش «ساخت و اجرا» |
| آزموده‌شده در محیط بومی | روی لینوکسِ باکس توسعه اجرا و عددش ثبت شده | Native، تست‌ها، بستۀ آفلاین، `.deb` |
| ساخته‌شده برای مقصد / تأییدشده روی دستگاه | APK، EXE و صفحۀ وب | ساختشان دستور دارد؛ **تأیید دستگاه باز است** |

---

## ۱. فلسفۀ KIMIA

KIMIA موتوری **صحنه‌مبنا** است، مثل Unity. اما چند تفاوت بنیادین دارد:

| مفهوم | Unity / Godot | KIMIA |
| --- | --- | --- |
| تعریف صحنه | ویرایشگر گرافیکی + اسکریپت | فایل متنی ساده (`*.kimia`) |
| منطق بازی | C#/GDScript/Visual Scripting | قواعد متنی یک‌خطی (`WHEN` / `IF` / `DO`) |
| Build | یک پروژه با Scene/Asset | دنیا + پروفایل؛ وب **دو** قرارداد دارد (بخش ۶) |
| رندر GL | OpenGL/D3D | GL/GLES3/WebGL2/D3D11 + یک رستر نرم‌افزاری همیشگی |

ایده: هر بازی دو چیز دارد — **پروفایل** (قوانین بازی: زمین، سرعت، گل، دوربین) و
**دنیا** (مکان، اشیاء، بازیکن، توپ، قواعد، پنل‌ها). در عمل اما فایل *واحد*
مهم `world.kimia` است: دنیا یک کپی از پروفایل هم داخل خودش نگه می‌دارد، پس بازی
حتی اگر فایل پروفایل عوض شود همان‌طور که ساخته شد بازی می‌کند.

---

## ۲. ساختار یک پروژۀ بازی

```
my-game/
├── my-game.kimia           ← دنیا: اشیاء + پروفایلِ کپی‌شده + قاعده‌ها + پنل‌ها
├── my-game.kimiaprofile    ← اختیاری: قوانین، برای اینکه از منو قابل انتخاب باشد
└── assets/                 ← اختیاری: مدل/بافت/صدای سفارشی
```

دو فایل ضروری نیست؛ **یک فایل کافی است**: `my-game.kimia`. فایل `.kimiaprofile`
وقتی لازم می‌شود که بخواهی بازیت در منوی «بازی‌ها» دیده شود: هر `*.kimiaprofile`
در پوشۀ پروفایل‌ها بارگذاری می‌شود، و اگر `name` آن با نام یک بازیِ built-in یکی باشد،
همان بازی را بازنویسی می‌کند (پس فوتبال خیابانی بدون دست‌زدن به C++ تنظیم می‌شود).

---

## ۳. فایل پروفایل (`*.kimiaprofile`)

سینتکس خط‌مبنا، بدون آکولاد. مرجع واقعی‌اش خودِ parser است:
`Engine/Profile/src/GameProfile.cpp` (`ProfileIO::parseLine`).

قاعده‌های parser که دانستنشان نصف اشتباه‌ها را جلو می‌گیرد:

- خطی که با `#` شروع شود توضیح است.
- **کلید ناشناخته نادیده گرفته می‌شود** — نه خطا، نه هشدار. پس املا را با جدول پایین چک کن.
- خطی که یکی از مقدارهایش کم باشد **کاملاً** رد می‌شود، نه نیمه‌اعمال.
- عدد بیرون از بازه **clamp** می‌شود، نه رد.
- `name` تنها خط اجباری است.
- موتور هر عدد را با `%.6f` می‌نویسد، پس ذخیره ⇒ بارگذاری ⇒ ذخیره بیت‌به‌بیت یکی است.
  عددِ دستی هم همان‌طور بخوان (`team 1` کار می‌کند؛ `1.000000` فقط همنامِ خروجی موتور است).

| کلید | مقدار | بازه / معنا |
| --- | --- | --- |
| `name` | شناسه | فقط حروف/عدد/`_`؛ نام فایل با نام داخل فایل فرق نمی‌کند |
| `title` | متن آزاد | همان چیزی که در منو دیده می‌شود (کل متن بعد از کلید خوانده می‌شود) |
| `field` | `طول عرض` (متر) | هر دو ۴ تا ۸۰؛ ترتیب **طول แล้ว عرض** |
| `environment` | `grass` \| `sand` \| `night` \| `asphalt` | نور و حال‌وهوای صحنه |
| `surface` | `grass` \| `asphalt` \| `concrete` \| `metal` \| `wood` \| `rubber` \| `sand` | **مادۀ زمین** و تنظیم پرش/اصطکاک توپ؛ اگر `grass` باشد اصلاً نوشته نمی‌شود |
| `player` | `speed <متر/ثانیه> jump <متر>` | `jump` **ارتفاعِ اوجِ پرش** است، نه شتاب |
| `ball` | `accurate` \| `fantasy` + `choice on\|off` | توپ واقعی یا توپِ خیابانی؛ `choice` یعنی بازیکن موقع شروع انتخاب می‌کند |
| `kick` | `پایه ضریبِ‌سرعت رو‌به‌بالا` (سه عدد، هر سه در یک بازه clamp می‌شوند) | `kickBase` + `playerSpeed × kickSpeedScale` و `kickUp`؛ یعنی «ضربه چقدر محکم است، چقدر از سرعت بازیکن به آن اضافه می‌شود، چقدر بالا می‌پرد» |
| `mode` | `shot` \| `kick` | `shot` برای گلف است |
| `scoring` | `gate` \| `hole` | گل یا سوراخ |
| `par` | ۱ تا ۲۰ | فقط برای `hole` |
| `wind` | `شتاب جهت(رادیان)` | شتاب ۰ تا ۲۰؛ `0` یعنی باد به سمت `-Z` |
| `weather` | `باران خیسى` (هر دو ۰ تا ۱) | **باران و رطوبت زمین** — باد نیست؛ `wind` کلید جدا دارد |
| `time` | ساعت ۰ تا ۲۴ | ساعتِ شروع بازی (۱۲ = ظهر) |
| `team` | ۱ تا ۱۶ | نفر در هر تیم؛ ۱ = تک‌نفره |
| `match` | ثانیه، ۰ تا ۳۶۰۰ | ۰ = بدون ساعت |
| `tricks` | `on` \| `off` | حرکت نمایشی + امتیاز سبک |
| `ai` | ۰ تا ۱ | مهارتِ حریفِ رایانه: ۰ = مجسمه، ۱ = تیز |
| `camera` | `orbit` \| `chase` \| `broadcast` | **فقط همین سه**; `free` و `topdown` وجود ندارند |
| `rules` | `on` \| `off` | پرتابِ اوت، آفساید و خطا |
| `offside` | `on` \| `off` | تک‌به‌تقش |
| `stamina` | ۰ تا ۱ | چقدر زود خسته می‌شود (۰ = هیچ‌وقت) |
| `golden` | `on` | گل طلایی؛ اگر `off` باشد نوشته نمی‌شود |
| `contact` | `on` | تماس نفر‌به‌نفر (هل، تلوتلو، افتادن). پیش‌فرض خاموش و بی‌خاستخواه نوشته نمی‌شود |
| `arena` | `on` \| `off` | حالت تیراندازی سوم‌شخص |
| `weapon` | `health mag fireRate damage range reload` | برای `arena`؛ سقف‌ها: جان ۱۰۰۰، خشاب ۵۰۰، آتش ۳۰/ثانیه، آسیب ۲۰۰، برد ۵۰۰ متر، reload ۱۰ ثانیه |
| `slot` / `shape` | چیدمان | `slot <GK\|DF\|MF\|FW> <x> <عمق>` که هر دو عدد **کسری از زمین‌اند (۱..۱-)**، نه متر؛ `shape hold <0..1>` هم همین‌طور. اگر `slot` ننویسی هیچ چیدمانی قفل نمی‌شود (کوچهٔ ۵ متری عمداً نمی‌نویسد) |

### ۳.۱ مثال: فوتبال یک‌به‌یک خیابانی

همین فایل با parser واقعی خوانده می‌شود:

```ini
# KIMIA profile v1
# یک به یک روی آسفالت: ۱۶×۵، سه دقیقه
name street_one_on_one
title فوتبال خیابانی ۱v۱
field 16.000000 5.000000
environment asphalt
surface asphalt
player speed 5.000000 jump 1.800000
ball fantasy choice off
kick 3.000000 0.600000 2.000000
mode kick
scoring gate
team 1
match 180.000000
weather 0.000000 0.250000
time 17.000000
tricks on
ai 0.600000
contact on
camera broadcast
```

سه چیز که در این مثال عمدًا **نیامده**: `par` (چون `gate` است)، `rules`/`offside`
(کوچه آفساید ندارد)، و `shape` (زمین ۵ متر عرض دارد؛ چیدمان روی این راهرو
رفتار AI را خراب می‌کند — دلیلش در `Documentation/StreetIran.md`).

---

## ۴. فایل دنیا (`*.kimia`)

دنیا یک **صحنۀ SceneIO** است با چند خط `#` که فراداده‌اند. یعنی هر صحنۀ ساده‌ای
که دست‌نویس کنی بارگذاری می‌شود، و هر چیزی که دنیا می‌خواهد (پروفایل، قاعده‌ها،
پنل‌ها، کنترل‌ها) در همان فایل و به شکل توضیح می‌آید.

### ۴.۱ نسخه‌های فرمت (این را «v1» ندان)

| نسخه | چه اضافه کرد | امروز |
| --- | --- | --- |
| v1 | خط‌های موجودیت، بدون `id` | هر دنیای موجود در مخزن همین است |
| v2 | `id <n>` برای هر موجودیت | وقتی شماره‌ها ۱..N نباشند (حذف/پله) لازم می‌شود |
| v3 | `motor <speed> <accel> <air> <jump> <turn>` | موتورِ شخصیت |

خواننده همهٔ نسخه‌ها تا v3 را می‌خواند و فایلِ **جدیدتر** را رد می‌کند (به‌جای
خرد‌کردنِ بی‌سروصدا). نویسنده **کهنه‌ترین نسخه‌ای را می‌نویسد که صحنه را بیان
کند** — پس صحنۀ بدون `id` همان‌طور v1 می‌ماند. دلیلش در
[Scene](Scene.md).

### ۴.۲ خط موجودیت

```
e "<نام>" mesh <cube|plane|sphere> pos <x y z> scale <x y z>
  [id <n>] [rot <x y z w>] [color <r g b>] [rough <0..1>] [metal <0..1>]
  [alpha <0..1>] [emissive <0..1>] [texture <مسیر>] [meshfile "<مسیر>"]
  [tag <نام>] [bone …] [anim …] [sound …] [say …] [body …] [camtarget …] [motor …]
```

`plane` روی صفحهٔ افقی (X/Z) است؛ `scale` همان‌جا کشیده‌اش می‌کند.

### ۴.۳ قواعد هندسی

- **محور +X راست، +Y بالا، -Z جلو** (راستگرد، مثل OpenGL).
- **چرخش کواترنیون** به ترتیب `<x y z w>` و نرمال‌سازی می‌شود.
- **مقیاس** بردار سه‌بُردی است.
- **رنگ خطی** نوشته می‌شود (۰..۱) و موتور تبدیل می‌کند.
- کلید ناشناخته نادیده گرفته می‌شود، ولی **گزارش** می‌شود (`LoadReport`): صحنۀ
  بی‌سروصداِ کوچک‌تر همان جایی است که باگ «شیء من غیب شد» زندگی می‌کند.

### ۴.۴ مثال کامل: زمین فوتبال

```
# KIMIA scene v1
# world name MyStreet
# profile name street_one_on_one
e "Ground"    mesh plane  pos 0 0 0      scale 44 1 44     color 0.15 0.15 0.17 rough 0.95
e "Pitch"     mesh plane  pos 0 0.005 0  scale 5 1 16      color 0.30 0.28 0.26 rough 0.95
e "Wall_L"    mesh cube   pos -4 1.5 0   scale 0.5 3 17.5  color 0.55 0.27 0.18 rough 0.90
e "Wall_R"    mesh cube   pos  4 1.5 0   scale 0.5 3 17.5  color 0.55 0.27 0.18 rough 0.90
e "GoalA"     mesh cube   pos 0 0 -7     scale 1 1 1       color 0.92 0.92 0.90 rough 0.50 meshfile "assets/street/props/goal_small.obj"
e "GoalB"     mesh cube   pos 0 0  7     scale 1 1 1       color 0.88 0.86 0.82 rough 0.80 meshfile "assets/street/props/goal_small.obj"
e "Ball"      mesh sphere pos 0 0.15 0   scale 0.3 0.3 0.3 color 0.95 0.95 0.92 rough 0.30
e "Player"    mesh cube   pos 0 0 2.2    scale 1 1 1       color 0.25 0.45 0.95 rough 0.80 meshfile "assets/street/kids/kid_ali.obj"
e "Opponent"  mesh cube   pos 0 0 -2.2   scale 1 1 1       color 0.95 0.30 0.30 rough 0.80 meshfile "assets/street/kids/kid_reza.obj"
```

### ۴.۵ مدل‌های خارجی (OBJ)

`assets/street/props/`: `goal_small.obj`، `cone.obj`، `brick_stack.obj`،
`tire_stack.obj`، `bench.obj` — و `assets/street/kids/`: `kid_ali.obj`،
`kid_reza.obj`، `kid_hassan.obj`. هر کدام یک `.mtl` هم‌نام کنارشان است.

برای مدل خودت: `Tools/make_street_models.py` یا هر خروجی OBJ دیگر. فرمت
اختصاصی‌ای در کار نیست — OBJ با CCW و نرمال بیرونی. **قبل از بستۀ‌بندی** این را
بزن، چون لودر MTL گم‌شده بی‌سروصدا با متریال سفید جایگزین می‌کند:

```sh
python3 Tools/check_obj_materials.py --root . assets/street
```

---

## ۵. منطق بازی

منطق یک فایل جدا **نیست**. قاعده‌ها داخل همان فایل دنیا زندگی می‌کنند، در خطوطِ
`# rule` / `# if` / `# do` (نویسنده و خواننده: `Engine/World/src/WorldIO.cpp`).
شکل خوانا که در ویرایشگر می‌بینی این است:

```text
WHEN <رویداد>  IF <شرط>  DO <کنش>  DO <کنش>
```

- **رویدادها**: `start`، `every-frame`، `key` / `key-held`، `collision`،
  `area-enter` / `area-exit`، `timer`، `variable`، `event`.
- **کنش‌ها**: `set`، `add`، `move`، `move-to`، `rotate`، `spawn`، `destroy`،
  `sound`، `animate`، `message`، `raise`، `scene`، `effect`، `wait`، `end-game`.
  هیچ `SHOW` و هیچ `END` و هیچ بلوکی وجود ندارد؛ هر قاعده یک خط است.
- **رویدادهای بازی** اسمِ trigger دارند و لازم نیست کد بنویسی:
  `shot`، `kick`، `pass`، `save`، `holed`، `goal`، `roundover`، `whistle`،
  `tackle`، `trick`.
- **شرط فقط متغیرهای خودتان را می‌خواند** (`book`). چیزی به اسم `Ball.x` یا
  `team_a` وجود ندارد و اضافه‌اش هم نمی‌کند؛ اگر بنویسی، یک متغیر تازه از صفر
  است. امتیاز را قاعده می‌سازد، نه موتور.

مثالِ معتبر (گل که شد، یک پیام و یک صدا):

```text
WHEN start                DO set goals 0
WHEN event goal           DO add goals 1     DO sound goal
WHEN every-frame IF goals >= 3 DO message "بازی تمام شد"  DO end-game
```

نحو کامل، HUD، پنل‌ها و کنترل‌ها: [Logic](Logic.md).

---

## ۶. ساخت و اجرا — مسیرهای واقعی

هیچ‌کدام از این‌ها ابزار تازه نمی‌خواهند؛ همه در همین مخزن‌اند.

### ۶.۱ Native + ویرایشگر (توسعه)

```sh
cmake --preset linux-release
cmake --build --preset linux-release -j4
./build/bin/kimia_world --world my-game.kimia --profiles Profiles
```

بعد `http://127.0.0.1:8080` را باز کن. پرچم‌های پرکاربرد (`--help` فهرست کامل را
می‌دهد): `--port`، `--assets`، `--profiles`، `--world`، `--play`، `--no-intro`،
`--desktop` (پنجرۀ بومی؛ لازمۀ `libsdl2-dev`)، `--width/--height/--fps/--quality`
(اندازه و نرخ فریم **سرو‌شده** در مرورگر).

### ۶.۲ انتشار: بازی را به کسی بده

دکمه‌ای به اسم Publish در صفحه نیست؛ انتشار یک مسیر API است:

```sh
curl 'http://127.0.0.1:8080/api/publish?folder=dist'
cp ./build/bin/kimia_world dist/
cd dist && bash play.sh          # یا: ./kimia_world --play game.kimia
```

`/api/publish` پوشه می‌سازد با `game.kimia` (کل بازی: دنیا + قاعده‌ها + پنل‌ها)،
`play.sh` (یک خط اجرا روی پورت ۸۰۸۰) و `README.txt`. بازی منتشرشده
**ویرایشگر ندارد**: مستقیم داخل بازی می‌رود، `/bench` ۴۰۴ است و API ویرایش
جواب نمی‌دهد. دو تست همین قرارداد را قفل کرده‌اند:
`studio_publishes_a_folder_that_can_be_played` و
`studio_a_published_game_opens_in_play_with_no_editor`.

### ۶.۳ بستۀ آفلاین برای کسی که ابزار ندارد

```sh
bash Tools/package_release.sh                # همهٔ بازی‌ها
bash Tools/package_release.sh --game=golf    # فقط گلف (با =)
```

خودش configure و build با `-Werror` می‌کند، **کل تست‌ها را اجرا می‌کند**،
باینری + پروفایل‌ها + دنیاها + دارایی‌ها + مجوزها را می‌چیند، `VERSION.txt` و
`MANIFEST.txt` (sha256 هر فایل) را می‌نویسد، و بستۀ **چیده‌شده** را همان‌طور که بازیکن اجرا می‌کند بالا می‌آورد و یک
یک درخواست واقعی به `/menu` می‌فرستد؛ بعد از آن `release/kimia-<game>-<version>.tar.gz`
ساخته می‌شود. اگر درخت قرمز باشد، بسته‌ای بیرون نمی‌آید.

### ۶.۴ وب — دو قرارداد، یکی اشتباه نگیر

| مسیر | خروجی | چطور |
| --- | --- | --- |
| Emscripten (`webgl-release`) | **چند فایل**: `kimia_webgl.html` + `.js` + `.wasm` + `.data` + سه helper، در `out/build/webgl-release/bin/` | `source ~/emsdk/emsdk_env.sh && cmake --preset webgl-release && cmake --build --preset webgl-release` |
| KWG | **یک فایل `.html`** (ماژول و manifest داخل همان صفحه) | `bash Tools/kwg_wasm.sh` یا `build/bin/kimia_kwg bundle --root . --project Games/street_iran.kgame --wasm <module.wasm> --out page.html --verify` |

«HTML تک‌فایلی» فقط صفحۀ **KWG** است؛ صفحۀ Emscripten تک‌فایلی نیست و انتظارش را
ندار. `file://` برای هیچ‌کدام معتبر نیست — از HTTP(S) باز کن
(جزئیات: [WebGL](WebGL.md)، [KWG](KWG.md)).

### ۶.۵ بستۀ بومی KNG (اگر بستهٔ executable+دارایی می‌خواهی)

```sh
./build/bin/kimia build --format kng --target windows-x64 --project Examples/KngSmoke/kng-smoke.kngproj --out smoke.kng
./build/bin/kimia inspect <package.kng>
./build/bin/kimia verify  <package.kng>
./build/bin/kimia run     <package.kng>
```

`kimia` درِ همان خط تولید است (`Tools/src/kimia.cpp`)؛ KNG یک **قالب بسته‌بندی**
است، نه زبان و نه هستۀ موتور. `kimia targets` را بزن تا ببینی کدام هدف از این ماشین می‌رسد: `windows-x64` علامت «cross: yes, with zig alone» دارد (یعنی با `python3 -m ziglang c++` از لینوکس هم ساخته می‌شود) و بقیه روی دستگاه مقصد. سند: [KNG](KNG.md).

### ۶.۶ اندروید و ویندوز

```sh
# اندروید (JDK 17، Gradle 8.7، platform 34، NDK 26.3.11579264)
cd Android && gradle assembleDebug --no-daemon
# ویندوز (فقط روی ویندوز، با PowerShell)
pwsh Tools/package_pc_release.ps1
```

این دو مسیر **ساخته شدنشان** در سند هست و **روی دستگاه تأیید نشده** (کارهای
خودکار GitHub از ۰٫۳۰ خاموش‌اند؛ `Windows.md` و `CI.md`).

---

## ۷. تست قبل از تحویل

| چه | دستور | چه ثابت می‌کند |
| --- | --- | --- |
| کل موتور | `bash Tools/run_tests.sh` | بیلد `-Werror` + صفر warning + مجموعۀ KTests |
| ارجاع‌های دارایی دنیا | `python3 Tools/check_world_assets.py --root . Worlds/*.kimia` | هر `meshfile`/`texture` که نوشته‌ای وجود دارد (`--root` را پوشه‌ای بده که مسیرهای داخل فایل نسبت به آن درست است) |
| متریال OBJ | `python3 Tools/check_obj_materials.py --root . assets/street` | MTL/بافت گم‌شده قبل از بسته‌بندی |
| manifest بازی | `./build/bin/kimia_kgl validate Games/street_iran.kgame --root .` | manifest زبان KGL خوانده می‌شود |
| یک فریم واقعی | اجرای `kimia_world --port 8099` و بازکردن `/frame.jpg` | اپ بالا می‌آید و تصویر می‌دهد |

`kimia-cli --validate-profile` و `--validate-scene` و `--render-test` **وجود ندارند**؛
اگر جایی در اینترنت دیدی، از این مخزن نیست. پروفایل را همین‌طور می‌توانی زنده
باز کنی: `./build/bin/kimia_world --profiles . --world my-game.kimia` — اگر
خطایی در فایل باشد، ویرایشگر صحنه را با مقادیر پیش‌فرض می‌گیرد و `/api/*`
گزارش می‌دهد.

---

## ۸. اشتباهات رایج

| مشکل | علت | راه‌حل |
| --- | --- | --- |
| توپ روی زمین فرو می‌رود | `pos y` کم است | `pos 0 0.15 0` یعنی شعاع توپ |
| دیوار نامرئی است | `color` صفر است | حداقل یک کانال > ۰٫۱ |
| دروازه گل نمی‌خورد | `scoring hole` (گلف) | فوتبال: `scoring gate` |
| `weather` گذاشتم ولی باد نمی‌آید | `weather` باران و خیسی زمین است | باد = `wind <شتاب> <جهت>` |
| دوربین عوض نشد | `free`/`topdown` وجود ندارد | `orbit` \| `chase` \| `broadcast` |
| قاعده‌ام اجرا نمی‌شود | شرط روی `Ball.x` نوشته شده | شرط فقط متغیر می‌خواند؛ با `set`/`add` بسازش |
| بازی وب بالا نمی‌آید | `file://` | از HTTP سروش کن (`play.sh` یا `python3 -m http.server` در همان پوشه) |
| مدل OBJ سفید/نامرئی است | MTL یا `map_Kd` گم‌شده | `Tools/check_obj_materials.py`؛ مدل CCW با نرمال بیرونی |

---

## ۹. گام بعدی

- **رنگ و نور**: [Rendering](Rendering.md) — PBR (Cook–Torrance)، سایه، تون‌مپ.
- **فیزیک**: [Physics](Physics.md) — گام ثابت، پرش، باد، پله، تماس نفر‌به‌نفر.
- **انیمیشن**: [Animation](Animation.md) — کلیپ روی حالت واقعیِ بدن.
- **منطق/HUD/انتشار**: [Logic](Logic.md).
- **ویرایشگر**: [WorldEditor](WorldEditor.md) — همان کاری که با دست می‌نویسی را
  پنل‌ها هم می‌کنند.
- **اندروید/ویندوز**: [Android](Android.md)، [Windows](Windows.md) — ساخت بله،
  تأیید دستگاه هنوز نه.

---

## خلاصه

```
1. my-game.kimia را بنویس (اشیاء + پروفایل + قاعده‌ها)
2. اختیاری: my-game.kimiaprofile تا در منو دیده شود
3. ./build/bin/kimia_world --world my-game.kimia --profiles Profiles
4. بازی کن؛ با /api/publish پوشهٔ تحویل را بساز
5. bash Tools/run_tests.sh + دو بررسی Tools/ قبل از تحویل
```

هر قابلیتی که اینجا نوشتی باید به یک نتیجۀ **قابل‌آزمایش** برسد — اصلِ
[LifeRoadmap](LifeRoadmap.md) است، و ترتیب کار موتور در
[KimiaRoadmap](KimiaRoadmap.md).
