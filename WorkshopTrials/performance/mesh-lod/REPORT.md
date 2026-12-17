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

## افزونهٔ بعدی — مجموعهٔ چندسطحی با bound خطای اندازه‌گیری‌شده

دو شکاف نام‌برده در بخش قبل برطرف شدند (پشتیبان‌های `-before-multilevel` در `backup/`):

- **`generateMeshLodSet`**: مجموعهٔ LOD چندسطحی از یک مش source. سطح ۰ کپی دقیق source با bound صفر است؛ سطح‌های بعدی با `baseCellSize × factor^k` و **مستقل از source اصلی** decimate می‌شوند (هرگز از سطح درشت‌تر)، پس خطای انباشته بین سطح‌ها وجود ندارد. سطح‌های بدون ساده‌سازی رد می‌شوند؛ اگر هیچ سطحی ساده نشود `NotApplicable` با خروجی دست‌نخورده. برای factor صحیح (پیش‌فرض ۲) کاهش ترتیبیِ مثلث‌ها قابل‌اثبات است (binهای درشت اجتماع binهای ریزند).
- **bound خطای قابل‌اثبات**: `generateVertexClusterLod` حالا `MeshLodStats` اختیاری برمی‌گرداند — حداکثر فاصلهٔ واقعی هر رأس source تا centroid خوشه («انحراف»). این مقدار bound جابه‌جایی سطح برای مثلث‌های باقی‌مانده است (مثلث‌های حذف‌شده حفره می‌سازند) و در حساب دقیق هرگز از `cellSize × √3` تجاوز نمی‌کند. در benchmark، انحراف واقعی حدود ۰٫۵۸× حد نظری بود.
- **انتخاب سطح**: `selectMeshLodByErrorTolerance` و `selectMeshLodByDistance` (مجاز = `errorSlope × distance`) درشت‌ترین سطحِ داخل بودجهٔ خطا را برمی‌گزینند؛ بدون دانش camera/projection و fail-safe به سطح ۰ برای ورودی نامعتبر. این‌ها heuristic کیفیت‌اند نه تضمین تصویری؛ bounds نامتونی را هم با جست‌وجوی همهٔ سطح‌ها مدیریت می‌کنند.

### آزمون‌ها

- `mesh_lod_`: **۱۵/۱۵** (۹ قبلی بدون تغییر + ۶ جدید: ساخت مجموعه و برابری سطح ۰ با source و bound ≤ cellSize·√3، انحراف دقیق ۰٫۰۰۵ برای نمونهٔ quad، رد گزینه‌های نامعتبر به‌صورت transactional، انتخاب با tolerance شامل bounds نامتونی، انتخاب با distance و ورودی‌های نامعتبر، و برابری pixel-perfect رندر ambient سطح درشت با source وقتی صفحه کل قاب را می‌پوشاند). ASan/UBSan/leak: **۱۵/۱۵**؛ suite کامل: **۱۱۴۵/۱۱۴۵** با ۹ SKIP.

### Benchmark مجموعهٔ چندسطحی (terrain 129×129، factor 2)

| سطح | cellSize | bound اندازه‌گیری‌شده | vertices | triangles |
|---|---|---|---|---|
| 0 | — | 0 | 16641 | 32768 |
| 1 | 0.025 | 0.0146 | 7695 | 15046 |
| 2 | 0.050 | 0.0404 | 2204 | 4227 |
| 3 | 0.100 | 0.0778 | 605 | 1115 |

تولید کل مجموعه: median **30.120 ms** (هر سطح مستقل از source). نمونهٔ انتخاب با slope ۰٫۰۱: فاصلهٔ ۲→سطح ۱، ۵→سطح ۲، ۱۰ و ۲۵→سطح ۳. boundها همگی زیر `cellSize·√3` (مثلاً ۰٫۰۷۷۸ < ۰٫۱۷۳۲) و همگی نمونه‌های مصنوعی‌اند؛ کالیبراسیون با محتوای واقعی و انتخاب مبتنی بر projection واقعی باقی است.

## کش انتخاب سطح (MeshLodCache) و integration در capture نرم‌افزاری

پشتیبان‌های `-before-lod-integration` در `backup/`. دو افزودهٔ مرتبط:

- **`MeshLodCache`** (`Engine/Graphics/include/kimia/MeshLod.h`): کش lazy مجموعهٔ LOD per-mesh — هر مش source در اولین `select` با `generateMeshLodSet` (cell پایه ۰٫۰۸، factor ۲، حداکثر ۳ سطح اضافی) ساخته می‌شود و انتخاب، درشت‌ترین سطحِ `positionErrorBound ≤ errorSlope × distance` است (مشابه `selectMeshLodByDistance`). سطح ۰ همیشه خود source (بدون کپی). fail-safe: گزینه‌های نامعتبر، فاصلهٔ non-positive یا شکست قبلیِ ساخت → source با `usedLevel=false` و بدون retry (شکست در `failedMeshes` می‌ماند). خروجی‌ها شامل `MeshLodCacheStats` (setsBuilt/failedMeshes/selectionCalls/levelSelections/selectedTriangles/sourceTriangles) است. کش نامحدود و **thread-safe نیست**؛ فقط فاصله را می‌بیند (بدون size/projection/smoothing) و برای نمای نزدیک سطح ۰ را انتخاب می‌کند.
- **integration در `Examples/WorldEditorApp.cpp`**: متغیر `KIMIA_SOFTWARE_LOD=off|distance` (پیش‌فرض `off`)؛ فعال فقط روی مسیر capture نرم‌افزاری با `renderSoftwareWithQuality` — مسیر GL هرگز LOD نمی‌گیرد و پیام «requested but inactive on GL capture» با برچسب ترکیبی صادقانه چاپ می‌شود. در هر فریم capture، مدل هر جسم از translation مدل تا `scene.cameraPosition` فاصله می‌گیرد و `object.mesh` با خروجی cache عوض می‌شود (خود scene اصلی دست نمی‌خورد). ساختار state با پسوند `(lod=distance)` گزارش می‌شود.

