# KNG — فرمتِ Native بازی‌های KIMIA

**KNG یک فرمت خروجی است، نه زبان و نه هستهٔ موتور.** `KNG` مخفف *KIMIA Native Game*
است: یک فایل که یک **اجرای‌پذیر نیتیوِ کامپایل‌شده برای یک مقصد مشخص** را با همهٔ
دارایی‌ها و شیدرهایی که همان بازی در اجرا باز می‌کند حمل می‌کند، تا روی دستگاه نه
کامپایلر لازم باشد، نه پروژه، نه فایل‌های کنارِ باینری.

- **زبان** نیست. زبان بازی `KGL` است و مشخصهٔ آن `Documentation/KGL/Spec.md` را
  دارد؛ هیچ پارسر بازی در `Engine/KNG` نوشته نشده و نوشته نمی‌شود.
- **هستهٔ موتور** نیست. منطق بازی همان‌جا است که بود (`Engine/`); لایهٔ KNG فقط
  آنچه کامپایلر واقعی بیرون داده را راستی‌آزمایی، ثبت و بسته‌بندی می‌کند.
- **تغییر پسوند** نیست. قانونی که کل این پوشه برای نوشتنِ آن وجود دارد:
  *«یک بستهٔ KNG که payload آن کد ماشینِ نیتیوِ مقصدِ اعلام‌شده نباشد، بسته نیست —
  خراب است.»* این قانون در کد اجرا می‌شود (`payloadMatchesTarget`)، نه در توضیحات.

## ۱) جای KNG در خط تولید

ورودی از Frontend مستقل می‌آید و KNG انتهای خط است:

```
C++ ─┐
C#  ─┼─→ Language Frontends ─→ IR ─→ Optimizer ─→ Native Code Generator ─→ Linker
KGL ─┘                                                                        │
                                                                              ▼
                        Platform Backend (مقصد + container + flagها)  ─→  Asset Packaging
                                                                              │
                                                                              ▼
                                                                    .kng (یک فایل)
                                                                              │
                                                                              ▼
                                             Runtime (verify → extract → exec)  +  Debug/Profiling notes
```

نگاشتِ هر خانه به کدِ واقعی، با همین ترتیب:

| خانه در نقشه | کد | وضعیت واقعی |
|---|---|---|
| Language Frontends | `Engine/KNG/src/KngPipeline.cpp` → `frontendTable()` | `cxx` کامل؛ `kgl` نیمه؛ `csharp` مردود (بخش ۴) |
| IR | همان `emit_ir = yes` → خروجی `clang -S -emit-llvm` | IR خودِ toolchain، نه یک IR دست‌ساز دوم |
| Optimizer | `-O0..-O3`, `-Os`, `-flto`, `-ffunction/-fdata-sections`, `-Wl,--gc-sections` | به‌عهدهٔ toolchain؛ KNG درخواست را می‌نویسد و نتیجه را بررسی می‌کند |
| Native Code Generator | کامپایلر مقصد (`zig` با clang 22 در داخل خودش / `clang++` / `g++`) | هیچ codegen در این ریپو نوشته نشده و ادعا هم نمی‌شود |
| Linker | مرحلهٔ link در `build()` با `-static`, `-Wl,--strip-all` | همان ابزار، پرچم‌هایش از recipe می‌آید |
| Asset Packaging | `Engine/KNG/src/KngFormat.cpp` (`packFile`) | dedup با checksum، سقف حجم، مسیرهای نرمال‌شده |
| Platform Backend | جدول `targetTable()` + sniffing مَژیک + انتخاب flag به‌ازای مقصد | پنج مقصد؛ cross واقعی با zig (بخش ۵) |
| Runtime | `Engine/KNG/src/KngRuntime.cpp` + `kimia_kng` | verify → extract → `posix_spawn` (بخش ۶) |
| Debug + Profiling | `strip = no`، `note`ها در ایندکس، entryهای `Debug` | رکورد ساخت؛ دیباگر و symbol server هنوز نیست (بخش ۸) |

