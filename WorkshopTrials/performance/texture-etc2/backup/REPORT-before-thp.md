# بهینه‌سازی منابع — گام آزمایشی فشرده‌سازی ETC2 RGB

## وضعیت واقعی

encoder مستقل و opt-in برای **ETC2 RGB8 با حالت‌های ETC1-compatible** (individual و differential): `Engine/Graphics/include/kimia/Etc2.h` و `Engine/Graphics/src/Etc2.cpp` با `encodeEtc2Rgb` و `encodeEtc2RgbMipChain`. هیچ بخشی از asset pipeline یا renderer به این کد وصل نیست؛ GPU upload، کانتینر (KTX/DDS) و هیچ backend واقعی آزموده نشده است. این قابلیت فقط برای آزمون کد و benchmark است. پشتیبان `CMakeLists.txt` در `backup/CMakeLists-before-etc2.txt` پیش از افزودن دو منبع ثبت شده است.

## قرارداد بیتی و محدودیت‌ها

چیدمان دقیقاً از Khronos [OES_compressed_ETC1_RGB8_texture](https://registry.khronos.org/OpenGL/extensions/OES/OES_compressed_ETC1_RGB8_texture.txt) پیروی می‌کند (نقل قول امانتدارانه از همان متن):

- هر بلوک 4×4 = ۸ بایت؛ بیت ۳۳ = `diffbit` (۰ = individual با baseهای RGB444 با replicate nibble، ۱ = differential با base1 پنج‌بیتی و deltaهای سه‌بیتی دومکملی ∈ [-4,3])؛ بیت ۳۲ = `flipbit` (۰ = دو زیربلوک 2×4 کنار هم، ۱ = دو زیربلوک 4×2 روی هم). جدول‌های modifier هشت‌تایی (مثلاً [-8,-2,2,8] … [-183,-47,47,183]) و نگاشت pixel index طبق جدول 3.17.3: (msb,lsb)=(0,0)→+a، (0,1)→+b، (1,0)→-a، (1,1)→-b. ترتیب حروف پیکسل‌ها column-major: t = x*4+y.
- **محدودیت‌های صادقانه:** حالت‌های T/H/planar از ETC2، EAC alpha، punch-through alpha و هر کانتینری پیاده‌سازی **نشده‌اند** — خروجی فقط زیرمجموعهٔ ETC1-compatible است (که برای decoderهای ETC2 معتبر است). encoder جست‌وجوی محلی است (base از میانگین + بازآرایی Lloyd تا ۴ تکرار + جست‌وجوی ۸ جدول)، نه جست‌وجوی فراگیر؛ برای رنگ‌های ثابت ممکن است باقی‌ماندهٔ کوچکی بماند حتی وقتی ترکیب base+modifier دقیق موجود است. میانگین‌گیری mip سمت CPU و بدون آگاهی gamma است. رفتار بلوک‌های differential با سرریز در spec «تعریف‌نشده» است؛ encoder هرگز چنین بلوکی نمی‌سازد (به بازهٔ معتبر clamp می‌کند) و تست‌ها validity همهٔ بلوک‌ها را با decoder مستقل بررسی می‌کنند. texelهای خارج از تصویر در بلوک‌های لبه‌ای replicate می‌شوند (طبق spec این texelها هرگز sample نمی‌شوند) و آمار کیفیت فقط روی texelهای منطقی است. موفقیت encode به معنی پشتیبانی هیچ GPU/دستگاهی نیست؛ هیچ Android، GLES یا GPU واقعی آزموده نشده است.

## آزمون‌ها

`etc2_`: **۸/۸** — ASan/UBSan/leak: **۸/۸** — suite کامل: **۱۱۶۵/۱۱۶۵** با ۹ SKIP (`suite-etc2.log`).

- decoder مرجع **مستقل** داخل تست‌ها از متن spec بازنویسی شده (جداول به ترتیب spec و نگاشت (msb,lsb) صریح) و سه نمونهٔ عددی spec را قفل می‌زند: مثال individual (base (238,51,136))، مثال differential (base2 (198,49,24))، و مثال نگاشت modifier (index 01 → +29).
- قرارداد آمار: `meanSquaredError`/`maximumChannelError` گزارش‌شده دقیقاً برابر خطای decode مرجع روی texelهای منطقی است (در چندین تست با تصاویر الگودار).
- بلوک‌های ثابت (مرز ۲ برای رنگ روی grid)، split عمودی/افقی داخل یک بلوک (هر زیربلوک ≤ ۴ خطا)، بلوک‌های لبه‌ای 5×3، ایمنی بلوک‌های undefined (الگوهای افراطی → همه valid)، ساختار زنجیرهٔ mip (۸→۴→۲→۱ با برابری سطح ۰ با encode تک‌سطحی و قطعیت)، gate/budget/transactional (شامل NotOpaque و InvalidInput بدون تغییر خروجی).

## Benchmark (`benchmark.cpp` — 1024×1024 مصنوعی: چهارربع گرادیان/checker/نویز/ثابت)

| سناریو | median | آمار |
|---|---|---|
| تک‌سطحی (اجراهای ۱/۲) | 1294.266 / 1305.498 ms | mse 664.845، max channel 205 |
| زنجیرهٔ mip ۱۱ سطحی (اجراهای ۱/۲) | 1727.247 / 1721.529 ms | payload 699064 بایت |

ترکیب بلوک‌ها در هر دو اجرا یکسان (encoder قطعی است): 47404 differential و 18132 individual از 65536 بلوک. mse بالا و max channel 205 مربوط به ربع نویزی مصنوعی است (۲۵٪ تصویر تقریباً تصادفی)؛ با gate پیش‌فرض (mse 16 / channel 16) همین تصویر **reject** می‌شود و benchmark عمداً با gate آزاد فقط اندازه‌گیری می‌کند. زمان‌ها فقط CPU میزبان sandbox است؛ encoder جست‌وجوی محلی است و برای مصرف offline قابل قبول است، نه realtime. همه نمونه‌ها مصنوعی‌اند.

## منابع و کار باقی‌مانده

- مشخصات Khronos [OES_compressed_ETC1_RGB8_texture](https://registry.khronos.org/OpenGL/extensions/OES/OES_compressed_ETC1_RGB8_texture.txt) چیدمان بیتی، جدول‌های modifier، نگاشت pixel index و قانون سرریز را تعیین می‌کند. extension [OES_texture_compression_ETC2](https://registry.khronos.org/OpenGL/extensions/OES/OES_texture_compression_ETC2.txt) حالت‌های T/H/planar و EAC را اضافه می‌کند که اینجا نیامده‌اند.
- باقی‌مانده: حالت‌های T/H/planar (کیفیت بهتر برای ناحیه‌های دوخوشه‌ای/گرادیانی)، EAC alpha و punch-through، کانتینر KTX با query قابلیت واقعی، بهبود سرعت/کیفیت جست‌وجو (کالیبراسیون با تصاویر واقعی)، upload GPU (query و fallback per-backend) و integration در asset pipeline. BC7 و ASTC نیز پیاده‌سازی نشده‌اند. هیچ stage، commit، push یا تغییر شاخه انجام نشده است.
