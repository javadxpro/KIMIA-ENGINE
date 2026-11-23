# یادداشت موقت کار — دمو «فوتبال خیابونی ایران»

> فایل پیگیری تاریخیِ وظایف و تصمیم‌های دمو؛ این فایل جای مستندات رسمی موتور یا نتیجهٔ آزمون را نمی‌گیرد. وضعیت معتبر و راهنمای شروع نشست بعد در [Documentation/AgentContext.md](Documentation/AgentContext.md) است. چک‌لیست اولیهٔ پایین snapshot آغاز کار است و نباید از آن به‌عنوان وضعیت امروز استفاده کرد؛ پیش از افزودن مورد تازه، زمینهٔ پایدار و ROADMAP را بررسی کن.

## درخواست کاربر

- ساخت یک نسخهٔ demo از «فوتبال خیابونی ایران» با دارایی‌های سبک.
- نقشهٔ راه را از ابتدای آن دنبال کن؛ پیش از عبور از هر مرحله، کد موتور، رفتار و تست‌های همان بخش را بررسی و رفع اشکال کن.
- سیستم پیشرفته و هوشمند برای تشخیص، رتبه‌بندی، پیشنهاد و تنظیم مدل‌ها بساز؛ امکان agent/AI/API بررسی شود، اما راهکار بدون اینترنت هم قابل استفاده بماند.
- اسناد را بر اساس آنچه واقعاً پیاده‌سازی و آزموده شده به‌روز کن.
- متن‌های بلند و کارهای روزانه را در همین فایل ثبت کن.

## قواعد اجرا

- فقط شاخهٔ `arena/76a3226d-kimia-engine`؛ WebGL/WASM هدف است، اما build و اجرای واقعی WebGL بدون Emscripten/مرورگر واقعی تأییدشده اعلام نمی‌شود.
- APK خارج از محدودهٔ این فاز است.
- تغییرات فعلی ورک‌تری را حفظ کن؛ از reset، clean، stash، force-push یا بازنویسی فایل‌های تغییرکرده پرهیز شود.
- تست‌های مربوطه با `-Werror` اجرا شوند؛ نتیجهٔ اجرا‌نشده موفق اعلام نشود.
- اصل دارایی‌ها در مخزن عمومی فقط پس از بررسی مجوز/بودجهٔ حجم؛ مالک می‌گوید منابع را خودش ساخته یا از منابع رایگان گرفته است. این ادعا در یادداشت است، نه جایگزین ثبت مجوزهای هر منبع.

## خط پایهٔ این نوبت — 2026-10-20

- HEAD محلی: `366071a` (`anim: event action clips play once over the gait`), شاخهٔ فعال بالا.
- در آغاز نوبت ورک‌تری **dirty بود (۲۲۸ مسیر وضعیت‌دار)** و حاوی تغییرات گستردهٔ موتور، نقشهٔ راه، تست‌ها و دارایی‌ها بود. پیش از هر ویرایش از آن نسخه پشتیبان ساخته شد:
  - `/home/user/KIMIA-ENGINE-before-demo.patch` — تغییرات فایل‌های tracked.
  - `/home/user/KIMIA-ENGINE-before-demo-untracked.tar.gz` — فایل‌های untracked.
- دارایی‌های سبک حاضر در checkout: چند OBJ/MTL کوچه و props، یک FBX کوچک `assets/characters/kid_simple.fbx`، گزیده‌ای از کلیپ‌های Mixamo و سه بافت کوچه/توپ در `assets/ifs/`.
- `ROADMAP.md`, `Documentation/StreetIran.md`, `Documentation/KoocheAbuzar.md`, `Documentation/Assets.md` و سیستم تازهٔ `Engine/World/*AssetScan*` در تغییرات موجود ورک‌تری‌اند؛ پیش از دست‌کاری باید با معیارهای این درخواست ممیزی شوند.
- دروازهٔ baseline اجرا شد: `PATH=/tmp/kimia-toolchain-venv/bin:$PATH bash Tools/run_tests.sh -j 2`؛ Release، `-Werror` بدون warning، CTest **۳/۳ سبز**.
- اجرای Native واقعیِ `kimia_world --play Worlds/street_iran.kimia` انجام شد؛ `/stats` نشان داد بازی PLAY، world `StreetIran` و ساعت زنده دارد؛ `/frame.jpg` یک فریم 640×480 با دو تیم، توپ، تماشاگرها و props برگرداند. پیش‌نمایش زندهٔ مرورگر با reverse proxy احراز هویت‌شده روی پورت 18083 در حال اجراست؛ این **Native streaming preview است، نه WebGL**.
- Emscripten SDK در این محیط نصب نیست؛ دریافت باینری از `storage.googleapis.com` با سیاست شبکه مسدود شد. فولدر ناقص bootstrap در `/home/user/emsdk` است؛ build واقعی WebGL فعلاً blocker دارد.
- مسیر کامل آرشیو IFS در این محیط در دسترس نیست؛ برای مدل‌های بزرگ باید با دارایی‌های حاضر یا منبعی که قابل‌دسترسی است کار کرد.

## کارهای نقشهٔ راه و وضعیت

### 0. ممیزی خط پایه و حفظ تغییرات
- [x] ثبت وضعیت Git و تهیهٔ پشتیبان از تغییرات حاضر.
- [ ] خواندن کامل نقشهٔ راه و تعیین اولین gate واقعیِ دمو؛ از هیچ فازی صرفاً با ادعای مستندات عبور نکن.
- [ ] ساخت تمیز Release با `-Werror` و اجرای همهٔ تست‌ها؛ ثبت خطاها و رفعشان.

### 1. مسیر Vertical Slice دمو
- [ ] تعریف دقیق یک مسابقهٔ کوتاهِ تک‌نفره با کنترل، توپ، دروازه، HUD، شروع/پایان و دارایی سبک.
- [ ] اطمینان از بارگیری world و تمام assetها در Native و WebGL packaging؛ ثبت بودجهٔ download و حافظه.
- [ ] تست‌های خودکار world, asset scan/import, render builder و کنترل/قواعد.
- [ ] اجرای Native؛ برای WebGL اجرای واقعی فقط پس از در دسترس بودن Emscripten.

