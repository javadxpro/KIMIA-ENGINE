# بهینه‌سازی منابع — گام آزمایشی integration در asset pipeline (TextureCook)

## وضعیت واقعی

`TextureCook` اضافه شد: **مسیر opt-in پختِ بافت (cook) برای asset pipeline** — اتصال سه ماژول قبلی
(ImagePipeline + encoderهای بافت + TextureUpload) به یکدیگر. نکتهٔ مهم قرارداد کاری: **کاملاً
افزودنی است** — `AssetPipeline.cpp`/`AssetManager.cpp` و هیچ فایل renderer در این گام دست‌نخورده‌اند؛
هیچ‌کدام از ورودی‌های موجود (`loadImage`/`loadMeshAsset`/…) تغییر رفتار ندارند. caller فقط وقتی
cooked texture می‌خواهد صراحتاً از `cookTexture`/`cookTextureFile` استفاده می‌کند.

سه قابلیت:

1. **`cookTexture` / `cookTextureFile`** — تصویر → (اختیاراً cap اندازه با `maxDimension`) →
   زنجیرهٔ mip یکپارچهٔ ImagePipeline (sRGB نور خطی / alpha premultiplied / نقشهٔ نرمال با
   بازسازی Z — با `usage` هدایت می‌شود) → رمز سطح‌به‌سطح با encoder هر فرمت → یک `CookedTexture`
   (همان `UploadPlan` + تعداد کانال). **زنجیرهٔ fallback کیفیت‌محور و query قابلیت دقیقاً همان
   تعریف مشترک TextureUpload است** (`uploadFallbackChain`/`uploadFormatSupported` در همین گام
   export شدند تا یک تعریف واحد بین دو مسیر باقی بماند — رفتار `prepareTextureUpload` با تست‌های
   قبلی پین شده است).
2. **کانتینر KTC1** — `saveCookedTexture`/`loadCookedTexture`: قالب دودویی کوچک و قطعی
   (magic «KTC1»، همهٔ فیلدها little-endian صریح؛ header ‏۴۰بایتی + جدول سطوح + payload). **لودر
   سخت‌گیرانه است**: magic/نسخه/بازه‌ها/پیوستگی offsetها/اندازهٔ payload و **انطباق اندازهٔ هر سطح
   با چیدمان بلوکی فرمت** را اعتبارسنجی می‌کند و هر فایل خراب را با پیام خطا رد می‌کند (حدس‌زدن
   ممنوع). transactional.
3. **پین یکپارچگی** — با `generateMips=false` خروجی cook **بایت‌به‌بایت** با `prepareTextureUpload`
   یکسان است (فرمت انتخابی، payload و آمار کیفیت)؛ این یعنی دو مسیر یک تصمیم و یک رمزگذاری
   می‌دهند.

افزوده‌ها: `Engine/Assets/include/kimia/TextureCook.h` + `Engine/Assets/src/TextureCook.cpp` +
`Tests/src/TextureCookTests.cpp`؛ refactor کوچک و پین‌شده در TextureUpload (export دو تابع زنجیره/
پشتیبانی)؛ benchmark در همین پوشه؛ backup در `backup/CMakeLists-before-asset-cook.txt`.

## Crosscheck با vk.xml (رجیستری Vulkan)

ابزار `crosscheck/` در `.local/performance-asset-cook/` (خروجی `registry-report.txt`) —
**CROSSCHECK-MATCH (۲۰/۲۰)**: قواعد اندازهٔ کانتینر (هر فرمت فشرده = `ceil(w/4)*ceil(h/4)×blockSize`
با ۱۶ texel در هر بلوک) مستقیماً با `blockSize`/`texelsPerBlock` همان فرمت‌ها در **vk.xml** (از
KhronosGroup/Vulkan-Headers) سنجیده شد:

| فرمت ما | فرمت VK | blockSize | texelsPerBlock | نتیجه |
|---|---|---|---|---|
| Bc1Rgb | BC1_RGB_UNORM_BLOCK | 8 | 16 | MATCH |
| Bc7Rgba | BC7_UNORM_BLOCK | 16 | 16 | MATCH |
| Etc2Rgb | ETC2_R8G8B8_UNORM_BLOCK | 8 | 16 | MATCH |
| Etc2Rgba (فقط قاعدهٔ کانتینر؛ encoder ندارد) | ETC2_R8G8B8A8_UNORM_BLOCK | 16 | 16 | MATCH |
| AstcLdr4x4 | ASTC_4x4_UNORM_BLOCK | 16 | 16 | MATCH |

اندازهٔ همهٔ سطوحِ پخته‌شده با ابعاد فرد (20×14 — جایی که گردکردن ceil مهم است) با ریاضیات همین
مقادیر رجیستری یکی بود؛ save/load کانتینر برای هر فرمت (که خودش همان قاعده را اجرا می‌کند) موفق.

## آزمون‌ها

