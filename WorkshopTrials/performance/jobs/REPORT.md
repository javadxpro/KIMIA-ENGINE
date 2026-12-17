# بهینه‌سازی منابع — Job System و culling موازی آزمایشی

## وضعیت واقعی

این گام یک worker pool عمومی و یک اتصال اختیاری به culling رنگ نرم‌افزاری اضافه می‌کند، اما هیچ‌کدام را در runtime پیش‌فرض بازی فعال نمی‌کند. بنابراین بهبود سرعت بازی، Android، Windows، Web یا GPU اثبات نشده و **هیچ‌یک از پنج بهینه‌سازی هنوز کامل اعلام نمی‌شود**.

## پیاده‌سازی

- `Engine/Core/include/kimia/JobSystem.h` و `src/JobSystem.cpp`: pool با ۱ تا ۶۴ worker صریح، صف FIFO محدود برای کارهای منتظر، `trySubmit` غیرمنتظر، `future` برای پایان و exception، و `shutdown` که کارهای پذیرفته‌شده را تمام کرده و threadها را join می‌کند. صف پر، کار خالی یا pool متوقف‌شده باعث رد بدون تغییر future خروجی می‌شوند؛ تخصیص حافظه می‌تواند exception بدهد.
- `parallelFor` کار را حداکثر به تعداد workerها دسته‌بندی می‌کند؛ اگر صف پر یا متوقف باشد آن بخش در thread فراخواننده انجام می‌شود. فراخوانی از worker هر pool به‌صورت سری انجام می‌شود تا انتظار تودرتو روی pool باعث deadlock خودکار نشود. هنگام exception، کارهای قبلاً ارسال‌شده منتظر می‌مانند، ولی اثرات جزئی ممکن است باقی بمانند.
- کارهای دیگر می‌توانند به caller وابسته باشند و بن‌بست ایجاد کنند؛ این API سیستم dependency، work stealing، لغو، اولویت، preemption یا سازوکار تضمین determinism نیست. shutdown منتظر کار تمام‌نشونده می‌ماند. فراخوانی shutdown از worker هر pool رد می‌شود و تخریب pool از worker ممنوع است و در این پیاده‌سازی به terminate منجر می‌شود. عمر داده‌ها و هماهنگ‌سازی mutation بر عهدهٔ فراخواننده است؛ API گرافیک نباید بدون مجوز context در worker اجرا شود.
- target جداگانهٔ CMake به نام `kimia_jobs` افزوده شد تا استفادهٔ صرف از `kimia_core` وابستگی worker pool نگیرد؛ renderer به این target لینک می‌شود، اما ساخت pool صریح است و worker پیش‌فرض راه‌اندازی نمی‌شود. آثار build و لینک در Web/Emscripten، Windows و Android هنوز آزموده نشده‌اند.
- `renderSoftwareWithParallelSideCulling` به‌صورت اختیاری bounds و آزمون صفحات را موازی می‌کند؛ ترتیب اشیا و rasterization سری می‌مانند. scene، مش‌ها و textureها باید تا پایان فراخوانی زنده و بدون تغییر همزمان باشند. صف پر و فراخوانی از worker از مسیر fallback بالا استفاده می‌کنند. فقط پاس رنگ نرم‌افزاری است؛ هیچ جسمی برای shadow یا سایر passها حذف نمی‌شود. مسیرهای GL/GLES و D3D11 تغییر نکردند.
- پشتیبان فایل‌های پیشین در `backup/` است. هیچ stage، commit، push یا تغییر شاخه انجام نشد.

## آزمون‌های اجراشده

- GCC 12.2، Linux x86-64، Release و هشدارهای سخت، asset/scratch ایزوله: build `kimia_tests` و `kimia_world_app` موفق؛ این فقط build است و اجرای پلتفرم‌های دیگر نیست.
- گروه `jobs_`: **۱۱/۱۱** شامل اندازهٔ نامعتبر، exception و ادامهٔ worker، صف پر، حفظ future، تخلیه و shutdown، FIFO تک-worker، فراخوانی تو در تو، اجرای fallback و چند producer همزمان با shutdown.
- گروه `software_culling_`: **۶/۶** شامل مقایسهٔ تصویر و آمار سری/موازی در چند فریم با mesh متغیر و اشیای شفاف، فراخوانی از worker و پس از shutdown.
- اجرای مستقل ترکیبی این دو گروه با **ASan/UBSan و leak detection: ۱۷/۱۷**؛ با **TSan: ۱۷/۱۷** در این محیط. اینها پوشش همهٔ interleavingها یا داده‌های واقعی نیستند.
- suite کامل پس از جداکردن target: **۱۱۰۱/۱۱۰۱** و exit 0، با **۹ SKIP** شامل ۲ Branding، ۳ EGL/GL و ۴ asset اختیاری IFS/FBX؛ harness skipها را در شمار pass می‌شمارد. `git diff --check` موفق.