### 2. تشخیص/پیشنهاد هوشمند مدل
- [ ] ممیزی `AssetScan`, FBX importer/skinned loader, skeleton/retargeting و رابط World Editor.
- [ ] تعریف featureهای قابل‌اعتماد: نوع asset، تعداد رأس/مثلث، تعداد مواد/زیرمش، باندینگ‌باکس/محور/مقیاس، استخوان‌ها و hierarchy، نام/طول کلیپ‌ها، UV/texture، حجم و خطاهای loader.
- [ ] ساخت رتبه‌بندی deterministic و توضیح‌پذیر برای نقش‌ها (بازیکن، داور، توپ، prop)، پیشنهاد scale/rig/clip mapping، امتیاز اطمینان و گزارش علت؛ هیچ auto-apply مخرب بدون preview/undo.
- [ ] آزمون با فایل سالم، خراب، بدون اسکلت، اسکلت‌دار، FBX بزرگ، نام/مسیر دارای فاصله، و skeletonهای نامتجانس.
- [ ] عامل/مدل ابری اختیاری است، نه وابستگی runtime؛ بررسی حریم خصوصی، هزینه و خاموش‌بودن اینترنت.

### 3. انتشار/مستندسازی
- [ ] تکمیل README و docs فقط بر اساس رفتار مشاهده‌شده و نتایج آزمون واقعی.
- [ ] ثبت دستورهای build/run، کنترل‌ها، محدودیت‌ها، حجم خروجی و ماتریس پلتفرم.
- [ ] پیش از commit/push، تفکیک دقیق تغییرات این وظیفه از تغییرات قبلی ورک‌تری و حفظ همهٔ آن‌ها.

## پیگیری خطای WebGL در Termux

- کاربر از Termux خطای `Could not find toolchain file: /upstream/.../Emscripten.cmake` و نبود Ninja گزارش کرد. مسیر خالی `/upstream/...` نشان می‌دهد `EMSDK` در همان shell تنظیم/فعال نبوده؛ Ninja هم به این preset hard-code شده بود، بی‌آنکه در Termux الزامی باشد.
- اصلاح: generator اجباری Ninja از `webgl-release` برداشته شد تا CMake از generator پیش‌فرض محیط (مثلاً Unix Makefiles در Termux) استفاده کند. راهنمای WebGL اکنون بررسی `EMSDK`, `emcc`, toolchain-file، نصب `make` در صورت نیاز و configure تمیز با `cmake --fresh` را دارد.
- اعتبارسنجی محلی: JSON معتبر است و `cmake --list-presets` preset را می‌شناسد. این بررسی، SDK واقعی Termux را جایگزین نمی‌کند؛ build واقعی تا اجرای دستورها در shellی که Emscripten فعال است همچنان تأییدنشده است.
- دستور پیشنهادی برای Termux (پس از مشخص‌کردن مسیر نصب واقعی SDK): `source ~/emsdk/emsdk_env.sh`, سپس بررسی `test -f "$EMSDK/upstream/emscripten/cmake/Modules/Platform/Emscripten.cmake"`, و در نهایت `cmake --fresh --preset webgl-release && cmake --build --preset webgl-release --parallel 2`.

## پیگیری build واقعی Termux — preload flags

- کاربر پس از فراهم‌کردن Emscripten، لینک `kimia_webgl` را اجرا کرد و em++ فایل `assets/ifs@/assets/ifs` را به‌عنوان ورودی جدا تفسیر کرد. دلیل: CMake گزینه‌های خام تکراری `--preload-file` را در `target_link_options` deduplicate کرده و آرگومان دوم را بدون flag باقی گذاشته بود.
- اصلاح: هر جفت `--preload-file source@virtual-path` برای هر دو target مرورگر با گروه مستقل `SHELL:` نگه‌داری شد؛ توضیح علت در CMake ثبت شد.
- بررسی: configure با GNU native و `-DEMSCRIPTEN=ON` انجام شد و link.txt هر دو target را بررسی کرد؛ همهٔ جفت‌های preload درست حفظ شده‌اند. این صرفاً validation نحوهٔ تولید فرمان است و build/link واقعی با em++ هنوز از طرف محیط ما اجرا نشده.
- دروازهٔ کامل پس از این تغییر CMake نیز سبز شد: Release، `-Werror`، صفر warning، CTest **۳/۳**.
- کاربر دوباره همان خروجی configure را فرستاد: `EMSDK` همچنان خالی است و preset Termux همچنان `Ninja` اجباری دارد. این یعنی clone جداگانهٔ Termux تغییرات uncommitted این workspace را هنوز نگرفته است؛ ادعای اینکه خطای محیط او با patch محلی رفع شده، نادرست است.
- برای جلو رفتن در clone فعلی: SDK واقعی را در همان shell source و `EMSDK` را تأیید کند، `ninja` را نصب کند (یا preset به‌روزشده را منتقل و generator اجباری را حذف کند)، سپس cache خراب را با `cmake --fresh --preset webgl-release` بازسازی کند. Patch `SHELL:` preload هم برای خطای قبلی باید به clone برسد.

## افزودن gate صریح تست WebGL — 2026-10-27

