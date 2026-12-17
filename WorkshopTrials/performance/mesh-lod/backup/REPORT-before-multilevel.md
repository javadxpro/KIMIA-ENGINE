# بهینه‌سازی منابع — LOD عمومی مش (vertex clustering)

## وضعیت و دامنه

این مرحله decimation آزمایشی و قطعی برای **هر مش مثلثی index‌دار** اضافه می‌کند؛ مکمل `generatePlanarGridLod` که فقط شبکه‌های تخت مستطیلی را می‌پذیرد. تابع جدید `generateVertexClusterLod` در `Engine/Graphics/include/kimia/MeshLod.h` و `src/MeshLod.cpp` است و **به هیچ renderer متصل نیست**. هیچ mesh از asset pipeline یا World با آن جایگزین نمی‌شود.

## رفتار

- رأس‌های داخل یک سلول محوری (ضلع `cellSize`، مبدأ گوشهٔ min محدوده) در نمایندهٔ centroid ادغام می‌شوند؛ نرمال میانگین‌گیری و unit می‌شود (اگر جمع نرمال‌ها صفر شود، نرمال اولین رأس همان سلول)، و UV میانگین می‌گیرد. مثلث‌هایی که رأس‌هایشان به کمتر از دو cluster متمایز برسد حذف می‌شوند؛ ترتیب authored رأس‌ها حفظ می‌شود. رأس‌های بدون مراجعه حذف و name/material کپی می‌شوند.
- خواص محافظه‌کارانه: centroid ها داخل AABB ورودی می‌مانند (تا گردش ممیز شناور)، نرمال‌های خروجی unit هستند، UVها داخل بازهٔ ورودی می‌مانند، و همان ورودی/`cellSize` همیشه خروجی byte-identical می‌دهد. انتساب سلول floating-point است؛ رأس دقیقاً روی مرز ممکن است پس از translate/rescale گروه دیگری بگیرد.
- `Generated` فقط وقتی واقعاً ساده‌سازی رخ داده باشد (رأس ادغام یا مثلث حذف)؛ در `NotApplicable`/`InvalidInput`/`BudgetExceeded` خروجی دست‌نخورده می‌ماند. ورودی نامعتبر (NaN/بی‌نهایت، نرمال صفر، index خارج بازه، `cellSize` نامعتبر یا آن‌قدر ریز که index سلول سرریز کند) رد می‌شود.
- **این LOD خطای bounded ندارد**: جابه‌جایی رأس، میانگین نرمال/UV و تغییر پوشش raster می‌تواند silhouette، نورپردازی، texture و جهت هندسی مثلث لاغر باقی‌مانده را تغییر دهد؛ LOD popping محتمل است. جایگزین collider، مش skinned/شفاف یا per-face shading نیست. rebuild هنگام تغییر ورودی لازم است.
- این مرحله LOD مبتنی بر حذف vertex (QEM/edge-collapse)، سطح‌بندی چند LOD، معیار خطای تصویری، cache شدن در runtime، جایگزینی خودکار asset و GPU یا Android ندارد.

## آزمون‌ها

- Linux x86-64 GCC 12.2 strict (`-Werror` با conversion/shadow/double-promotion): build موفق.
- `mesh_lod_`: **۹/۹** — کاهش شبکه و حفظ AABB/winding تخت، قطعیت، تغییرناپذیری با translate (با پارامترهای دور از مرز سلول)، حفظ ورودی و رد aliasing، رد ورودی/بودجهٔ نامعتبر، لزوم ساده‌سازی واقعی، حذف مثلث cluster-degenerate، جوش box و نرمال unit، میانگین UV و حذف رأس بدون مراجعه.
- ASan/UBSan با leak detection: **۹/۹**.
- suite کامل: **۱۱۳۱/۱۱۳۱** با exit 0 و **۹ SKIP** (دو Branding، سه EGL/GL، چهار asset اختیاری IFS/FBX)؛ harness موارد skip را pass می‌شمارد.

## Benchmark

مش مصنوعی terrain (sin/cos، نرمال تحلیلی و UV)، ۱۶۶۴۱ رأس و ۳۲۷۶۸ مثلث؛ ۱۲ نمونه پس از ۲ گرم‌کردن؛ رندر software 160×160 با point light:

| cellSize | vertices | triangles | median تولید | MSE بایت encode | max delta |
|---|---|---|---|---|---|
| 0.025 | 7695 | 15046 | 19.415 ms | 94.163 | 232/255 |
| 0.050 | 2204 | 4227 | 1.560 ms | 300.739 | 232/255 |
| 0.100 | 605 | 1115 | 0.930 ms | 584.081 | 232/255 |

کاهش واقعی است، اما خطای تصویری با سلول درشت به‌شدت رشد می‌کند؛ max delta ۲۳۲/۲۵۵ یعنی این decimation بدون کنترل خطای تصویری برای نمای نزدیک قابل استفاده نیست. زمان‌ها فقط CPU میزبان‌اند؛ max های پرت (≈۱۷ ms) نویز زمان‌بندی اجرا هستند و سقف FPS یا GPU را نشان نمی‌دهند. تصویری ذخیره نشده؛ مقایسه کمّی است.

## باقی‌مانده

QEM/edge-collapse، چند سطح LOD با انتخاب فاصله‌محور، معیار خطای bounded، یکپارچه‌سازی runtime/asset pipeline، آزمون چشمی/بازی و platformهای دیگر باز است. از پنج بهینه‌سازی مصوب، Frustum و Job System فقط مسیر اختیاری دارند، LOD (تخت + clustering) بدون integration است، BC1 فقط encoder CPU است و adaptive فقط capture نرم‌افزاری است؛ پس از تکمیل، مراحل image pipeline، character، hair، mesh و battleground طبق ترتیب مصوب ادامه دارند.

پشتیبان `CMakeLists.txt` در `backup/` پیش از تغییر ثبت شده است. هیچ stage، commit، push یا تغییر شاخه انجام نشده است.