وابستگی‌ها فقط رو به بالا است: `kimia_kng_format` (container + loader) هیچ چیز از
KGL یا خط ساخت نمی‌شناسد و به `kimia_core` تنها وصل است — چون دستگاه مقصد دقیقاً
همان را لازم دارد و نه بیشتر. `kimia_kng_build` (recipe + frontends + toolchain)
بالای همان ساخته می‌شود.

## ۲) ظرف: چیدمان فایل

```
offset 0   'K','N','G','1'                      magic + نسخهٔ ظرف
         u32  formatVersion                     امروز ۱؛ هر چیز دیگر مردود
         u64×5  indexOffset, indexSize, blobOffset, blobSize, fileSize
         u32  entryCount
         ── index: متن tab-separated، هر خط یک فیلد ──
             kng\t1 · target\tlinux-x64 · game\t… · title\t… · toolchain\t…
             file\t<path>\t<kind>\t<size>\t0x<sum>\t<offset>
             note\t<key>=<value>
         ── blob region: بایت‌ها، پشت‌سرهم ──
```

ایندکس **متن** است و هر دو سرِ آن یک پارسر را صدا می‌زنند (`buildIndexText` /
`parseIndexText`)؛ checksum ایندکس در header ثبت می‌شود، پس یک بایت تغییر در یک
`path` هم پیش از آن‌که ورودی‌ای خوانده شود لو می‌رود. چک‌سم‌ها `FNV-1a` ۶۴ بیتی‌اند:
برای «آیا این بایت‌ها همان بایت‌های ساخت است» کافی‌اند (برش‌خوردگی، کهنه‌بودن،
payload دزدی) و **هش امنیتی نیستند** — هرکه فایل را بنویسد می‌تواند آن را از نو
محاسبه کند. جای امضا و رمزنگاری در این نسخه خالی است و صادقانه خالی مانده (بخش ۸).