- درخواست کاربر: اگر آزمون WebGL در نقشهٔ راه پوشش کافی ندارد، معیارهای آزمون را روشن کن و ادامه بده.
- `ROADMAP.md` برای Phase 0 اکنون دو target را جداگانه نام می‌برد (`kimia_webgl` و `kimia_webgl_light_demo`) و تست artifact، مرورگر WebGL2، دستگاه واقعی، native suite و سنجش عملکرد را gateهای جدا تعریف می‌کند.
- ابزار `Tools/check_webgl_artifacts.py` اضافه شد: برای خروجی واقعی، وجود و ارجاع HTML/JS/WASM/data و فایل‌های مشترک را بررسی می‌کند. این artifact smoke فقط بسته‌بندی است و مرورگر اجرا نمی‌کند.
- `Tests/test_webgl_artifact_checker.py` fixtureهای مثبت/منفی checker را می‌آزماید و در CTest ثبت شد. این fixture تست، mock build/runtime نیست و ادعای اجرای WebGL محسوب نمی‌شود.
- `Documentation/WebGL.md` با دستورات build هر دو target و اجرای checker به‌روز شد.
- دروازهٔ کامل پس از تغییرات: `PYTHONPATH=/tmp/kimia-tools/local/lib/python3.11/dist-packages PATH=/tmp/kimia-tools/local/bin:$PATH bash Tools/run_tests.sh -j 2` — Release، `-Werror`، صفر warning و CTest **۴/۴** سبز. CMake از wheel موقت PyPI نصب شد چون venv ابزار قبلی در محیط تازه حاضر نبود.
- WebGL واقعی هنوز Emscripten/مرورگر/device test ندارد؛ Phase 0 در ROADMAP باز است.

## گزارش Termux — 2026-10-28

- کاربر توانست CMake configure را با `CMAKE_TOOLCHAIN_FILE=/root/emsdk/upstream/emscripten/...` کامل کند؛ مشکل قبلی EMSDK حل شده است.
- Build اکنون روی ناهماهنگی فایل‌های source می‌ایستد: `/root/KIMIA-ENGINE/cmake/EmbedFile.cmake` ذکرشده در Ninja dependency وجود ندارد، target `kimia_webgl_light_demo` در CMake آن checkout تعریف نشده، و `Tools/check_webgl_artifacts.py` نیز آنجا نیست.
- بررسی workspace فعال: هر سه مورد حاضرند (`cmake/EmbedFile.cmake`, تعریف target در `CMakeLists.txt`, checker در `Tools/`). پس Termux clone ناقص/قدیمی است یا فقط بخشی از درخت از workspace منتقل شده. چون این تغییرات uncommitted هستند، `git pull` از راه دور آن‌ها را نخواهد آورد.
- گام بعد: پیش از تکرار build، source tree Termux را با نسخهٔ کامل تغییرات هماهنگ کنید؛ بررسی سریع با `test -f cmake/EmbedFile.cmake`, `grep -n 'add_executable(kimia_webgl_light_demo' CMakeLists.txt`, `test -f Tools/check_webgl_artifacts.py`. سپس CMake reconfigure/build و checker.
- WebGL همچنان build/runtime تأییدشده ندارد؛ configure موفق به معنی build موفق نیست. Pull Request باز نشده است.

## تغییر مسیر طبق توضیح کاربر — WebGL از مسیر فعال کنار گذاشته شد (2026-10-28)

- کاربر روشن کرد منظور از «ادامه مسیر» نقشهٔ راه است، نه ادامهٔ تلاش برای Actions/WebGL. scope فعلی تا اطلاع ثانوی Native-first است؛ WebGL و فازهای browser multiplayer در roadmap به‌صورت deferred نگه داشته می‌شوند، نه پاس‌شده.
- به `ROADMAP.md` یک مسیر فعال جایگزین برای vertical slice بومی Street Iran افزوده شد: Native run/سطح asphalt/clock/frame، بازی دستی از شروع تا نتیجه، حضور assetها، Release `-Werror` و سپس ادامهٔ asset/visual phase.
- برای شروع این مسیر `Tools/check_world_assets.py` افزوده و به CTest وصل شد. بررسی `Worlds/street_iran.kimia` تعداد **۳۰ ارجاع** را پیدا کرد و هیچ asset مفقودی نبود. سند `Documentation/Assets.md` دستور/محدودیت ابزار را توضیح می‌دهد.
- دروازهٔ کامل بعد از CMake/test جدید: Release، `-Werror`، صفر warning، CTest **۵/۵**. مسیر بازی از شروع تا پایان هنوز به‌صورت manual e2e تأیید نشده و در ROADMAP باز می‌ماند.

### اجرای مسیر Native جایگزین — 2026-10-28

- `Tools/check_world_assets.py Worlds/street_iran.kimia` — **۳۰ asset reference, ۰ مفقود**.
- Native Release نخست اجرا شد: `./build/bin/kimia_world --play Worlds/street_iran.kimia --bind 127.0.0.1 --port 18082 --no-intro --width 320 --height 240 --fps 10`؛ `/stats` گزارش `PLAY`, `StreetIran`, `asphalt`, clock `2:56`, score `0-0`, 33 objects داد.
- اجرای دوم روی localhost: `/frame.jpg` HTTP 200, `image/jpeg`, 9,419 bytes با JPEG signature صحیح. در حین اجرای دوم `/stats` از 1-0 در clock 2:53 به 2-0 در clock 2:45 رسید؛ این شواهد گل‌زنی AI در runtime است، نه ورودی انسانی.
- Native smoke process پس از آزمون متوقف شد. Manual player input→goal→fulltime همچنان انجام نشده است.
- دروازهٔ تست Release `-Werror`: صفر warning و CTest **۵/۵** سبز، شامل asset-path check.
- هنوز manual input→ball→goal→HUD→match end آزمایش نشده؛ Native vertical slice کامل اعلام نمی‌شود.

## GitHub Actions و دسترسی به ابزار WebGL — 2026-10-28

- بنا به درخواست کاربر، GitHub Actions بررسی شد. API لیست workflowها آن‌ها را global active نشان می‌دهد، ولی در branch جاری YAMLها `.disabled` هستند و `gh workflow view/run` روی این ref فایل پیدا نمی‌کند.
- آخرین اجرای CI شامل wasm-smoke موفق در 2026-09-24 مربوط به branch قبلی `arena/01a0c3a7-kimia-engine`, commit `b7f9044` است؛ Emscripten 3.1.61 داخل runner نصب و WebAssembly build شده بود. این execution قدیمی است؛ ابزار/SDK را artifact نکرده و source فعلی را شامل نمی‌شود.
- نتیجه: Actions فعلی ابزار قابل دریافت برای build جاری نیست. یک dispatch روی branch جاری با `gh workflow run 363311745 --ref arena/76a3226d-kimia-engine` به HTTP 403 `Resource not accessible by integration` خورد؛ run جدیدی شروع نشد. دریافت artifact اجرای قدیمی نیز به storage blob با EOF شکست خورد. Artifact list فقط log حدود 1.5KB داشت، نه emsdk/WASM.
- برای تست source فعلی باید workflow فعال در branch و source complete committed/pushed شود؛ PR لازم نیست. در این ورک‌تری تغییرات حجیم/dirty هستند، پس commit یا push خودکار انجام نشد. دسترسی Actions نیازمند reconnect GitHub در Arena است.

