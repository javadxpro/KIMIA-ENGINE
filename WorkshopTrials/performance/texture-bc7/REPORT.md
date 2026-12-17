# بهینه‌سازی منابع — گام آزمایشی فشرده‌سازی BC7 (BPTC RGB/RGBA)

## وضعیت واقعی

encoder/decoder مستقل و opt-in برای **BC7 (BPTC) RGB8/RGBA8** — `Engine/Graphics/include/kimia/Bc7.h` و `Engine/Graphics/src/Bc7.cpp` با `encodeBc7Rgb`، `encodeBc7Rgba`، `encodeBc7RgbMipChain` و `encodeBc7RgbaMipChain`. decoder داخلی هر **۸ حالت** BC7 (و حالت رزروشده → مشکی شفاف) را decode می‌کند؛ encoder فقط **modes 1, 4, 5, 6** تولید می‌کند (modes 0, 2, 3, 7 فقط decode). هیچ بخشی از asset pipeline یا renderer به این کد وصل نیست؛ GPU upload، کانتینر (DDS/KTX) و هیچ backend واقعی آزموده نشده است. این قابلیت فقط برای آزمون کد و benchmark است. پشتیبان `CMakeLists.txt` در `backup/CMakeLists-before-bc7.txt` ثبت شده است.

## قرارداد بیتی و semantics (تطبیق‌یافته با decoder مرجع bcdec و crosscheck شده)

