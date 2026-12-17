# بهینه‌سازی منابع — گام آزمایشی culling نرم‌افزاری

> به‌روزرسانی: از زمان این اندازه‌گیری، مسیر اختیاری موازی نیز اضافه شده است؛ برای وضعیت و آزمون آن به `WorkshopTrials/performance/jobs/REPORT.md` مراجعه کنید. اعداد زیر برای مسیر سری هستند.

## وضعیت و محدوده

این کار **تمام شدن Frustum Culling یا پنج بهینه‌سازی نیست**. تابع اختیاری `renderSoftwareWithSideCulling` در `Engine/Renderer/include/kimia/SoftwareCulling.h` و `src/SoftwareCulling.cpp` به رندر نرم‌افزاری وصل است، ولی هیچ مسیر پیش‌فرض بازی، World، Android، GL/GLES یا D3D11 آن را فراخوانی نمی‌کند. (به‌روزرسانی: بعداً ادغام opt-in با `KIMIA_SOFTWARE_CULLING` در capture نرم‌افزاری World اضافه شد؛ پیش‌فرض همچنان خاموش است — بخش «افزونهٔ بعدی» را ببینید.) این یک گام آزمایشی قابل فراخوانی توسط برنامه‌نویس است، نه کاهش تأییدشدهٔ نیاز سخت‌افزاری بازی.

- برای هر جسم AABB از موقعیت‌های فعلی مش محاسبه می‌شود و cache وجود ندارد؛ در نتیجه تغییر مش بین فریم‌ها در آزمون لحاظ شده است. این روش O(vertices) است و برای مش‌های بزرگ یا عمدتاً مرئی ممکن است هزینه‌زا باشد.
- فقط چهار صفحهٔ کناری، با حاشیهٔ دو پیکسل تصویر، آزمایش می‌شوند. صفحهٔ نزدیک و دور برای این رندرر فیلتر نمی‌شوند: رسترایزر موجود قرارداد clipping کامل GPU ندارد. برخورد با صفحهٔ چشم، مش نامعتبر برای bounds، تبدیل model غیر affine، یا دادهٔ عددی نامعتبر به حذف جسم منجر نمی‌شود.
- حاشیهٔ عددی اضافی از بزرگی عملیات ماتریس‌های اصلی و بدون اتکا به خنثی‌شدن مقادیر محاسبه می‌شود. این و حاشیهٔ پیکسل، اثبات ریاضی یکسانی برای تمامی ورودی‌ها و حالت‌های شناور نیستند؛ هندسه‌های افراطی و صحنه‌های واقعی نیازمند رگرسیون بیشتری هستند.
- scene ورودی و اشیا تغییر نمی‌کنند؛ فقط کپی برای پاس رنگ نرم‌افزاری ساخته می‌شود و خروجی صرفاً پس از موفقیت جایگزین می‌شود. این تابع هیچ shadow یا reflection pass را فیلتر نمی‌کند. برای GL باید دوربین و نور جداگانه قضاوت شوند تا shadow caster خارج قاب از دست نرود؛ D3D11 نیز نیازمند تأیید مستقل است.
- آمار تعداد کل، حذف‌شده و نامطمئن برگردانده می‌شود. فراخواننده باید عمر و عدم تغییر همزمان مش و textureهای ارجاع‌شده را مثل renderer اصلی تضمین کند.
- کد `Visibility` با آزمون چهار صفحه و امکان حاشیهٔ خطای اضافی گسترش یافت. CMake فایل‌های جدید و تست‌ها را می‌سازد. پیش از تغییر فایل‌های موجود پشتیبان در `backup/` گرفته شده است؛ هیچ stage، commit، push یا تغییر شاخه انجام نشده است.

## اعتبارسنجی اجراشده