قانون‌های مسیر در ایندکس، در **یک** تابع مشترک برای نویسنده و خواننده
(`normalizePackagePath`): مطلق ممنوع، حرف درایو ممنوع، `\` ممنوع، جزء خالی ممنوع،
`.` و `..` ممنوع، بایت کنترلی ممنوع. `readEntry` هم هنگام استخراج دوباره بررسی
می‌کند مسیر زیر `dest` می‌ماند یا نه.

`kind` ها: `payload` (دقیقاً یکی)، `asset`، `shader`، `program` (برنامهٔ KGL که
LogicRuntime تفسیر می‌کند — **کد نیتیو نیست** و نامش هم همین را می‌گوید)، `debug`.

dedup واقعی است: دو مسیر هم‌بایت یک blob می‌گیرند و دو entry؛ خواننده آن را فقط
می‌پذیرد اگر offset/size/checksum‌ها یکی باشند.

## ۳) Recipe: ورودی خط ساخت

فایل `.kngproj` — `key = value`، یک خط برای هر چیز. این **گرامر KGL نیست** و
سعی هم نمی‌کند باشد: یک پارسر نفره در `KngRecipe.cpp` است که کلید ناشناخته را
خطا می‌شمارد. کلیدهای مجاز: `name`, `title`, `language`, `target`, `project`,
`root`, `source`, `include`, `define`, `flag`, `link`, `asset`, `shader`, `note`,
`opt`, `lto`, `static`, `strip`, `emit_ir`.

`link = build/libkimia_kgl.a` آرشیو یا فایل شیءِ از پیش‌ساخته‌شده را به فرمان
لینک اضافه می‌کند — راهی که یک بازی C++ می‌تواند موتور را داخل payload خودش داشته
باشد. سه تصمیم امنیتی روی همین کلید است:

- فقط **فایل**؛ پسوند باید `.a`/`.o`/`.obj`/`.lib`/`.so`/`.dylib` باشد و مقدار
  شروع‌شده با `-` رد می‌شود. در غیر این صورت `link` همان سوراخی می‌شد که `flag`
  برای بستنش allowlist دارد.
- ورودی‌ها داخل `-Wl,--start-group … --end-group` می‌روند، تا **ترتیب** آرشیوها
  مشکلِ لینکر باشد نه مشکلِ recipe (یک بیلد با ترتیب اشتباه روی گوشی یک دقیقه
  انتظار بی‌نتیجه است).
- اگر recipe `link =` داشته باشد، probe کامپایلر **اول** کامپایلر میزبان
  (`clang++`/`g++`/`c++`) را امتحان می‌کند و zig را بعد: آرشیوها با کتابخانهٔ
  استاندارد همان میزبان ساخته شده‌اند و libc++ خودِ zig با آنها لینک نمی‌شود.
  `--toolchain zig` هنوز برنده است، چون کسی که اسم را می‌نویسد منظورش منظورش است.
  و اگر لینک با `link =` شکست، پیام همان نکتهٔ ABI را یک خط پایین‌تر می‌گوید.

دو چیز عمداً محدود است:

- `flag` **allowlist** دارد، نه denylist: هر رشته‌ای که به کامپایلر برود می‌تواند
  لینکر را عوض کند (`-fuse-ld`), کتابخانهٔ سیستمی بردارد (`-nodefaultlibs`), یا
  `-Werror` را وسط کار عوض کند. پس پرچم‌های دلخواه فقط از فهرست کوتاهِ بی‌خطرند.
- `source =` خالی خطاست. یک بسته باید payload بیاورد؛ «فعلاً دارایی کافی است»
  همان بسته‌ای است که ادعای دروغ می‌کند.

مسیرها نسبت به پوشهٔ خودِ فایل recipe خوانده می‌شوند و `root` آن پایه را جابه‌جا
می‌کند؛ نتیجه absolute می‌ماند تا ساخت از هر cwd همان فایل‌ها را بسته‌بندی کند.

نمونهٔ کامل و واقعی: `Examples/KngSmoke/kng-smoke.kngproj` (۱۳ خط، یک `main.cpp`,
یک دارایی). خروجی واقعیِ همین فایل روی این box:

```
==> building Examples/KngSmoke/kng-smoke.kngproj for auto as KNG
 ok  kng-smoke.kng
      target     linux-x64
      toolchain  g++ (g++ (Debian 12.2.0-14+deb12u1) 12.2.0)
      payload    18.4 KiB  (1 translation units)
      assets     1 file(s), 0 shader(s), 36 B stored
      package    19.2 KiB
      time       compile 0.42s, link 0.05s, total 0.47s
 ok  ran the payload: exit 0 (the game printed above)