- **`texcook_` — ۱۱/۱۱ سبز**:
  - **پین یکپارچگی:** cook تک‌سطحی ≡ `prepareTextureUpload` (بایت‌به‌بایت + آمار) روی چهار پروفایل
    caps (Vulkan کامل/D3D11/BC1-only/بدون caps) × بدون و با alpha.
  - cook با mip = مرجع دستی (buildMipChain + encodeTextureLevels) بایت‌به‌بایت؛ زنجیرهٔ fallback و
    دلیل‌ها (unsupported by caps / quality gate)؛ pin کردن `preferred`؛ محتوای alpha روی دستگاه
    BC1-only → RGBA8.
  - usage نقشهٔ نرمال (با `srgb` پیش‌فرض — طبق مستندات نادیده گرفته می‌شود، نه خطا) بایت‌به‌بایت با
    مرجع دستی مسیر نرمال.
  - `maxDimension` (حفظ نسبت تصویر) و کلید generateMips؛ roundtrip کانتینر (همهٔ فیلدها و بایت‌ها)؛
    **ردِ ۷ فایل خراب** (magic/نسخه/فرمت/تعداد سطح/offset ناپیوسته/کوتاه/اضافه) + سالم‌ماندن فایل
    معتبر؛ ورودی فایلی (`2x3.png` با ابعاد واقعی 6×3 و ۳ کانال — با cap ‏= 3 به 3×2)؛ بودجه و
    quality gate (transactional)؛ اعتبارسنجی ورودی (alpha اعلام‌نشده، Etc2Rgba، BC1+alpha،
    premultiply بدون RGBA)؛ determinism بایت‌به‌بایت.
- **suite کامل: ۱۲۳۹/۱۲۳۹ سبز** (`.local/imagejob-regression/suite-texcook.log`؛ از ریشهٔ repo) —
  شامل سبزماندن همهٔ تست‌های قبلی پس از refactor TextureUpload.
- **ASan+UBSan:** باینری جدا (TextureCook + AssetPipeline + همهٔ encoderها + Mesh/Skeleton/Audio +
  ThirdParty) — **۱۱/۱۱ پاک، بدون هشدار**.

## Benchmark (دو اجرا؛ `benchmark.cpp` — ۵۱۲×۵۱۲)

| مورد | اجرا ۱ | اجرا ۲ | خروجی |
|---|---|---|---|
| cook+mips — Vulkan (→ASTC) | 11,532 ms | 10,990 ms | 349,552 بایت، 10 سطح، MSE 0.108 |
| cook+mips — GLES3 (→ETC2) | 5,362 ms | 5,304 ms | 174,776 بایت، 10 سطح، MSE 0.663 |
| cook+mips — بدون caps (→RGBA8) | 179.8 ms | 180.5 ms | 1,048,575 بایت، 10 سطح |
| cook تک‌سطحی — D3D11 (→BC7) | 33,730 ms | 32,829 ms | 262,144 بایت، MSE 0.096 |
| cook تک‌سطحی — BC1-only (→BC1) | 41.2 ms | 38.8 ms | 131,072 بایت، MSE 2.826 |
| cook+mips RGBA — Vulkan | 15,251 ms | 14,165 ms | 349,552 بایت، MSE 1.006 |
| cook+mips RGBA — BC1-only (→RGBA8) | 181.2 ms | 181.1 ms | 1,398,100 بایت |
| cook نقشهٔ نرمال+mips — Vulkan | 11,094 ms | 10,837 ms | 349,552 بایت |
| cook با maxDimension=256 | 3,056 ms | 2,933 ms | 87,408 بایت، 9 سطح، MSE 0.282 |
| save کانتینر | 0.56 ms | 22.48 ms | 349,552 بایت |
| load کانتینر | 0.11 ms | 0.30 ms | تأیید payload |

- آمار کیفیت/بایت در هر دو اجرا **یکسان** (determinism)؛ نوسان فقط در زمان‌های کوتاه (save ‏0.56 در
  برابر 22.48 ms — هر دو عدد گزارش شد).
- سهم «integration» (زنجیرهٔ mip یکپارچه + انتخاب فرمت + کانتینر) در برابر encode ناچیز است:
  cook مسیر RGBA8 با ۱۰ سطح mip فقط ~۱۸۰ms؛ cap ‏اندازه هزینه را متناسب کوچک می‌کند (11.5s → 3.0s).

## محدودیت‌های صادقانه

- **بدون GPU واقعی؛** همه‌چیز CPU است؛ کیفیت‌ها decode CPU. renderer هنوز وصل نشده (طبق قرارداد
  opt-in بودن — این گام فقط مسیر cook را می‌سازد، مصرف‌کننده‌اش بعداً).
- کانتینر KTC1 قالب داخلی ماست (نه KTX/DDS)؛ نسخه‌بندی ساده (فقط نسخهٔ ۱) و بدون فشرده‌سازی متادیتا/
  chunking. اگر روزی KTX2 لازم شد، مهاجرت از `CookedTexture` ساده است اما امروز انجام نشده.
- خطاهای encode (مثل AllocationFailure) به خطای cook تبدیل می‌شوند نه fallback — دلیل: منابع
  تمام‌شدنی نیست «پشتیبانی نداشتن دستگاه»؛ مصرف‌کننده باید بودجه را کم کند.
- همه‌چیز opt-in مانده؛ هیچ تست/کد موجودی تغییر رفتار نداده (suite کامل گواه)، اما «integration» به
  معنای وصل‌کردن فراخواننده‌های واقعی (AssetManager کش، Studio، …) هنوز انجام نشده — آن بخش از
  برنامه پس از فاز بهینه‌سازی است.

## منابع و کار باقی‌مانده

- vk.xml از Vulkan-Headers (همان نسخهٔ گام GPU upload) در `.local/performance-upload/`؛ خروجی
  crosscheck در `.local/performance-asset-cook/crosscheck/registry-report.txt`.
- **فاز بهینه‌سازی منابع با این گام کامل می‌شود** (BC1 ← ETC2 ← BC7 ← ASTC ← GPU upload ← image
  pipeline ← asset integration؛ همه opt-in با تست strict/sanitizer/crosscheck/benchmark دو اجرا/گزارش
  فارسی). طبق برنامهٔ اعلام‌شده، بعد از این فاز نوبت **سه تکنولوژی کیمیا به ترتیب خود کاربر:
  افزاینده کیفیت ← تولید فریم ← نرم‌کننده لبه** است.