### آزمون‌ها

- `mesh_lod_`: **۱۸/۱۸** (۱۵ قبلی + ۳ جدید cache: انتخاب پیش‌فرض/فاصله‌محور، fail-safe بدون retry و شمارش stats). ASan/UBSan/leak: **۱۸/۱۸**. suite کامل: **۱۱۵۲/۱۱۵۲** با ۹ SKIP.
- smoke ترکیبی (`KIMIA_SOFTWARE_AA=auto` + `KIMIA_SOFTWARE_CULLING=side` + `KIMIA_SOFTWARE_LOD=distance`) در حالت fallback نرم‌افزاری: ساختار `software Native active (culling=side) (lod=distance)` و نوسان adaptive بین Native/SSAA با هر دو پسوند؛ HTTP 401 بدون auth و 200 با auth؛ JPEG معتبر ۱۶۰×۱۲۰.

### Benchmark integration (`cache-benchmark.cpp` — 24 نسخه از terrain 65×65، مجموع 196608 مثلث، 160×160، Native)

| حالت | median | max |
|---|---|---|
| LOD خاموش (run 1/2) | 248.595 / 251.552 ms | 265.308 / 278.813 ms |
| LOD روشن (run 1/2) | 21.234 / 17.192 ms | 37.362 / 33.267 ms |

کش در هر دو run: ۱ set ساخته‌شده، ۰ شکست، ۳۶۰ انتخاب؛ مجموع مثلث‌های انتخابی 242640 از 2949120 (میانگین ≈ 674 مثلث در هر انتخاب). قرارداد bound در همهٔ انتخاب‌ها برقرار (حداکثر تجاوز ≤ 0). تصویر LOD روشن عمداً با مرجع فرق دارد (6558/25600 پیکسل متفاوت، mean squared error کانال 193.456، max delta 216/255) — decimation درشت برای فاصلهٔ زیاد با slope ۰٫۰۱ انتظار تصویر یکسان نمی‌دهد؛ قرارداد کیفیت همان bound هندسی است نه برابری پیکسل. همهٔ نمونه‌ها مصنوعی‌اند و زمان‌ها فقط CPU میزبان sandbox است.

## باقی‌مانده

QEM/edge-collapse، معیار خطای bounded برای shading/نورپردازی (bound فعلی فقط جابه‌جایی هندسی است)، انتخاب سطح مبتنی بر projection واقعی و frustum، سیاست cache (اندازه/eviction) و thread-safety، آزمون چشمی/بازی و platformهای دیگر باز است. از پنج بهینه‌سازی مصوب، Frustum و Job System فقط مسیر اختیاری دارند، LOD (تخت + clustering + چندسطحی + cache) با `KIMIA_SOFTWARE_LOD=distance` در capture نرم‌افزاری integrate شده، BC1 از نظر CPU کامل (mip/DDS/alpha) ولی بدون upload GPU است و adaptive فقط capture نرم‌افزاری است؛ پس از تکمیل، مراحل image pipeline، character، hair، mesh و battleground طبق ترتیب مصوب ادامه دارند.

پشتیبان `CMakeLists.txt` در `backup/` پیش از تغییر ثبت شده است. هیچ stage، commit، push یا تغییر شاخه انجام نشده است.

---

## پیوست — اتصال انتخاب خودکار LOD (به‌درخواست کاربر)

شکافِ «انتخاب سطح» پر شد: کلاس `MeshLodSelector` در
`Engine/Renderer/include/kimia/MeshLodSelection.h` (تولید LOD همچنان همان
توابع قبلی است) و اتصال به جریان رندر از طریق `SoftwareQualityRequest`
(فیلدهای `lodSelector`/`lodChains` — بعد از culling، قبل از رندر):

- انتخاب بر اساس فاصلهٔ دوربین (ستون ترجمهٔ مدل) با قانون candidate دقیقِ هدر.
- **hysteresis** (پیش‌فرض 0.1): تغییر به سطح درشت‌تر فوری در آستانه؛ برگشت به
  سطح ریزتر فقط با افت به زیر `(1−h)×آستانه` — جلوگیری از popping.
- حالت hysteresis در selector می‌ماند (نه در فراخوانی render)؛ `reset` فراموشی.
- زنجیرهٔ نامعتبر → شکست کال با reason (transactional)؛ زنجیرهٔ ناموجود → حفظ مش.
- تست‌ها `lodsel_*` (4 تست): باندهای فاصله، hysteresis، **برابری بایتی خروجی
  render با صحنهٔ دستی pre-swap**، و اعتبارسنجی. suite: 1281/1281؛ ASan/UBSan پاک.

محدودیت‌ها: hysteresis با کلیدِ مش مشترک است (اشتراک یک mesh = اشتراک یک وضعیت؛
برای per-instance از `select` با کلید دلخواه استفاده کنید)؛ LOD به صورت خودکار
تولید نمی‌شود (زنجیره را caller می‌سازد)؛ انتخاب فقط در مسیر software quality
است (renderSoftware خام دست‌نخورده می‌ماند).