```

## ۴) Frontend ها: سازگاری و محدودیت هر زبان

جدول، داده است نه متن: `kimia frontends` همان را چاپ می‌کند، `build` پیش از
دست‌زدن به کامپایلر همان را می‌خواند، و تست‌ها سطر به سطرش را راه می‌روند.

| زبان | وضعیت | روی این باکس چه می‌شود | چه لازم دارد تا عوض شود |
|---|---|---|---|
| `cxx` | **Implemented** | هر `source =` کامپایل و لینک می‌شود؛ بایت‌های اول payload باید واقعاً PE/ELF/Mach-Oِ همان مقصد باشد، وگرنه ساخت می‌ایستد | هیچ — همین است که امروز اجرا می‌شود |
| `kgl` | **Partial** | مانیفست با **همان پارسر `Engine/KGL`** خوانده می‌شود (پارسر دوم ساخته نشده); world و هر model/texture/clip که مرجع دارد پیش از نوشتن راستی‌آزمایی و با مسیر repo-relative در بسته می‌نشینند (`kind = program`)؛ نیمهٔ نیتیو، همان `source =` میزبان است. **این مسیر با بازی واقعی (`Games/street_iran.kgame`) ساخته و اجرا شده** — `Examples/KngSmoke/kng-kgl.kngproj`، با `link =` روی `libkimia_kgl.a`؛ payload پارسر خودِ KGL را نیتیو اجرا می‌کند و `assets_checked=32` را از داخل بسته تأیید می‌کند | یک مسیر **AOT** برای برنامهٔ KGL. امروز KGL روی LogicRuntime تفسیر می‌شود، پس یک KNGِ ساخته‌شده از KGL کد موتور نیتیو دارد و منطق تفسیری — و این در `note` بسته ثبت می‌شود، چون «KGL کامپایل شد» همان تلهٔ تغییر پسوند است |
| `csharp` | **Refused** | ساخت با پیام همان سطر می‌ایستد و **هیچ فایلی نمی‌نویسد** | toolchain واقعی NativeAOT (`dotnet publish /p:PublishAot`) + پلی از فراخوانی‌های موتور به runtime. روی این باکس `dotnet` نیست؛ frontend ساختگی یعنی Wrapper با اسم تازه — همان چیزی که دستور ممنوع کرده |

«Refused» یعنی در کد: `build` پیش از probe کامپایلر به `frontend->state` نگاه
می‌کند و پیغام همان سطر را چاپ می‌کند. پیام خطای واقعی (تست‌شده):

```
XX kng-csharp: csharp frontend is not implemented: a real NativeAOT toolchain
(`dotnet publish /p:PublishAot`) plus a bridge from KIMIA's engine calls to the
AOT runtime. There is no dotnet on this box, so a frontend here would be a
wrapper with a new name — the one thing the brief rules out
```

## ۵) مقصد، container و ابزار

`targetTable()` تنها منبع اسم‌های مقصد است (اسم، triple، نوع container،
`e_machine`/`IMAGE_FILE_MACHINE`، این‌که cross با zig ممکن است یا نه). هر سطر یک
تست منفی لازم دارد: اگر مقصدی بدون مَژیک‌چک اضافه شود، تست جدول می‌شکند.

| مقصد | payload باید | cross از لینوکس |
|---|---|---|
| `windows-x64` | PE، `Machine = 0x8664` | بله، با zig تنها |
| `linux-x64` | ELF64، `e_machine = 62` | بله |
| `linux-arm64` | ELF64، `e_machine = 183` | بله (static-musl) |
| `android-arm64` | ELF64، `e_machine = 183` | ساخت روی دستگاه (Termux) |
| `macos-arm64` | Mach-O ۶۴ بیتی | ساخت روی دستگاه |

پیام خطا عدد می‌دهد، نه صفت: `e_machine is 62, and linux-arm64 needs 183`.
`target = auto` یعنی همین ماشین (`hostTarget()`); اگر ماشین مقصدِ شناخته‌شده‌ای
نباشد، **حدس نمی‌زند** و می‌ایستد.

**چرا zig:** یک باینری، clang ۲۲ درون خودش، musl و لینکر درون خودش — تنها راهی که
یک باکس لینوکسی هم PE ویندوز و هم ELF استاتیک arm64 تولید می‌کند، بی شش پکیج
sysroot. انتخاب ترتیب (`zig → clang++ → g++`) بر همین اساس است و حضور هرکدام با
اجرای `<exe> --version` سنجیده می‌شود — نه با حدس از روی نام.

اندازه‌های واقعیِ اندازه‌گیری‌شده روی همین box (zig ۰٫۱۷٫۰ از pypi، `-O2`، یک TU):

| آزمون | نتیجه |
|---|---|
| `linux-x64` با g++ | ELF، payload ۱۸٫۴ KiB، بسته ۱۹٫۲ KiB، کل ۰٫۴۷ ثانیه، اجرا exit 0 |
| `linux-x64` با zig، `static = yes`، `strip = no` | ELF استاتیک ۷٫۷۰ MB، ۴۳۱۲ سمبل باقی مانده (strip درست کار کرد وقتی خواسته نشد) |
| `windows-x64` با zig (cross) | **PE واقعی ۹۳۳٫۵ KiB**، `inspect` بسته را پذیرفت، کل ۶۳٫۷ ثانیه (۶۱٫۶s آن link سرد بود) |
| `linux-arm64` با zig (probe پیش از این گام) | ELF64 استاتیک musl، **۶۲ بایت**، و اجرا شد |
| `emit_ir = yes` با g++ | خطا: «emit_ir = yes and g++ cannot emit LLVM IR» — دروغ گفتن جایگزین نمی‌شود |
| `emit_ir = yes` با zig | `main.ll` با `; ModuleID = …` (متن واقعی، نه bitcode) |

آخری یک باگِ گرفتشده در همین گام است: `-S -emit-llvm -c` را که با هم بدهی، درایور
`-c` را آخر می‌خواند و **bitcode** داخل فایل `.ll` می‌ریزد. حالا `-c` فرستاده نمی‌شود
و اگر باز هم فایل با `BC` شروع شود، ساخت می‌ایستد.

## ۶) Runtime: روی دستگاه چه می‌دود

`kimia_kng` (از `kimia_kng_format` تنها ساخته می‌شود؛ بدون KGL، بدون pipeline) و
`kimia inspect|verify|run` هر دو **همان توابع** را صدا می‌زنند، پس «بستهٔ معتبر»
در درخت فقط یک تعریف دارد.

```
kimia_kng inspect <p.kng>        فهرست + رکورد ساخت
kimia_kng verify  <p.kng>        دوباره‌خوانی، چک‌سم تک‌تک blob‌ها، مَژیک payload
kimia_kng extract <p.kng> -d DIR [--payload-only]
kimia run <p.kng> [--dir DIR] [--fresh] [--dry-run] [-- args]
```

`run` این ترتیب است و هیچ مرحله‌ای جا نمی‌افتد: `inspect` (اگر verify نشد اجرا
نیست) → بررسی **مقصد با همین ماشین** → `extract` idempotent (سایز مساوی ⇒
بازنویسی نمی‌شود) → `chmod 0755` روی payload → `posix_spawn` با
`KNG_ROOT=<root>` و `KNG_PACKAGE=<package>`. بازی دارایی‌اش را با همان مسیر
نسبیِ recipe باز می‌کند و تنها چیزى که از launcher لازم دارد ریشه است.

دو تصمیم که باید دانسته شوند:

- اگر بسته برای مقصد دیگری ساخته شده، **پیش از استخراج** رد می‌شود:
  `this package is for windows-x64, and this machine is linux-x64 — KNG carries
  the payload as it was built, so nothing here can run it`. هیچ ترجمه‌ای (wine،
  ترجمهٔ بایت‌کد) در کار نیست و وانمود نمی‌شود.
- launcher `cwd` را عوض نمی‌کند. بازی برای پیدا کردن فایل‌هایش `KNG_ROOT` را
  می‌خواند؛ همین یک خط، دلیلش است که مثال `KngSmoke` عمداً با `KNG_ROOT` خوانده
  می‌شود تا روی میزبان و روی گوشی یک‌طور کار کند.

خروجی payload به بیرون منتقل می‌شود و code آن برگردانده می‌شود؛ سیگنال به
`128 + شماره` تبدیل می‌شود تا یک اسکریپت ساخت بتواند مثل هر برنامهٔ دیگری آن را
بخواند. `--dry-run` فقط خط اجرا را چاپ می‌کند.

## ۷) CLI

```
kimia build --format kng [--target T] [--project R.kngproj] [--out F]
                    [--toolchain zig|clang++|g++] [--keep-going] [--verbose] [--run]
