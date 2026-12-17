# گزارش شغل فرمت‌های کاراکتر/انیمیشن — مرحلهٔ فرمت‌های متنی

## انجام‌شده (وصل به موتور)

- **دو فرمت متنی جدید و افزوده** (بدون دست زدن به importer اصلی FBX، CLI اصلی یا فرمت‌های موجود طبق قید سند شغل):
  - **`.kchar`** — کاراکتر: skeleton (نام/والد/rest)، مش bind (position/normal/UV/indices)، وزن‌های skin (۱ تا ۴ influence)، materialها (albedo + ارجاع texture با سیاست مسیر)، ارجاع اختیاری مو (برای مرحلهٔ مو)، بخش‌های `x-` برای سازگاری آینده.
  - **`.kanim`** — انیمیشن داده‌محور با **دو پروفایل مجزا**: `kimia` (اسکلت‌های KIMIA) و `fbx` (اسکلت FBX موتور؛ واحدها/دست‌سانی/محور **اجباری** چون منابع FBX متفاوت‌اند). کلیدها = زمان (ثانیه) + شناسهٔ استخوان (نام) + موقعیت + چرخش quaternion (qx qy qz qw) + مقیاس؛ فضای local-vs-parent صریح؛ interpolation طبق `sampleTrack` موتور (lerp برای position/scale، slerp کوتاه‌ترین قوس برای چرخش)؛ `clipTime` برای loop/one-shot. رویدادهای زمان‌دار و نقشهٔ retarget فقط دادهٔ توصیفی — **هرگز کد اجرا نمی‌کنند**.
- **اتصال به موتور:** ماژول `Engine/Assets/{include/kimia/CharacterFormats.h,src/CharacterFormats.cpp}` در کتابخانهٔ `kimia_assets`؛ خروجی parser دقیقاً تایپ‌های موتور است (`Skeleton`، `BoneKey/BoneTrack/AnimationClip`، `samplePose`، `computeSkinMatrices`، `skinMesh`)؛ `bindKanimToSkeleton` (نام→ایندکس با گزارش match/unmatch) و پل معکوس `animateToKanim` (کلیپ موتور/اف‌بی‌ایکس → متن kanim). ورودی/خروجی فایل + parse/write متنی. **بدون تغییر importer/CLI/فرمت اصلی.**
- **سیاست نسخه/سازگاری:** نسخهٔ صریح (`kchar 1` / `kanim 1`)؛ نسخهٔ بالاتر = خطا؛ بخش‌های `x-` ناشناخته = رد می‌شوند (سازگاری رو به جلو)؛ کلمات کلیدی ناشناخته = خطا؛ نویسنده خروجی canonical می‌دهد.
- **hardening parser (سخت‌شده):** nonfinite رد می‌شود؛ محدودیت‌های صریح (فایل ۶۴MiB، خط ۴۰۹۶، استخوان ۱۰۲۴، مش ۶۴، رأس/مثلث ۲^۲۰، material ۲۵۶، track ۱۰۲۴، key ۲^۲۰، event ۱۰۲۴)؛ شمارش‌ها/ایندکس‌ها کنترل می‌شوند؛ کلیدهای زمانی باید اکیداً صعودی (تکراری/نامرتب = خطا)؛ والد استخوان باید قبل از فرزند (حلقه ممکن نیست)؛ سیاست مسیر ارجاع: بدون مسیر مطلق/`..`/backslash/دونقطه/کاراکتر کنترلی؛ نبود فایل وابسته با `requireTextureFiles` صریحاً خطا می‌دهد؛ **هرگز کد دلخواه اجرا نمی‌شود**؛ خرابی **transactional** (خروجی دست‌نخورده می‌ماند — در تست‌ها با sentinel ثابت شده).
- **round-trip عددی دقیق:** نویسنده `%.17g` می‌نویسد ⇒ parse(write(x)) برای هر f64 بیت‌به‌بیت؛ در تست‌ها با مقادیر دشوار (0.1+0.2، 1/3، 1e-300) اندازه‌گیری و اثبات شده. هیچ quantization/حذفی رخ نمی‌دهد. تنها نرمال‌سازی مستند: quaternion واحد (±1e-3 اجباری، سپس normalize) و جمع وزن skin باید دقیقاً ۱ باشد.
- **نمونه‌های committed:** `Tests/assets/sample_hero.kchar` (۳ استخوان، ۲ بخش: body با skin دو influence + visor سخت، ۲ material) + `Tests/assets/sample_walk.kanim` (چرخه walk پروفایل kimia با ۲ event) + `Tests/assets/sample_walk_fbx.kanim` (همان حرکت با نام‌های FBX + نقشهٔ retarget). مرجع مستقل: مقدار دست‌محاسبه t=0.25 ⇒ root y=0.05؛ y معکوس bind ستون فقرات = −1.

## تست‌ها (۱۱ تست جدید، suite کامل: 1293/1293)

round-trip بیت‌به‌بیت هر دو فرمت؛ lerp/slerp با مقادیر مرجع شناخته‌شده (میانهٔ ۹۰° ⇒ ۴۵°)؛ الزام axes در پروفایل fbx؛ retarget + گزارش unmatched؛ **اتصال واقعی به اسکلت FBX موتور** (`loadFBXSkinned` روی Tests/assets/skinned_materials.fbx + پل رفت/برگشت `animateToKanim`)؛ خط لولهٔ کامل kchar+kanim ⇒ `skinMesh` با مختصات مرجع دست‌محاسبه؛ جدول خراب (حدود ۲۵ ورودی مخرب: nonfinite، ترتیب/تعداد، جمع وزن، ایندکس، مسیر، بدون end، خط بلند، نسخه، والد، کلید تکراری…)؛ سیاست مسیر/فایل وابسته؛ قطعیت نویسنده.

## عدد کارایی (این sandbox، ۲ هسته، Release)

- parse+write چرخهٔ kchar (نمونه): **~199 µs/file**
- parse+write چرخهٔ kanim (نمونه): **~101 µs/file**
- **ASan+UBSan:** ۲۰۰٬۰۰۰ ورودی جهش‌یافته (mutation fuzz روی نمونه‌ها) — **بدون crash/گزارش sanitizer**؛ هارنس در `.local/fmt-asan` (خارج از git).

## صادقانه: انجام‌نشده/آزموده‌نشده

- tangent ذخیره نمی‌شود (`MeshData` موتور کانال tangent ندارد؛ برای آینده `x-` رزرو شد)؛ vertex color ندارد.
- SVG فقط سیاست است (برداری ۲بعدی، ممنوع به‌عنوان جایگزین مش/texture) — decoder موتور raster است؛ بارگذار SVG پیاده‌نشده.
- ارجاع مو parse/اعتبارسنجی می‌شود اما بارگذاری نمی‌شود (به مرحلهٔ مو موکول).
- metadata واحدها ذخیره می‌شود اما **تبدیل مقیاس هنگام bind انجام نمی‌شود** (مستند: داده باید با واحدهای هدف نوشته شود).
- تطبیق خودکار با اسکلت FBX = بر اساس نام + نقشهٔ retarget (آزموده‌شده با اسکلت واقعی importشده و نام‌های mixamorig) — تطبیق هوشمند آناتومیکی خارج از دامنه.
- interpolation فقط lerp/slerp موتور (splines/cubic در v1 نیست).
- اعداد build/تست اثبات کیفیت بصری/GPU/گوشی نیستند؛ رندر واقعی شخصیت متحرک روی GPU آزموده نشده.