## تصمیم نهاییِ فرمت تحویل — 2026-10-28

- کاربر تأکید کرد build را خودش در ترمینال می‌گیرد و می‌خواهد محصولی به بازیکن بدهد که روی Android و Windows اجرا شود، بدون APK یا EXE.
- فرمت مناسب یک web bundle از صفحهٔ Street Iran است: `HTML + JS + WASM + .data`, hosted از HTTPS یا سرویس HTTP محلی؛ HTML مستقیم با `file://` اجرا نمی‌شود. ZIP عمداً تولید نمی‌شود.
- `Tools/package_street_web_release.sh` اضافه شد: بعد از build target سبک، checker را اجرا می‌کند، پوشهٔ release + `tar.gz`، README، `serve.sh`, `serve.cmd`, SHA-256 manifest می‌سازد و فایل‌های لازم را کپی می‌کند. Packager خودش build نمی‌کند.
- `Tests/test_package_street_web_release.py` با fixture synthetic بررسی می‌کند package کامل و بدون ZIP ساخته شود؛ این تست، WebAssembly/browser runtime را ثابت نمی‌کند. پس از افزودن تست package به CTest، دروازهٔ Release `-Werror` با صفر warning و **۶/۶** پاس شد.
- نقشهٔ راه دوباره روی WebGL/Web package متمرکز شد؛ APK و EXE خروجی‌های این دور نیستند. package واقعی هنوز به Emscripten build و مرورگر واقعی Windows و Android نیاز دارد.
- این packager فقط در checkout workspace حاضر است؛ Termux clone که قبلاً missing-file/target گزارش کرد، باید با source tree کامل همگام شود. کد هنوز منتشر نشده، پس `git pull` آن را نمی‌آورد.

## نمونهٔ زبان بازی KGL — 2026-10-28

- به درخواست کاربر برای ساخت زبان برنامه‌نویسی بازی، MVP اعلانی KGL v1 ساخته شد: `Games/street_iran.kgame` + parser/compiler frontend `Tools/kimiac.py`.
- Commands: `python3 Tools/kimiac.py validate ...` و `build ...`; build به CMake/Emscripten و package web متصل است. فعلاً فقط target `web` و world Street Iran پشتیبانی می‌شود؛ این هنوز زبان general-purpose یا scripting gameplay نیست.
- دستور زبان، نمونه، مرزها و roadmap گسترش در `Documentation/GameLanguage.md` ثبت شد. ۳ تست parser در CTest `kimia_game_language` اضافه شدند.
- دروازهٔ کامل پس از KGL: Release، `-Werror`, صفر warning و CTest **۷/۷** سبز. دستور `validate Games/street_iran.kgame` نیز ۳۰ asset reference را با صفر missing تأیید کرد.
- Build واقعی KGL به WASM هنوز اجرا نشده (sandbox emcc ندارد); testها language/asset/package fixture را می‌سنجند، نه WebGL runtime.

## تصمیم دامنه و توسعهٔ موتور — 2026-10-28

- به خواست کاربر، به‌جای ساخت زبان عمومی از صفر، مشخصات کامل آیندهٔ KGL در `Documentation/GameLanguage.md` نوشته شد؛ پیاده‌سازی زبان پس از manifest محدود فعلی تعلیق است تا پیشرفت موتور/بازی متوقف نماند.
- به‌عنوان یک گام واقعی موتور برای بازی مرورگری روی گوشی، d-pad صفحه با joystick آنالوگ radial جایگزین شد. `Web/touch-stick.js` deadzone، clamp، مالکیت pointer، cancel و neutralization هنگام blur را دارد؛ bridge به محورهای gamepad/InputRouter در WebGLApp وصل است.
- shell، CMake dependency/copy، checker، packager و package fixture برای helper جدید به‌روز شدند. Node unit tests برای مقدارهای joystick و چرخهٔ pointer اضافه شدند.
- Release `-Werror`, صفر warning و CTest **۸/۸** سبز؛ Node syntax/unit tests و fixture package/checker پاس شدند.
- Emscripten SDK/مرورگر واقعی در sandbox موجود نیست؛ C++ entrypoint WebGL، build WASM و کنترل لمسی روی گوشی هنوز تأیید نشده‌اند. این آیتم نباید به‌عنوان WebGL release pass گزارش شود.

## KGL native test runner — 2026-10-28

- به درخواست کاربر، KGL از wrapper پایتونی به پیاده‌سازی native C++ در `Engine/KGL/` ارتقا یافت؛ `Tools/kimiac.py` و تست پایتونی parser حذف شدند.
- Manifest parser با `WorldIO` موتور world را load می‌کند، asset pathهای mesh/texture/animation را زیر root بررسی می‌کند و diagnosticهای source line/column می‌دهد. CLI: `build/bin/kimia_kgl validate ...`.
- یک زبان suite آزمون `.kgltest` و runner C++ به `kimia_kgl test` افزوده شد؛ `Tests/engine.kgltest` اکنون C++ suite، KGL validation و تست‌های JS/Python را serial هماهنگ می‌کند. `Tools/run_tests.sh` و target `check` مستقیماً KGL را اجرا می‌کنند.
- تمام registrationهای CTest و CMake test presets حذف شدند؛ KGL تنها test runner پروژه است.
- دروازهٔ Release `-Werror`, صفر warning؛ C++ tests **652/652**؛ KGL cases **9/9**. در این مرحله runner process-based است؛ timeout، parallelization، JSON/JUnit و sandbox برای test commands هنوز وجود ندارد.

## جداسازی KTests از KGL — 2026-10-28