kimia inspect|verify <package.kng>
kimia run <package.kng> [--dir WORK] [--fresh] [--dry-run] [-- args…]
kimia targets | kimia frontends
```

`--format` فقط `kng` را می‌پذیرد؛ دومی لازم است چون فرمت دوم به magic، runtime و
تست‌های خودش نیاز دارد — تصمیم است، نه فلگ. اگر در پوشهٔ جاری دقیقاً یک
`.kngproj` باشد، `--project` اختیاری است (روی کیبورد گوشی، تایپ کردنِ چیزی که
دیسک جوابش را می‌داند، عادت بدی است). `--verbose` هر فرمانی که به toolchain رفته
بدون کم‌وکاست چاپ می‌کند — کلمه‌ها کووت شده، همان‌طور که اجرا شدند. `--keep-going`
اشیاء را برای نگاه‌کردن نگه می‌دارد؛ بی آن‌ها بعد از موفقیت پاک می‌شوند.

## ۸) آنچه نیست (تا ادعای بی‌پشتوانه نشود)

- **PDB/CodeView، symbol server، ابزار دیدنِ کرش**: `strip = no` سمبل‌ها را در فایل
  نگه می‌دارد و kind `debug` جا برای آن‌ها است؛ ولی اتصال به دیباگر نوشته نشده.
- **پروفایل**: `KIMIA_KNG_PROFILE` و `RuntimeLoop::profileText()` در موتور هست؛
  پُلِ «گیم داخل بسته → ابزار پروفایل KIMIA» ساخته نشده. عددی از اینجا گزارش
  نمی‌شود چون اندازه گرفته نشده.
- **امضا، رمزنگاری، ضد‌دست‌کاری**: FNV است؛ هر کسی که فایل را بنویسد می‌تواند
  checksum را از نو حساب کند.
- **APK/AAB برای اندروید**: payload اندروید ساخته می‌شود ولی بستهٔ قابل‌نصب
  (manifest، signature، `assets/` بستهٔ گوگل) ساخته نمی‌شود؛ برای آن
  `Tools/make_embedded_assets.py` و `Engine/App/include/kimia/EmbeddedAssets.h`
  مسیر فعلی‌اند.
- **کراس‌کامپایل شیدر**: شیدرها به‌صورت فایل خام در بسته می‌نشینند؛ کامپایل‌کردن
  آن‌ها کار backend رندر است، نه KNG.
- **AOT برای KGL**: نیست. تا نیست، `language = kgl` همان `Partial` است.
- **قواعد بازی داخل payload اجرا نمی‌شود**: مسیر `project =` اندازه‌گیری‌شده است —
  `Games/street_iran.kgame` با `kimia::kgl::loadProject` (پارسر خودِ KGL، نه پارسر
  دوم) راستی‌آزمایی می‌شود، مانیفست و world با kind `program` در بسته می‌نشینند،
  و payloadِ میزبان از **داخل بسته** دوباره validate می‌کند و
  `assets_checked=32` را چاپ می‌کند (بخش ۵، سطر KGL). آنچه نیست این است که
  `LogicRuntime` داخل بسته قواعد را اجرا نمی‌کند؛ یعنی «بستهٔ KGLِ نیتیو» امروز
  = دارایی‌ها + مانیفست + یک میزبان نیتیو، نه منطق بازیِ کامپایل‌شده. تا سطر
  `kgl_execution` در noteها همین را می‌گوید، ادعا هم همان است.
- **C#**: نیست. تا `dotnet` روی باکس نباشد، frontend ساختگی هم ساخته نمی‌شود.
- **بیلد افزایشی/موازی**: هر TU پشت‌سرهم کامپایل می‌شود؛ کش ندارد. (بیلد کامل
  موتور روی Termux ≈۷ دقیقه، ولی این عدد KNG نیست.)
- **ویندوز/اندروید واقعی آزموده نشده**: PE تولید و verify شد، ولی روی ماشین
  ویندوزی **اجرا نشده**؛ `_spawnvp` و مسیر `#ifdef _WIN32` در `KngRuntime.cpp`
  کامپایل شده‌اند ولی اجرا شدنشان روی آن OS در این محیط قابل آزمایش نبود.