- Linux x86-64، GCC 12.2، Release، هشدارهای پروژه با `-Werror`، fixtures و scratch ایزوله: build هدف `kimia_tests` موفق.
- `software_culling_`: **۵/۵**؛ مقایسهٔ تصویر native و فیلترشده، ۶۰ فریم با دوران، جابه‌جایی، scale منفی و شفافیت، تغییر واقعی مختصات مش متحرک و ورود دوباره به دید، مرز/guard، تقاطع صفحهٔ چشم، ورودی غیرمعتبر، model غیر affine و حفظ خروجی هنگام خطا.
- تست‌های `visibility_`: **۵/۵** و اجرای مستقل ASan/UBSan همراه leak detection برای هر دو گروه: **۵/۵ + ۵/۵**. نخستین فرمان ساخت sanitizer به‌دلیل تعریف‌نشدن `KIMIA_TEST_TMP` شکست خورد؛ پس از تعریف scratch ایزوله، ساخت و اجرا موفق شد.
- suite کامل مجدداً بعد از rebuild معتبر: **۱۰۸۹/۱۰۸۹** با exit 0، اما **۹ پیام SKIP**: دو Branding، سه EGL/GL و چهار asset اختیاری IFS/FBX. harness موارد skip را در شمارش pass منظور می‌کند. در یک build موازی قبلی، فایل تست حین compile تغییر کرد و شمارش قدیمی بود؛ پس از وادار کردن rebuild، تست پنجم و suite دوباره اجرا شدند و اعداد این بند متعلق به اجرای دوم است.
- `git diff --check` موفق. هیچ آزمون GPU واقعی، shadow، Windows، Android، GL/GLES یا D3D11 برای این قابلیت انجام نشده است. suite جای آزمون کامل بازی و animation واقعی را نمی‌گیرد.

## benchmark مصنوعی

اجرای `benchmark.cpp` با GCC `-O3` در Linux اشتراکی، ۲ گرم‌سازی و ۸ نمونه؛ ۱۰۱ جسم، هر جسم یک مش با ۲۰۰ تکرار یک مثلث، خروجی ۱۶۰×۱۶۰. زمان شامل خود تابع و ساخت صحنهٔ فیلترشده و bounds است؛ مقایسهٔ بایت تصاویر خارج از بازهٔ زمان‌سنجی است. همهٔ تصاویر برابر بودند:

| صحنه | بدون culling: میانه / بیشینه | با culling: میانه / بیشینه | حذف |
|---|---:|---:|---:|
| همهٔ ۱۰۱ جسم مرئی و هم‌مکان | ۱۸۵۹٫۵۱۳ / ۲۰۶۹٫۲۷۰ ms | ۱۸۸۷٫۸۶۳ / ۲۱۲۰٫۹۱۵ ms | ۰ |
| ۱۰۰ جسم عمداً خارج قاب | ۴۸٫۳۲۰ / ۷۲٫۰۸۷ ms | ۲۷٫۱۶۵ / ۳۱٫۷۰۸ ms | ۱۰۰ |

اعداد نویزی و مختص این صحنهٔ مصنوعی هستند، نه FPS بازی، مقایسهٔ قابل اتکا روی دستگاه یا تضمین افزایش سرعت. تفاوت مرئی‌بودن صحنه هزینه و منفعت را تغییر می‌دهد؛ دادهٔ واقعی و سنجش CPU/GPU و انرژی لازم است.

بازتولید benchmark از ریشه:

```sh
mkdir -p .local/performance-software-culling
c++ -std=c++17 -O3 -DNDEBUG -Wall -Wextra -Wpedantic -Wshadow -Wconversion \
  -Wsign-conversion -Wdouble-promotion -Werror -IEngine/Core/include \
  -IEngine/Math/include -IEngine/Graphics/include -IEngine/Renderer/include \
  Engine/Renderer/src/SoftwareRenderer.cpp Engine/Renderer/src/Visibility.cpp \
  Engine/Renderer/src/SoftwareCulling.cpp Engine/Core/src/JobSystem.cpp \
  WorkshopTrials/performance/software-culling/benchmark.cpp -pthread \
  -o .local/performance-software-culling/benchmark
.local/performance-software-culling/benchmark
```

## افزونهٔ بعدی — ادغام opt-in در مسیر capture نرم‌افزاری

culling حالا از بیرون از کتابخانه هم قابل استفاده است (پشتیبان‌های `-before-quality-integration` در `backup/`):