- کاربر روشن کرد که KGL باید زبان تعریف suite باشد و ابزار اجرای تست نام مستقل **KTests (KIMIA tests)** داشته باشد؛ خود KGL/KTests نباید subject تست suite پروژه باشند.
- CLI `KTests run <suite.kgltest>` از `kimia_kgl validate ...` جدا شد. `Tools/run_tests.sh` و CMake target `check` اکنون KTests را اجرا می‌کنند.
- caseهای self-test مربوط به KGL و فایل تست‌های C++ آن‌ها حذف شدند؛ suite پروژه فقط C++ engine، JS/Python tooling و asset/package checks را اجرا می‌کند.
- تأیید: Release، `-Werror`, صفر warning، C++ **644/644** و KTests suite **7/7**؛ `Tools/run_tests.sh` و target `check` هر دو سبز شدند.

## ممیزی بودجهٔ تکسچر موبایل — 2026-10-28

- `Tools/asset_intake.py --mobile` افزوده شد: پروفایل 1024px را برای ابعاد PNG/JPEG بررسی می‌کند و profile/limit را در JSON manifest ثبت می‌کند.
- ممیزی 33 asset سه تکسچر IFS بیش از حد را مشخص کرد؛ هر دو سطح 1254×1254 و توپ 1774×887 هستند و فقط در world کوی ابوذر استفاده می‌شوند. Street Iran light package آن‌ها را preload نمی‌کند.
- KTests یک case برای regression رفتار mobile budget دارد؛ Release `-Werror`, صفر warning، C++ **644/644** و KTests **8/8** سبز. هر دو `Tools/run_tests.sh` و CMake target `check` تأیید شدند.
- نسخهٔ downscaled/variant تولید نشد؛ تصمیم کیفیت و اندازه‌گیری روی گوشی/WebGL به ابزار هدف نیاز دارد و باقی‌مانده است.

## یادداشت روزانه

### 2026-10-20
- درخواست دمو و سامانهٔ هوشمند ثبت شد. درخت checkout با HEAD پایهٔ `366071a` بررسی شد؛ تغییرات محلی گسترده‌اند، backup تهیه شد و هیچ تغییر محلی قبلی پاک/بازنویسی نشد.
- خط پایهٔ تست قبل از کار: Release `-Werror`, 0 warning، CTest **3/3**.
- Native preview برای `Worlds/street_iran.kimia` پس از افزودن `# env asphalt` restart شد. درخواست `/stats` پس از restart وضعیت `PLAY`, world `StreetIran`, `env asphalt`, score 0-0 و clock زنده را گزارش کرد؛ environment world اکنون در Native runtime تأیید است. Assertion خودکار world نیز افزوده شده و مجموعهٔ تست نهایی سبز است.
- دارایی‌خوانی و پیشنهاد خودکار توسعه یافت: deep scan محلی، نقش/clipهای پیشنهادی با bone overlap و confidence، API/UI برای preview، تأیید صریح، setup متناسب با ارتفاع ۱٫۶۵m و undo محافظت‌شده. رفع root پیش‌فرض AssetManager انجام شد؛ تست متمرکز setup پاس شد. تست‌های بعدی برای فایل نامعتبر و جلوگیری از undo پس از ویرایش دستی افزوده شدند.
- CMake target `kimia_webgl_light_demo` و بسته‌بندی انتخابی world/model/props/animation افزوده شدند. configure آزمایشی بومی با `-DEMSCRIPTEN=ON` targetها را فهرست کرد، ولی چون `emcc` و Node حاضر نیستند، این **build وب/wasm نیست**. دریافت SDK/Node از میزبان‌های بیرون از allowlist sandbox ممکن نشد.
- `Documentation/WebGL.md`, `Documentation/Assets.md` و `ROADMAP.md` به‌روز شدند؛ در roadmap فاز ۰ صریحاً باز باقی می‌ماند.
- آزمون نهایی این نوبت: `PATH=/tmp/kimia-toolchain-venv/bin:$PATH bash Tools/run_tests.sh -j 2` — Release، `-Werror`، **۰ warning**، CTest **۳/۳ سبز** (kimia_tests، webrtc peer JS، LAN HTTPS).
- **گام بعد:** برای بستن مرحلهٔ اول باید SDK قابل‌اجرا/دسترسی‌شدهٔ Emscripten فراهم شود؛ سپس `cmake --preset webgl-release`, build هر دو target، اجرای `kimia_street_demo.html` در مرورگر واقعی، بررسی `# env asphalt`, کنترل‌ها، console و اندازه/حافظه ثبت شود. تا آن زمان ادعای تأیید WebGL ممنوع است.

## دریافت و بهینه‌سازی اولیهٔ IFS — 2026-10-28

- به خواست کاربر ابزار دریافت `Tools/fetch_ifs_assets.py` و فهرست blobهای commit ثابت IFS افزوده شد. دریافت واقعی به `/tmp/kimia-ifs-verified`، تأیید اندازه و hash هر ۴۳۸ فایل؛ مسیر `/tmp` پایدار نیست. پک خام حدود ۹۳۴ MiB است و داخل Git موتور نگهداری نمی‌شود.
- `Tools/optimize_assets.py` نسخهٔ کپی‌محور PNG/JPEG و `Tools/optimize_audio.py` نسخهٔ OGG Vorbis با FFmpeg/libvorbis تولید می‌کنند؛ هر دو اصل‌ها را تغییر نمی‌دهند و از overwrite ناخواسته جلوگیری می‌کنند. خروجی تمام ۱۹ تصویر: ۶۸٬۳۲۳٬۲۴۰ → ۳۵٬۴۲۹٬۱۲۳ بایت؛ خروجی ۴۲ فایل صوتی: ۲۱۸٬۷۰۹٬۰۵۴ → ۴۴٬۹۴۰٬۹۹۱ بایت. دو OGG با loader موتور decode شدند، نه آزمون شنیداری همهٔ فایل‌ها. FFmpeg موقت 7.0.2 از wheel `imageio-ffmpeg` استفاده شد.
- سه texture منتخب به `assets/ifs/mobile/` اضافه و در CMake کوی ابوذر به مسیرهای اصلی نگاشت شدند؛ صحت نگاشت با تست ایستا و configure بومی `EMSCRIPTEN=ON` بررسی شد، نه build یا اجرا با Emscripten.
- Release، `-Werror`، صفر warning؛ `Tools/run_tests.sh` و `cmake --build build --target check` هر دو موفق: شمارندهٔ C++ **645/645** و KTests **12/12**، با FFmpeg موقت در PATH. داخل C++ دو بررسی EGL/OpenGL به‌دلیل نبود driver اجرا نشدند.
- بهینه‌سازی مش و انیمیشن، سرهم‌کردن کل پک در بازی، کیفیت دیداری/شنیداری، ساخت KIMIA: Game Space مستقل از Play ویرایشگر و تأیید موبایل/WebGL همچنان باز هستند. توضیحات و ارقام در `Documentation/IFS.md`.