## ۹) چطور آزموده می‌شود

۲۵ تست در `Tests/src/KngTests.cpp` (بخش `kng_` در `kimia_tests`)، و ۸ قلم در
`Tests/engine.kgltest`. تست‌های منفی عمدی‌اند؛ هر کدام یک دروغِ ممکن را
می‌بندند:

| دروغی که باید رد شود | تست |
|---|---|
| یک فایل متنی با نام `game.exe` بیلد حساب شود | `kng_renaming_a_file_is_not_building_it` |
| ELF لینوکس در ظرف ویندوز، یا numberِ `e_machine` اشتباه | `kng_payload_must_be_an_image_for_its_target` |
| ELF ۳۲بیتی یا big-endian به‌جای ۶۴بیتی little | `kng_a_32_bit_or_big_endian_elf_is_not_a_kng_payload` |
| `../` در ایندکس، فیلد کم/زیاد، `path` تکراری، نسخهٔ ۲، بدون خط version | `kng_index_refuses_what_a_writer_could_not_have_meant` |
| یک بایت داخل بسته عوض شود، یا فایل بریده شود | `kng_verify_notices_one_flipped_byte_and_one_truncated_file` |
| اندازه‌های header با بازنویسیِ size تغییر کند | `kng_header_fields_cannot_be_repurposed` |
| دو payload، یا هیچ payload | `kng_a_package_has_exactly_one_payload` |
| داراییِ اشتباهی نیمی از باینری شود | `kng_an_asset_cannot_be_the_native_part_by_accident` |
| dedup فقط ادعا باشد و blob دوبار ذخیره شود | `kng_deduplicated_assets_share_one_blob_and_still_verify` |
| مسیرِ خارج از `dest`، `\`، حرف درایو، `.`, بایت کنترلی | `kng_path_rules_are_one_rule_shared_by_reader_and_writer` |
| اجرای بستهٔ مقصدِ دیگر روی این ماشین | `kng_runtime_refuses_a_package_built_for_another_platform` |
| اجرای بسته‌ای که verify نمی‌شود | `kng_runtime_refuses_to_launch_a_package_that_does_not_verify` |
| استخراجِ دوباره بایت‌ها را عوض کند یا execute‌پذیر نماند | `kng_runtime_extracts_a_package_and_marks_the_payload_runnable` |
| ایندکس با نوشتن‌خواندن عوض شود | `kng_index_text_round_trips_byte_for_byte`, `kng_package_round_trip_verifies_and_reports_its_entries` |
| اسم مقصد در دو جا دو جور نوشته شود | `kng_target_table_is_the_single_source_of_target_names`, `kng_host_target_is_a_target_the_table_knows` |
| `source` خالی، `name` نبودن، `opt = 9`, `strip = maybe`, کلید ناشناخته | `kng_recipe_is_strict_about_everything_it_does_not_know` |
| `flag = -ffast-math` یا `-fuse-ld=lld` که «نیتیو» را عوض می‌کند | `kng_flags_that_would_change_what_native_means_are_refused` |
| `language = csharp` موفق به‌نظر برسد و فایلی بماند | `kng_pipeline_stops_at_a_language_it_cannot_compile` |
| فایل `source` نباشد و دنبال مقصر بگردی | `kng_pipeline_names_the_missing_thing_before_it_names_a_compiler` |
| سطر جدول frontend بیشتر از کد ادعا کند | `kng_frontend_table_cannot_claim_more_than_the_code_does` |
| `link = -Wl,-rpath,/tmp` که لینکر را عوض کند، یا آرشیوی که هنوز ساخته نشده | `kng_recipe_is_strict_about_everything_it_does_not_know`, `kng_pipeline_names_a_link_input_that_is_not_there` |
| payload با ABI کتابخانهٔ استانداردِ آرشیوهای لینک‌شده نخورد و مقصر پیدا نشود | `kng_prebuilt_archives_make_the_probe_pick_a_host_compiler` |
| کلیدِ تکراری (`name`) و کلیدهای تکراری‌شدنی (`source`, `note`) | `kng_recipe_reads_a_real_project_and_its_repeatables` |

اجرای دستی مسیر کامل (همان کاری که suite می‌کند):

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build --target kimia_tests kimia_cli kimia_kng_runtime kimia_ktests_tool -j 8
./build/bin/kimia build --format kng --project Examples/KngSmoke/kng-smoke.kngproj \
    --out build/kng-smoke.kng --target auto --run
./build/bin/kimia_kng verify build/kng-smoke.kng
./build/bin/kimia build --format kng --project Examples/KngSmoke/kng-kgl.kngproj \
    --out build/kng-street-host.kng --run      # بازی واقعیِ KGL، از داخل بسته validate می‌شود
./build/bin/KTests run Tests/engine.kgltest --build-dir build
```