## benchmark مصنوعی

Linux اشتراکی روی Intel Xeon 2.60GHz، GCC `-O3`، چهار worker، ۲ warmup و ۱۲ نمونه. خروجی‌ها در همهٔ نمونه‌ها با نسخهٔ سری مقایسه و برابر بودند. محیط دو CPU مجاز گزارش می‌کند و نتایج نویزی هستند؛ زمان pool از پیش ساخته‌شده اندازه گرفته شده و هزینهٔ ساخت thread در جدول نیست.

آزمون ۶۴ بخش محاسبات صحیح مستقل (میلی‌ثانیه):

| بار هر بخش | سری، میانه/بیشینه | ۶۴ job، میانه/بیشینه | parallelFor، میانه/بیشینه |
|---|---:|---:|---:|
| ۸ تکرار | ۰٫۰۰۰۲ / ۰٫۰۰۰۳ | ۰٫۱۰۱۲ / ۴٫۰۳۶۵ | ۰٫۰۵۳۸ / ۰٫۰۵۹۲ |
| ۲۰۰۰۰۰ تکرار | ۷۰٫۳۳۶۵ / ۹۶٫۳۲۸۶ | ۲۵٫۹۶۱۱ / ۳۲٫۱۴۴۱ | ۲۷٫۸۴۰۰ / ۴۰٫۲۴۷۷ |

آزمون مستقل رندر نرم‌افزاری: ۲۵۶ جسم با یک مش مشترک ۱۰۰۰۰ رأسی، ۱۰۰ مثلث تکراری در هر جسم، ۲۵۵ جسم عمداً خارج قاب، تصویر ۶۴×۶۴. bounds جداگانه برای هر جسم در هر فریم پیمایش می‌شود:

| حالت | حذف‌شده | میانه | بیشینه |
|---|---:|---:|---:|
| رندر بدون culling | — | ۳۵٫۸۲۵ ms | ۴۴٫۶۲۱ ms |
| culling سری و رندر | ۲۵۵ | ۲۸٫۰۵۷ ms | ۴۱٫۱۱۴ ms |
| culling موازی و رندر | ۲۵۵ | ۵٫۶۳۸ ms | ۱۸٫۸۱۳ ms |

این صحنه و اندازه‌گیری‌ها ساختگی، عمداً مناسب culling و فاقد cache bounds هستند. پراکندگی و بار سیستم مشترک بالاست؛ این نسبت‌ها معیار FPS بازی، مصرف انرژی، دستگاه واقعی یا تضمین سرعت نیستند. بار کوچک نشان می‌دهد overhead می‌تواند بسیار بیشتر از کار مفید باشد.

بازسازی benchmarkها از ریشه:

```sh
mkdir -p .local/performance-jobs
c++ -std=c++17 -O3 -DNDEBUG -pthread -Wall -Wextra -Wpedantic -Wshadow \
  -Wconversion -Wsign-conversion -Wdouble-promotion -Werror -IEngine/Core/include \
  Engine/Core/src/JobSystem.cpp WorkshopTrials/performance/jobs/benchmark.cpp \
  -o .local/performance-jobs/benchmark
.local/performance-jobs/benchmark
c++ -std=c++17 -O3 -DNDEBUG -pthread -Wall -Wextra -Wpedantic -Wshadow \
  -Wconversion -Wsign-conversion -Wdouble-promotion -Werror -IEngine/Core/include \
  -IEngine/Math/include -IEngine/Graphics/include -IEngine/Renderer/include \
  Engine/Core/src/JobSystem.cpp Engine/Renderer/src/SoftwareRenderer.cpp \
  Engine/Renderer/src/Visibility.cpp Engine/Renderer/src/SoftwareCulling.cpp \
  WorkshopTrials/performance/jobs/culling-benchmark.cpp -o .local/performance-jobs/culling-benchmark
.local/performance-jobs/culling-benchmark
```

## باقی‌مانده و پلتفرم‌ها

پیش از فعال‌سازی در موتور، workload واقعی و مرزبندی ownership، خاموش‌سازی، cancellation/dependencies مورد نیاز، بارهای کوچک و انرژی، و تکرار آزمون race و رگرسیون روی دستگاه لازم است. Web بدون پشتیبانی thread واقعی نیازمند بررسی و fallback جداگانه است. Windows/D3D11 و Android/NDK/GLES در این نوبت build یا اجرا نشده‌اند. Frustum در GPU و پاس سایه هنوز ادغام نشده است. LOD خودکار، فشرده‌سازی GPU Texture و تنظیم خودکار کیفیت دستگاه نیز در این نوبت پیاده‌سازی نشده‌اند. بعد از پایان واقعی هر پنج، مراحل تصویر، فرمت‌ها، مو، مش و battleground به ترتیب مصوب ادامه دارند.