## محافظت استخراج textureهای FBX — 2026-10-28

- موقع بررسی IFS روشن شد import مدل FBX کنار فایل منبع texture تعبیه‌شده می‌نویسد و قبلاً فایل هم‌نام را بدون پرسش truncate می‌کرد. اکنون فایل یکسان reuse می‌شود؛ در برخورد با فایل متفاوت با ایجاد انحصاری نام دیگری انتخاب می‌شود. تست جدید حفاظت فایل موجود و reuse مجدد را بررسی می‌کند.
- بررسی واقعی Alex: ۵۲ استخوان، ۴۱٬۵۳۲ مثلث و تکسچر تعبیه‌شده؛ map2H: ۱۵۵٬۸۹۵ مثلث. هیچ‌یک معادل نسخهٔ کامل یا تأیید بصری نیست.
- دروازهٔ Release با `-Werror`: صفر warning، C++ **646/646** در شمارنده (دو مورد EGL/OpenGL عملاً skip به‌علت driver)، KTests **12/12**؛ هر دو runner و target `check` با FFmpeg موقت موفق شدند.


## تماس فیزیکی نفر‌به‌نفر — 2026-11-14

- درخواست مالک: «حالت دوم حرکت، همان کاری که فیفا با بازیکن‌ها می‌کند؛ انیمیشن هم پخش بماند؛ کشیدن با ماوس لازم نیست». نتیجه: دو حالت حرکت روی `CharacterBody` (`Animated` = رفتار دیوارِ دیروز، `Physics` = وزن و سرعت)، جرم از جثه (`characterMassFromSize`، چگالی ۲۰۰ ⇒ جثۀ استوک ۷۲ کیلو)، پاس تماس جفت‌به‌جفت به ترتیب صعودی id با بازتاب ۰٫۳ و تقسیم تکانه به نسبت جرم معکوس، تلوتلو با تنزل کنترل به `0.15`، و `knock` جدا از `velocity` (چون `velocity` مال فرستندۀ حرکت است و هر `moveCharacter` از نو می‌سازدش).
- انتخاب در **پروفایل** نشست (`contact on`، پیش‌فرض خاموش ⇒ فایل دنیاهای موجود دست‌نخورده) و از همان‌جا به `setCharacterMotionDefault()`؛ یک کلید روی همهٔ spawnها سرایت می‌کند. `/api/contact` همان را در Workbench روشن/خاموش می‌کند.
- اصلاح زمینیِ همان‌جا: «نزدیک می‌شوند؟» باید از خواستۀ کنترلر خوانده شود نه از `velocity`؛ روی `velocity` کنترلر که محور مسدود را صفر کرده بود و هیچ‌کس هل نمی‌خورد.
- پایه/پس از تغییر: جاروب و همه‌جفتی در حد نویز دست‌نخورده (باینریِ کامیت قبل، اجرای متناوب در `Perf.md`)؛ پاس تماس روی ۲۲ نفر `0.009–0.011 ms` در هر گام. تست‌ها ۷۰۹ → **۷۲۰** و `KTests` ۲۶ سبز/۱ پرش.

## چهار خروجی: بستۀ لینوکس، شمارۀ نسخه، و پنجرۀ بومی — 2026-11-14

- `Tools/package_release.sh` بود و `.deb` نبود: کلید `KIMIA_INSTALL_FHS` (پیش‌فرض خاموش) + سه preset (`linux-deb` برای configure/build، `deb` برای بسته) ⇒ `kimia_<version>_amd64.deb` با برنامه، پروفایل‌ها، نقشه‌های نمونه، لوگو و ورودی منو. بستۀ دارایی و فیلم اینترو عمداً داخلش نیست.
- شمارۀ نسخۀ APK از `Version.h` خوانده می‌شود و `versionCode` از همان سه‌عدد ساخته می‌شود (پیش از این روی ۱ نوشته مانده بود: نصب نسخۀ جدید روی نسخۀ قبلی رد می‌شد). `README.md` هم روی ۰٫۳۵٫۱ مانده بود. `Tools/check_release_versions.py` هر دو را در `Tests/engine.kgltest` قفل کرد (۴۶ بررسی).
- **اشتباهِ خودم و درستکردنش:** بستۀ اول با `KIMIA_ENABLE_SDL2=OFF` (به‌ارث‌برده از preset ریلیز) ساخته شد، یعنی «برنامۀ بی‌پنجره»؛ مالک گفت بستۀ لینوکس باید بومی باشد. حالا همان preset `ON` را می‌گذارد، منو با `--desktop` باز می‌شود، `Terminal=false` شد، و درخت بستۀ‌بندی بی‌SDL2 با `FATAL_ERROR` می‌ایستد (چون بی‌backend پنجره، برنامه بی‌صدا بی‌پنجره بالا می‌آید).
- سنجش در همین باکس: SDL2 2.30.6 از منبع ساخته شد تا مسیر اجرا شود؛ دو چیدمان صفرهشدار، تست‌ها سبز، بستۀ ۴٫۱ مگابایت استخراج و **اجرا** شد (`objdump -p` هم `libSDL2-2.0.so.0` را در NEEDED نشان داد، پس خط `Depends` دروغ نیست). باز شدن پنجره روی دسکتاپ واقعی و APK/EXE/مرورگر همچنان «تأیید نشده» ثبت شده‌اند.