نتیجهٔ همین گام روی این باکس (دبیان ۱۲، بدون SDL2/EGL): **۶۹۵/۶۹۵ تست واحد سبز**،
که **۲۵** تازۀ آن‌ها KNG است (`./build/bin/kimia_tests kng_`)؛
`0 warning` با `-Werror` و `-Wconversion`. سوئیت `Tests/engine.kgltest`: **۲۵ سبز، ۰
قرمز و ۱ skip**، و **۸ قلمِ تازهٔ KNG** داخل همان ۲۵ است (بیلد واقعی و اجرای
`KngSmoke`، بیلد بازی واقعیِ KGL و اجرای میزبانش، verify، extract به دایرکتوری
دلخواه، و دو رد کردن: `--format` غلط و `language = csharp`). تنها skip
`asset audio optimizer` است، چون `ffmpeg` روی این باکس نیست. قلم‌های KNG از
`requires unix` استفاده می‌کنند، نه نام کامپایلر: گرامر سوئیت شناسه می‌خواهد و `g++`
شناسه نیست، و حضور کامپایلر از همین‌جا بدیهی است که باینری‌های سوئیت با همان کامپایلر
ساخته شده‌اند — «کدام یکی» را probe خودِ pipeline تصمیم می‌گیرد (zig → clang++ → g++ → c++، و وقتی
recipe آرشیو از پیش‌ساخته لینک می‌کند: کامپایلر میزبان اول).

