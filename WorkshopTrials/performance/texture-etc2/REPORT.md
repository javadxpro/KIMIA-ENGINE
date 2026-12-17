# بهینه‌سازی منابع — گام آزمایشی فشرده‌سازی ETC2 RGB (هر پنج حالت)

## وضعیت واقعی

encoder مستقل و opt-in برای **ETC2 RGB8 با هر پنج حالت**: individual، differential، **T، H و planar** — `Engine/Graphics/include/kimia/Etc2.h` و `Engine/Graphics/src/Etc2.cpp` با `encodeEtc2Rgb` و `encodeEtc2RgbMipChain`. هیچ بخشی از asset pipeline یا renderer به این کد وصل نیست؛ GPU upload، کانتینر (KTX/DDS) و هیچ backend واقعی آزموده نشده است. این قابلیت فقط برای آزمون کد و benchmark است. پشتیبان فایل‌ها در `backup/*-before-thp.*` و پشتیبان `CMakeLists.txt` در `backup/CMakeLists-before-etc2.txt` ثبت شده‌اند.

## قرارداد بیتی و semantics (تأییدشده با decoder مستقل)

چیدمان ETC1-compatible (individual/differential، جدول‌های modifier، نگاشت (msb,lsb)، ترتیب t=x*4+y) از Khronos [OES_compressed_ETC1_RGB8_texture](https://registry.khronos.org/OpenGL/extensions/OES/OES_compressed_ETC1_RGB8_texture.txt) است. semantics حالت‌های T/H/planar (انتخاب حالت، چیدمان بیت‌ها، جدول فاصله {3,6,11,16,23,32,41,64}) مطابق extension ETC2 و **به‌طور مستقل با decoder مرجع texgenpack** (استخراج‌شده از پیاده‌سازی libpng-based texgenpack؛ نسخهٔ مرجع در `.local/performance-etc2/ref-texgenpack-etc2.c` نگهداری می‌شود، semantics در این گزارش مستند است) تطبیق داده شده است:

- **انتخاب حالت:** diffbit (بیت ۳۳ = بیت ۱ بایت q3) صفر → individual؛ یک → ابتدا R سه‌بیتیِ sign-extended را به پنج‌بیتی اضافه می‌کنیم؛ سرریز R → **T**، سرریز G → **H**، سرریز B → **planar**، وگرنه differential معتبر.
- **T:** دو رنگ RGB444 (nibble-replicate) + فاصلهٔ ۳بیتی d؛ پالت: {C1، C2+d، C2، C2−d} با clamp بعد از گسترش به ۸بیت.
- **H:** دو رنگ RGB444؛ پالت {C1±d، C2±d}؛ **بیت کم‌ارزش ایندکس فاصله implicit است**: اگر C1 ≥ C2 (مقادیر گسترش‌یافته) آن بیت ۱ و وگرنه ۰ — encoder در صورت عدم تطابق baseها را جابه‌جا می‌کند و ایندکس‌ها را بازنشانی می‌کند؛ در صورت عدم امکان، آن کاندیدا کنار می‌رود (هرگز بلوک با فاصلهٔ اشتباه نمی‌سازد).
- **planar:** سه گوشهٔ RGB676 (O، H، V) با replicate بیتی؛ pred(x,y) = clamp((x·(H−O) + y·(V−O) + 4·O + 2) >> 2).
- بیت‌های آزادِ هدر (signature سه‌بیتی و بیت دومِ sign field) دقیقاً مطابق قاعدهٔ مرجع تنظیم می‌شوند تا تشخیص حالت در هر decoder معتبر ETC2 درست بماند.

**محدودیت‌های صادقانه:** EAC alpha، punch-through alpha و هر کانتینری پیاده‌سازی **نشده‌اند**. encoder جست‌وجوی محلی است (best-of-five per block: ETC1 با base از میانگین + Lloyd تا ۴ تکرار، planar با برازش کمترین مربعات + جست‌وجوی محدود ±1، T/H با k-means سبک روی هشت فاصله) نه جست‌وجوی فراگیر. میانگین‌گیری mip سمت CPU و بدون آگاهی gamma است. رفتار بلوک‌های differential با سرریز در spec «تعریف‌نشده» است؛ encoder هرگز چنین بلوکی نمی‌سازد. texelهای خارج از تصویر در بلوک‌های لبه‌ای replicate می‌شوند و آمار کیفیت فقط روی texelهای منطقی است. موفقیت encode به معنی پشتیبانی هیچ GPU/دستگاهی نیست؛ هیچ Android، GLES یا GPU واقعی آزموده نشده است.

## آزمون‌ها

`etc2_`: **۱۳/۱۳** — ASan/UBSan/leak: **۱۳/۱۳** — suite کامل: **۱۱۷۰/۱۱۷۰** با ۷ SKIP (`suite-etc2-thp.log`).

- decoder مرجع **مستقل** داخل تست‌ها (از spec نوشته شده، مسیر کد مجزا از موتور) اکنون هر پنج حالت را decode می‌کند و سه نمونهٔ عددی spec ETC1 را قفل می‌زند. سه تست **layout دست‌ساز** بایت‌های T، H و planar را با مقادیر دستی محاسبه‌شده قفل می‌زنند (شامل رفتار implicit-bit حالت H در دو جهت ترتیب رنگ‌ها) و فرمول صفحهٔ planar را برای هر ۱۶ پیکسل بررسی می‌کنند.
- تست‌های انتخاب حالت: گرادیان نرم → planar (خطای ≤ ۸ کانال)، بلوک دوخوشه‌ای → T/H (هم‌بستگی آمار با decode مرجع)، به‌علاوهٔ قطعیت، آمار-برابر-decode، بلوک‌های لبه‌ای، ایمنی الگوهای افراطی و gate/transactional قبلی.
- **cross-check با decoder مرجع texgenpack** (harness در `.local/performance-etc2/crosscheck.cpp`): ۱۱ سناریو (گرادیان/دوخوشه/شطرنجی افراطی/لبه/نویز تصادفی قطعی/نویز بلوکی) — در **همه** موارد آمار decode مرجع (mse و max) **دقیقاً** برابر آمار گزارش‌شدهٔ موتور؛ هر پنج حالت در خروجی دیده شد (مثلاً گرادیان: ۹/۹ planar، دوخوشه: ۴/۴ H، شطرنجی: ۴/۴ T). این یعنی بایت‌های خروجیِ هر پنج حالت توسط یک decoder مستقل ETC2 عیناً همان‌طور که encoder می‌پندارد decode می‌شوند.
- قرارداد آمار: `meanSquaredError`/`maximumChannelError` از decode داخلی بلوک‌های خروجی محاسبه می‌شوند و در تست‌ها با decode مرجع برابرند.

## Benchmark (`benchmark.cpp` — 1024×1024 مصنوعی: چهارربع گرادیان/checker/نویز/ثابت)

| سناریو | median (اجراهای ۱/۲) | آمار |
|---|---|---|
| تک‌سطحی | 14500.813 / 14333.893 ms | mse 508.675، max channel 178 |
| زنجیرهٔ mip ۱۱ سطحی | 19105.376 / 19349.909 ms | payload 699064 بایت |

ترکیب بلوک‌ها در هر دو اجرا **یکسان** (encoder قطعی است) و اکنون شامل هر پنج حالت است: از ۶۵۵۳۶ بلوک — individual 1317، differential 0، T 3811، H 11684، planar 48724. (differential در این صحنه هرگز برنده نمی‌شود چون گزینه‌های گسترش‌یافته بهترند؛ جایگزینی حذف نشده و برای محتوای ETC1-خالص همچنان استفاده می‌شود.) نسبت به encoder زیرمجموعهٔ ETC1 قبلی (≈1300 ms) حدود **۱۱ برابر کندتر** است (جست‌وجوی best-of-five با k-means هشت‌فاصله‌ای) — صادقانه گزارش می‌شود؛ بهینه‌سازی سرعت باقی‌مانده است. mse از 664.845 به 508.675 و max channel از 205 به 178 بهبود یافت. mse بالا مربوط به ربع نویزی مصنوعی است؛ با gate پیش‌فرض (mse 16 / channel 16) همین تصویر **reject** می‌شود و benchmark عمداً با gate آزاد فقط اندازه‌گیری می‌کند. زمان‌ها فقط CPU میزبان sandbox است؛ مصرف offline، نه realtime. همه نمونه‌ها مصنوعی‌اند.

## منابع و کار باقی‌مانده

- Khronos [OES_compressed_ETC1_RGB8_texture](https://registry.khronos.org/OpenGL/extensions/OES/OES_compressed_ETC1_RGB8_texture.txt) (چیدمان ETC1)؛ extension OES_texture_compression_ETC2 و paper Strom/Pettersson GH07 (طراحی حالت‌های T/H/planar). semantics نهایی T/H/planar با decoder مرجع **texgenpack** (کد استخراج‌شده در `.local/performance-etc2/ref-texgenpack-etc2.c` — کد خارج از مخزن، این گزارش semantics را نگه می‌دارد) تطبیق و با cross-check تأیید شده است. توجه: در یک مورد، paper و decoder مرجع در ساخت پالت H اختلاف دارند (paper از base1 و decoder از base2)؛ **decoder مرجع ملاک** قرار گرفت و cross-check آن را تأیید می‌کند.
- باقی‌مانده: **BC7 و ASTC**، EAC alpha و punch-through، کانتینر KTX با query قابلیت واقعی، بهینه‌سازی سرعت جست‌وجو (کاهش هزینهٔ k-means/planar) و کالیبراسیون کیفیت با تصاویر واقعی، upload GPU (query و fallback per-backend) و integration در asset pipeline. هیچ stage، commit، push یا تغییر شاخه انجام نشده است.