## نقشۀ راه موتور — 2026-11-14

- `Documentation/KimiaRoadmap.md` نوشته شد: ستونش همان فهرستِ خودِ `LifeRoadmap.md` است (قابل‌بازی، فیزیک فانتزی، و شش قابلیت پیشرفته)، با وضعیت امروزِ هر سطر، هفت گامِ ترتیب‌دار، و ستون «ضرورت» که هر گام باید یک خط از نقشۀ زندگی را نقل کند. بخش «وارد این نقشه نشده» هم دلیلِ ردّ هر گزینه را می‌نویسد (کلید revision تکسچر: بردِ اندازه‌گیریشدهٔ صفر؛ KTX2 و KTS؛ ragdoll؛ درگ ماوس؛ cross-build ویندوز؛ روشن‌کردن Actions).
- `ROADMAP.md` دست‌نخورده ماند و در `AgentContext.md` و `README.md` نوشته شد که مرجع ترتیب، دو سندِ بالاست.


## یک‌دست‌سازی مستندات با کد — 2026-11-15

- دامنه: **تصحیح ادعا**، نه افزودن قابلیت. هیچ خط موتور عوض نشد؛ تنها تغییر کد،
  یک تحملِ مسیر در `Tools/serve_webgl_lan.py` بود (+ دو case در
  `Tests/test_serve_webgl_lan.py`) و **بump نسخه انجام نشد** — تصمیمش با مالک است.
- `GameTutorial.md` بازنویسی شد: `kimia-publish` / `kimia-editor` /
  `kimia-cli --validate-*` که در آموزش بود **در مخزن وجود ندارند**؛ جایش مسیرهای
  واقعی آمد (`kimia_world` + `/api/publish` + `Tools/package_release.sh` +
  `Tools/kwg_wasm.sh`/`kimia_kwg` + `kimia build --format kng`)، و جدول کلیدهای
  پروفایل از خودِ `ProfileIO::parseLine` نوشته شد (`weather` = باران/خیسی، `wind`
  کلید جدا، `camera` فقط `orbit|chase|broadcast`، `jump` = ارتفاع اوج، `team` ۱..۱۶).
  «HTML تک‌فایلی» هم فقط برای KWG راست است، نه برای صفحۀ Emscripten.
- استنادِ غلطِ انیمیشن برداشته شد: `physics_animated_players_are_still_walls`
  برخورد و حالت حرکت را می‌سنجد، نه پخش کلیپ. `Animation.md` حالا شاهدش را
  «کد» می‌گذارد (`updateGait()` از جابه‌جایی واقعی می‌خواند) و **نبودِ تستِ
  اختصاصی را صریح می‌نویسد**. همان قید به ردیف ۳ `KimiaRoadmap.md` هم اضافه شد.
- `Rendering.md` و `Pbr.h`: رستر نرم‌افزاری `cookTorrance` است (نه Lambert)، flat
  sample در مرکز مثلث و بدون shadow map؛ جمله‌های «فریم در هر مسیر بیت‌به‌بیت
  یکسان» برداشته شد — هیچ تستی پیکسل‌ها را بین backendها مقایسه نمی‌کند.
- `SceneIO` در `README.md`/`Architecture.md` از «v1» به «خواندن v1..v3، نوشتن
  کهنه‌ترین نسخۀ بیان‌کننده» رسید؛ `CharacterMotor.md` هم «گام نیست» را پس گرفت
  (`kCharacterStepHeight = 0.35`؛ فقط «روی شیب راه رفتن» نیست).
- مسیرهای وب یکدست شد: `bin/` در `WebGL.md` همه‌جا (خروجی، `http.server`،
  `serve_webgl_lan.py`)؛ checker و packager از اول `.../bin` می‌گرفتند.
- CI: `.github/workflows/README.md` بازنویسی شد («بایگانی، نه گیت امروز»، جدول به
  زمان گذشته، توضیح `wasm-smoke`)؛ تناقض advisory/gate در `CI.md` §۷ رفع شد؛
  `GettingStarted.md` و `Android.md` دیگر Actions را «روش پیشنهادی» نمی‌دانند.
  **Actions روشن نشد** (گام ۷ نقشه).
- دارایی‌ها: `KoocheAbuzar.md` می‌گفت «تکسچر لازم نیست» — فایل ۶ ارجاع به سه PNG
  دارد که tracked‌اند (بی‌آنها صحنه رنگ‌خطی می‌ماند، بازی نمی‌خوابد)؛ عددِ
  «جمعاً زیر ۱ مگابایت» در `Assets.md` با شمارشِ همین checkout عوض شد
  (`assets/` ۳۷ فایل / ۲۱٫۶۳ MiB، `Tests/assets/` ۲۱ فایل / ۰٫۲۷ MiB) و واحدِ
  حجم (دیسک / decoded / GPU) از هم جدا شد؛ «variant موبایل تولید نشده» با بخش
  تولید variantها آشتی کرد (تولید شده و تست ایستا دارد؛ مقایسۀ دیداری روی گوشی
  نه). `IFS.md` هم حق بازتوزیع همان سه فایل را صریح «پروندۀ باز» خواند.
- نقشه‌ها: `ROADMAP.md` فقط در بلاک سرمشک «مرجع ترتیب نیست» شد و متنش (و عدد
  `0.41.2`) به‌عنوان سابقه ماند؛ `RoadmapProposal.md` یادداشت کرد که فایل
  `/tmp/arena-coding-uploads/roadmap.md` موقتی بوده؛ ردیف ۰ `KimiaRoadmap.md`
  حالا می‌گوید ✅ چه چیزی را تأیید می‌کند و چه چیزی را نه؛ §۶ به هر سطر تاریخِ
  اندازه‌گیری چسباند.