چیدمان بیتی و semantics مطابق decoder مرجع **bcdec** ([iOrange/bcdec](https://github.com/iOrange/bcdec)، MIT؛ نسخهٔ مرجع در `.local/performance-bc7/bcdec-main/bcdec.h`، semantics در این گزارش مستند است) و مرجع حالت Direct3D 11 BC7 است:

- بیت‌ها **LSB-first** در ۱۲۸ بیت (بیت ۰ بایت ۰ اول)؛ ترتیب texel **t = y·4+x**. حالت = موقعیت اولین بیت ۱ (تا ۸؛ بدون بیت یک → رزرو → مشکی شفاف).
- ترتیب فیلدها: mode، سپس partition/rotation/selection، سپس همهٔ endpointهای رنگ (R0,R1,…G0,G1,…B0,B1,…)، سپس alphaها (A0,A1)، سپس **p-bitها**، سپس ایندکس‌های اولیه، سپس ایندکس‌های ثانویه. بیت‌های RGBA/A: {4,6,5,7,5,7,7,5}/{0,0,0,0,6,8,7,5}. partition: mode 0 → فیلد ۴بیتی، modes 1,3,7 → ۶بیتی (modes 2,7 نیز partition دارند)؛ modes 4/5: rotation دوبیتی + mode 4: index selection.
- **p-bits:** modes 0,3,6,7 = یکی per endpoint و روی هر ۴ کانال آن endpoint مشترک (mode 6: مقدار خام = (q<<1)|p با q هفت‌بیتی — endpoint مستقل ۸بیتی نیست)؛ mode 1 = یک p مشترک برای هر دو endpoint هر زیرمجموعه (ابتدا subset0)؛ modes 2,4,5 بدون p. ترتیب decode: همهٔ endpointها <<=1 → خواندن p-bits → گسترش `x = v << (8-j); v8 = x | (x >> j)` با j = bits + pFlag؛ بدون فیلد alpha → A = 255.
- **ایندکس‌ها:** indexBits = modes 0,1 → 3، mode 6 → 4، بقیه → 2؛ stream ثانویه: mode 4 → 3بیت (اولیه 2بیت)، mode 5 → 2بیت (هر دو 2بیت). texelهای **anchor** (فلگ 0x80 جدول partition؛ در حالت تک‌زیرمجموعه t=0) یک بیت کمتر ذخیره می‌کنند و مستقیم decode می‌شوند (باید < 2^(n-1) باشند)؛ encoder با **swap دو endpoint + وارونه‌سازی ایندکس‌ها** (که decode را حفظ می‌کند) این قید را برقرار می‌کند. وزن‌ها: w2={0,21,43,64}، w3={0,9,18,27,37,46,55,64}، w4={0,4,…,60,64}/64؛ interpolation `(a*(64-w)+b*w+32)>>6`. rotation (modes 4/5) پس از interpolation: 1=swap A/R، 2=A/G، 3=A/B.

## روش encoder (بهترین-از چند حالت با امتیاز decode واقعی)

- خروجی از **بهترینِ modes 1, 4, 5, 6** به‌صورت best-of؛ امتیاز هر کاندیدا با **decode بایت‌های خودش** (همان decoder داخلی که با bcdec crosscheck شده) محاسبه می‌شود، پس آمار کیفیت همیشه خروجی واقعی را توصیف می‌کند نه تخمین داخلی برازش.
- **mode 1 (دو زیرمجموعه، partition):** prefit هر ۶۴ partition با برازش یک‌تکراری، سپس refine کامل (سه تکرارِ PCA + کمترین مربعات + بازنگری ایندکس) روی ۸ partition برتر.
- **modes 4/5:** رمپ‌های مستقل رنگ/alpha (بدون p) با جست‌وجوی rotation و selection؛ **mode 6:** رمپ RGBA واحد با ایندکس ۴بیتی و p per endpoint.
- texelهای خارج از تصویر در بلوک‌های لبه‌ای **edge-replicate** می‌شوند و آمار فقط روی texelهای منطقی است؛ میانگین‌گیری mip (box-downsample) سمت CPU و بدون آگاهی gamma است.

## آزمون‌ها

`bc7_`: **۱۳/۱۳** — ASan/UBSan: **۱۳/۱۳** (پاک) — suite کامل: **۱۱۸۳/۱۱۸۳** با ۷ SKIP (`suite-bc7.log` در `.local/imagejob-regression/`).

- **چهار تست layout دست‌ساز:** بلوک‌های mode 6 (رمپ کامل)، mode 5 (rotation 1 = swap A/R)، mode 4 (selection 1 + دو stream با بیت‌های anchor متفاوت) و mode 1 (partition + p-bits مشترک) بیت‌به‌بیت با نوشتن دستی ساخته می‌شوند؛ رنگ‌های مورد انتظار از فرمول interpolation در خود تست محاسبه می‌شوند و با **decoder مرجع مستقل** (داخل تست، از semantics بالا نوشته شده — مسیر کد مجزا از موتور) قفل می‌خورند. این‌ها چیدمان بیتی، ترتیب p-bits، anchorها و rotation را مستقل از encoder قفل می‌زنند.
- **modes بدون خروجی:** بلوک‌های دست‌ساز modes 0, 2, 3, 7 (endpointها + p-bits یکتا + ایندکس‌ها) و حالت رزروشده (مشکی شفاف) قفل شده‌اند.
- تست‌های encoder: بلوک‌های ثابت (با قید parity مشترک p، خطای ≤ 1)، قطعیت (دو encode بایت‌به‌بایت یکسان)، **آمار = decode مرجع مستقل** (RGB و RGBA با alpha)، بلوک‌های لبه‌ای، **برنده شدن mode 1 با برازش دقیق روی محتوای دونقاطی** (partition 13 = دو ردیف بالا/پایین، خطای ≤ 1)، تک‌زیرمجموعه بودن گرادیان نرم، ساختار mip + برابری سطح پایه با encode تکی + رد شدن gate صفر (سطوح بالاتر مخلوط می‌شوند)، و ورودی نامعتبر/بودجه/NotOpaque به‌صورت transactional.
- **crosscheck با decoder مرجع bcdec** (harness در `.local/performance-bc7/crosscheck.cpp`): **۲۰۱٬۴۴۰ بلوک بایت‌به‌بایت یکسان** — ۲۰۰٬۰۰۰ بلوک شبه‌تصادفی (نیمی با پیشوند حالت معتبر اجباری، نیمی کاملاً تصادفی شامل حالت رزروشده) + ۱٬۴۴۰ بلوک خروجی encoder روی تصاویر تصادفی RGB/RGBA — با `bcdec_bc7` در همهٔ موارد **MATCH** (بدون هیچ اختلاف حتی یک واحدی در هیچ کانالی). یعنی decode داخلی موتور (که مبنای آمار و امتیازدهی است) عیناً decoder مرجع است.
- قرارداد آمار: `meanSquaredError`/`maximumChannelError` از decode بایت‌های خروجی محاسبه می‌شوند و در تست‌ها با decode مرجع مستقل برابرند.

**یادداشت صادقانهٔ توسعه:** sanitizer در حین توسعه دو باگ واقعی را گرفت که هر دو رفع شدند: (۱) اجرای قید anchor روی عضو اشتباهِ لیست texelها (به‌جای anchor واقعی هر زیرمجموعه که می‌تواند t=15 باشد) که باعث بریده‌شدن ایندکس anchor و عدم قطعیت می‌شد؛ (۲) پرنشدن آرایهٔ امتیاز partitionها در یک ویرایش میانی (خواندن حافظهٔ مقداردهی‌نشده → SEGV). هر دو اکنون با تست‌های layout و mode-1 قفل شده‌اند.

## Benchmark (`benchmark.cpp` — دو اجرا؛ صحنهٔ ۵۱۲×۵۱۲ چهارربع گرادیان/checker/نویز/ثابت + RGBA و نویز ۱۰۲۴²)

| سناریو | median (اجراهای ۱/۲) | آمار |
|---|---|---|
| تک‌سطحی 512×512 | 30927.995 / 30486.219 ms | mse 192.335، max channel 184 |
| زنجیرهٔ mip ۱۰ سطحی | 42490.522 / 41019.222 ms | payload 349552 بایت (ثابت ۱۶ بایت/بلوک = 8 bpp) |
| RGBA 256×256 | 9653.466 / 9454.120 ms | mse 868.031، max channel 169 |
| نویز خالص 1024×1024 (یک اجرا) | 157772.062 / 149382.569 ms | mse 1125.705، max channel 185 |

ترکیب حالت‌ها در هر دو اجرا **یکسان** (encoder قطعی است):

- صحنهٔ 512² (۱۶۳۸۴ بلوک): mode1 821، mode4 3687، mode5 7729، mode6 4147
- RGBA 256² (۴۰۹۶ بلوک): mode1 26، mode4 4070
- نویز 1024² (۶۵۵۳۶ بلوک): mode1 5997، mode4 59539

(در نویز، mode4 با جفت stream و rotation از partitionها بهتر عمل می‌کند؛ در صحنهٔ مصنوعی mode5 بیشترین بلوک‌ها را می‌برد. هیچ بلوک reserved تولید نمی‌شود.) نسبت به encoder پنج‌حالتی ETC2 (≈14500 ms برای 1024²) حدود **۱۰ برابر کندتر** است (جست‌وجوی best-of با prefit ۶۴partition + refine) — صادقانه گزارش می‌شود؛ **بهینه‌سازی سرعت مهم‌ترین کار باقی‌مانده** است. mse بالا مربوط به ربع نویزی مصنوعی است؛ با gate پیش‌فرض (mse 16 / channel 16) همین محتوا **reject** می‌شود و benchmark عمداً با gate آزاد فقط اندازه‌گیری می‌کند. زمان‌ها فقط CPU میزبان sandbox است؛ مصرف offline، نه realtime. همهٔ نمونه‌ها مصنوعی‌اند.

## محدودیت‌های صادقانه

- **فشرده‌سازی بدون اتلاف نیست مگر محتوای خاص:** حتی بلوک‌های دو رنگ ممکن است به‌خاطر قید p-bit مشترک (parity چهار کانال) تا ۱ واحد خطا داشته باشند (تست‌ها این را قفل زده‌اند).
- modes 0, 2, 3, 7 فقط **decode**؛ BC6H (HDR)، نگاشت‌های sRGB، punch-through و هر کانتینری (DDS/KTX) پیاده‌سازی **نشده‌اند**.
- جست‌وجو heuristic است (PCA + کمترین مربعات + بازنگری ایندکس؛ بهینهٔ سراسری نیست) و فقط روی صحنه‌های مصنوعی/تصاویر تصادفی آزموده شده — نه محتوای هنری واقعی.
- آمار کیفیت از **decode مرجع CPU** است، نه sampling واقعی GPU؛ موفقیت encode به معنی پشتیبانی هیچ GPU/دستگاهی نیست و **هیچ Android، GLES، Windows یا GPU واقعی آزموده نشده** است.
- میانگین‌گیری mip سمت CPU و بدون آگاهی gamma است؛ رفتار مقداردهی اولیهٔ PCA روی ابرهای تک‌رنگ به fallback (ایندکس صفر) می‌رسد.

## منابع و کار باقی‌مانده

- decoder مرجع **bcdec** ([iOrange/bcdec](https://github.com/iOrange/bcdec)، MIT) — ملاک semantics و crosscheck؛ مرجع حالت Direct3D 11 BC7 (Microsoft docs). جدول‌های partition (۶۴×۲ و ۶۴×۳ با فلگ anchor) از همان مرجع بازنویسی شده و در هر دو decoder (موتور و تست) یکسان است.
- باقی‌مانده: **ASTC**، بهینه‌سازی سرعت جست‌وجو (pruning کاندیداها، prefit ارزان‌تر، جدول‌بندی)، حالت‌های خروجی 0/2/3/7 در صورت نیاز، کالیبراسیون کیفیت با تصاویر واقعی، کانتینر KTX با query قابلیت واقعی، upload GPU (query و fallback per-backend) و integration در asset pipeline. هیچ stage، commit، push یا تغییر شاخه انجام نشده است.