همین عدد روی درخت تمیز (یعنی `85f8428` + فقط فایل‌های KNG، در یک worktree تازه با
همان دستور بالا، جایی که هیچ تغییر محلی ثبت‌نشده‌ای در کار نیست): **۶۹۱/۶۹۱ تست واحد
سبز** که **۲۵** تای آن‌ها همان تست‌های `kng_` هستند، و سوئیت **۲۳ سبز، ۰ قرمز، ۱ skip**
از **۲۴** قلم (۱۶ قلم قبلی + ۸ قلم KNG). یعنی KNG به هیچ تغییری که هنوز ثبت نشده
وابسته نیست؛ هر دو عدد با هم می‌خورند و فرقشان فقط شمارۀ تست‌های ثبت‌نشده است.

## ۱۰) گام‌های بعدی KNG

۱. `LogicRuntime` داخل payload: یک میزبان که قواعد `fn` را واقعاً اجرا کند، تا
   سطر `kgl` از «میزبان + دارایی» به «بازی قابل بازی در یک فایل» برسد.
۲. AOT برای KGL (backend مستقل، IR همان LLVM است) — تنها راهی که `kgl` را از
   `Partial` درمی‌آورد.
۳. بیلد افزایشی: کش بر پایهٔ checksum ورودی هر TU (زیرساختش در `Collected` هست).
۴. پروفایل: اتصال `KIMIA_KNG_PROFILE` به `kimia_prof` و یک قلم سوئیت روی عدد.
۵. بستۀ اندروید: `kng` → `assets/` در APK با `EmbeddedAssets`، تا پایپ‌لاین روی
   گوشی همان چیزی شود که روی میزبان است.
۶. C#: وقتی `dotnet` در محیط در دسترس بود، frontend حقیقی — نه wrapper.

مرجع کد: `Engine/KNG/` (۵ فایل منبع، ۴ هدر)، `Tools/src/kimia.cpp`،
`Examples/KngSmoke/`، `Tests/src/KngTests.cpp`. معماری کلی: `Documentation/Architecture.md`.