- **سنجشِ همین نشست:** `bash Tools/run_tests.sh -j 8` ⇒ exit 0، `kimia_tests`
  **720/720**، `KTests` **26 pass / 0 fail / 1 skip**، `grep -c 'warning:'
  build/build.log` = **0**؛ `check_release_versions.py` **46/46**؛
  `check_world_assets.py` **63 ارجاع در 6 دنیا**؛ `check_obj_materials.py
  assets/street` **8 OBJ**؛ `bash -n` روی پنج اسکریپت سبز؛ `git diff --check`
  تمیز. `--sanitize` / `--tsan` / `--debug` **اجرا نشدند**؛ هیچ WASM/APK/EXE ای
  ساخته نشد؛ پنجرۀ بومی روی نمایشگر واقعی دیده نشد.


## گام ۱ نقشهٔ موتور — جرم حجمی (2026-11-15)

- شاخهٔ مبدأ `arena/76a3226d-kimia-engine` تا `b29ed39` کامل دریافت و در شاخهٔ
  جاری نشست ادغام شد؛ پیش از ادغام، کپی مستندات موجود در کامیت محافظتی حفظ شد.
- گام جرم توپ/جعبه با حالت صریح `mass=0, density>0` پیاده شد. جرم مثبت دستی
  مقدم است؛ حذف چگالی، پیش‌فرض‌ها و رفتار قدیمی را نگه می‌دارد. ProfileIO،
  BodyComponent، SceneIO v4، WorldIO، API ویرایشگر و solver به هم متصل‌اند.
- نسخه مطابق قاعدهٔ قابلیت تازه 0.43.0 شد. ۱۳ تست برای فرمول حجم، برخورد و بقای
  تکانه، هم‌ارزی جرم دستی، دادهٔ خراب، پروفایل/فایل/API و reload افزوده شد.
- پایهٔ همین نشست: ۷۲۰/۷۲۰ C++، KTests ۲۷ موفق. پس از تغییر: ۷۳۳/۷۳۳ C++،
  KTests ۲۷ موفق، صفر شکست؛ سه بررسی GL درون شمارندهٔ C++ به‌علت نبود درایور
  skip شدند. Release، `-Werror`، صفر `warning:` در `build/build.log`.
- شوت مرجع قبل/بعد بدون تغییر: آغاز ۱۰٫۷۳۵ m/s، ورود گام ۲۱۴، یک ضربه؛
  موقعیت و سرعت گام ۱۲۰ در `Perf.md` ثبت و تست شده‌اند. مقایسهٔ خروجیِ
  دقت‌بالای probe قبل/بعد بدون تفاوت بود؛ probe و logها در build/ و خارج از Git هستند.
- هیچ دارایی یا پک حجیمی اضافه نشد؛ Windows/APK/WASM/نمایشگر واقعی و TSan
  این نشست تأیید نشده‌اند. ترتیب نقشه و سند شخصی تغییر نکرد.

اعتبارسنجی تکمیلی همان گام: `bash Tools/run_tests.sh --sanitize -j 2` نیز
با ASan+UBSan موفق شد: شمارندهٔ C++ برابر ۷۳۳/۷۳۳ (۳ skip داخلی GL)، KTests
۲۷ موفق، صفر شکست، صفر warning ساخت و بدون گزارش sanitizer. TSan اجرا نشد.

سند Architecture در مبدأ پس از سطر ۱۶ قطع شده بود؛ ادامهٔ کامل آن از نسخهٔ
محفوظ Git (`5efdb4d`) بازیابی و توضیح SceneIO v4 و جریان چگالی به آن اضافه شد.

## شروع گام ۲ — قدرت اختصاصی AI (2026-11-15، ناتمام)

- snapshot محلی با محتوای remote یکسان ولی تاریخچهٔ پایه بازسازی شده بود؛
  ابتدا با کامیت محافظتی حفظ و سپس remote ادغام شد، بدون تغییر درخت فایل‌ها.
- ضرایب runtime اختصاصی بازیکن و تولید مبتنی بر seed/ID به مسیر واقعی Ai.cpp
  متصل شد؛ پیش‌فرض ۱ رفتار پیشین را حفظ می‌کند. create/load ضرایب را پاک می‌کند.
- سه تست تازه: ورودی خراب بدون تغییر وضعیت، seed یکسان و دریل ۲۴۰گامی دقیق،
  قدرت متفاوت و حرکت متفاوت. دروازهٔ Release: ۷۳۶/۷۳۶ (۳ skip داخلی GL)،
  KTests: ۲۶ موفق، صفر شکست، ۱ skip به‌علت نبود FFmpeg؛ صفر warning ساخت.
- گام ۲ بسته نشده: کامپوننت/ذخیرهٔ seed، Arena و تماس داور/تکل و عددِ دریل
  «هل → افتادن توپ» باقی‌اند. نسخه و معیارهای نقشه سبز نشده‌اند؛ این زیرگام
  هنوز commit/push milestone ندارد. ASan/دستگاه‌ها در این نوبت اجرا نشدند.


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

## 2026-11-15 — موتور واقعی C++/WASM در مرورگر

bootstrap جدید از سورس pinned Emscripten و ابزارهای LLVM قبلی، با archiver
Zig 0.15.2، از مسیر تازه اجرا شد؛ libc/libc++ برای wasm32 ساخته شد. هدف واقعی
kimia_webgl هر ۷۵ مرحله را با WERROR گذراند؛ بسته HTML/JS/WASM/data برابر
7,055,361 بایت است. دو خطای واقعی GLSL ES (precision sampler2DShadow و تبدیل
textureSize به vec2) در آزمون مرورگر کشف و اصلاح شدند.

Chromium 153/WebGL2: دنیای ابوذر آماده؛ X بازیکن از 0 به 0.9051366801542541
رفت؛ پس از قطع شبکه Z از 7.2 به 6.455671322241972 رسید. صفر خطای صفحه و فقط
هفت درخواست ایستا از همان میزبان؛ اجرای موتور محلی است نه streaming. آزمون
روی خروجی bootstrap مستقل نیز پاس شد. جزئیات بازتولید در Documentation/WebGL.md.
این نتیجه تأیید فوتبال کامل/اتصال همه IFS/دستگاه فیزیکی/performance یا offline
cold-start نیست. تست native این بار اجرا نشد. APK ساخته نشد و نقشه‌راه تغییر نکرد.