- **API فیلتر صحنه**: `filterSoftwareSceneSideCulling` (سری و موازی) صحنهٔ فیلترشده برمی‌گرداند تا هر مسیر رندر دلخواهی از آن استفاده کند؛ `renderSoftwareWithSideCulling`/`Parallel` از همان هسته بهره می‌برند (رفتار قبلی بدون تغییر).
- **ترکیب با `renderSoftwareWithQuality`**: فیلد `culling` و `jobs` در `SoftwareQualityRequest`؛ culling پیش از هر دو حالت Native/SSAA (و fallback آن) اجرا و در status گزارش می‌شود (`activeCulling`, `culledObjects`, `uncertainObjects`). حالت ناشناخته، `jobs` تهی برای موازی، یا شکست فیلتر، کل فراخوانی را با reason و بدون تغییر خروجی رد می‌کند. پیش‌فرض `Off` است و مسیر قبلی را بایت‌به‌بایت حفظ می‌کند.
- **World opt-in**: `KIMIA_SOFTWARE_CULLING=side|parallel` (پیش‌فرض خاموش؛ مقدار ناشناخته هشدار و خاموش می‌ماند). تنها یا همراه `KIMIA_SOFTWARE_AA=ssaa2x/auto` کار می‌کند؛ برای موازی یک JobSystem (۴ worker) تنها در صورت درخواست ساخته می‌شود. روی capture GL غیرفعال و صادقانه گزارش می‌شود؛ D3D11/Android/WebGL را در بر نمی‌گیرد.

### آزمون‌ها و smoke

- تست‌های software: **۴۰/۴۰** (۳۶ قبلی بدون تغییر + ۴ جدید: هویت پیکسلی Native و SSAA با/بدون culling سری/موازی، ترکیب با fallback SSAA، رد misuse به‌صورت transactional، و دست‌نخوردن صحنهٔ source در فیلتر). ASan/UBSan/leak: **۱۳/۱۳** برای پکیج quality. suite کامل: **۱۱۴۹/۱۱۴۹** با ۹ SKIP.
- smoke واقعی World با `EGL_PLATFORM=invalid`: `KIMIA_SOFTWARE_CULLING=side` تنها → لاگ `software Native active (culling=side)`؛ `KIMIA_SOFTWARE_AA=ssaa2x` + `culling=parallel` → `software SSAA 2x active (culling=parallel)`. HTTP بدون مجوز ۴۰۱ و JPEG معتبر ۱۶۰×۱۲۰ دریافت شد؛ سرور متوقف شد. این آزمون GPU/Android نیست.

### Benchmark ادغام (صحنهٔ ۲۵۶ جسمی benchmark قبلی، ۶۴×۶۴، ۱۲ نمونه)

| مسیر quality | اشیای حذف‌شده | median/max | تصویر |
|---|---|---|---|
| culling خاموش | 0 | 32.687 / 63.046 ms | مرجع |
| side | 255 | 21.402 / 37.417 ms | یکسان |
| parallel (۴ worker) | 255 | 5.831 / 18.869 ms | یکسان |

همانند benchmark مستقل، سود تنها وقتی است که اشیای واقعاً خارج از قاب وجود داشته باشند؛ صحنه‌های متراکم داخل قاب سودی ندارند و overhead دارند. فعال‌سازی پیش‌فرض همچنان انجام نشده و نیازمند سنجش صحنه‌های واقعی است.

## کار باقی‌مانده

پیش از فعال‌سازی پیش‌فرض، سنجش صحنه‌های واقعی و حالت‌های مرزی عددی و animation لازم است؛ همچنین یکپارچه‌سازی مستقل پاس‌های color/shadow و اندازه‌گیری هر backend. چهار موضوع دیگر یعنی LOD خودکار، Job System عمومی، فشرده‌سازی GPU Texture و کیفیت خودکار دستگاه هنوز integration کامل ندارند (ماژول‌های آزمایشی آن‌ها در گزارش‌های `performance/lod`، `performance/jobs`، `performance/texture-bc1` و `performance/adaptive-quality` ثبت شده است). در Windows باید دست‌کم D3D11 و قالب‌های BC و رفتار driver تأیید شوند؛ در Android باید NDK، GLES و پشتیبانی واقعی ETC/ASTC روی دستگاه و fallback آزموده شوند. انتخاب کیفیت نیازمند سنجش زمان فریم و محدودیت حافظه، نه حدس صرف از نام دستگاه است. پس از اتمام هر پنج، ادامهٔ برنامهٔ تصویر، فرمت‌ها، مو، مش و battleground به ترتیب مصوب خواهد بود.
