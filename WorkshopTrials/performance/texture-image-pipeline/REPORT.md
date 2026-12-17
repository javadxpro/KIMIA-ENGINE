# بهینه‌سازی منابع — گام آزمایشی image pipeline (آماده‌سازی تصویر بافت)

## وضعیت واقعی

`ImagePipeline` اضافه شد: **خط لولهٔ CPU آماده‌سازی تصویر بافت، opt-in و مستقل** — پرکردن شکاف میان
یک `Image` خام و encoderهای بافت/آپلود GPU. بدون اتصال به asset pipeline یا renderer؛ هیچ GPU در کار
نیست. سه بخش دارد:

1. **`resizeImage`** — resize واقعی (کتابخانهٔ `ImageResize` موجود فقط بزرگ‌نمایی bilinear داشت):
   - `BoxExact`: میانگین box نسبت دقیق روی footprint ‏`[x*w/dw,(x+1)*w/dw)` (همان قاعدهٔ زنجیره‌های
     ETC2/BC7 — بدون ریزش هیچ texel)؛ فقط کوچک‌کردن/هم‌اندازه.
   - `Triangle`: فیلتر tent روی مراکز پیکسل (بزرگ‌نمایی = bilinear و **بایت‌به‌بایت یکسان با
     `enlargeImageBilinear`**؛ کوچک‌کردن = هستهٔ tent با شعاع sw/dw و نرمال‌سازی وزن‌ها).
2. **`buildMipChain`** — زنجیرهٔ mip مرجع تا ۱×۱ با کنترل‌های اصولی:
   - `ImageColorSpace::Srgb`: میانگین‌گیری رنگ در فضای خطی (تبدیل sRGB↔خطی با فرمول قطعی
     IEC 61966-2-1)؛ حالت `Linear` (پیش‌فرض) همان box بایتی است و **با زنجیره‌های داخلی encoderها
     بایت‌به‌بایت سازگار است** (پین تست).
   - `premultiplyAlpha`: فیلتر رنگ premultiplied و سپس unpremultiply (حذف halo لبه‌های نیمه‌شفاف).
   - `NormalMap`: decode برداری (‎v/127.5−1‎)، میانگین، renormalize و بازسازی اختیاری Z؛ ردِ صریح
     ترکیب با Srgb/premultiply (نرمال‌ها دادهٔ خطی برداری‌اند).
3. **`encodeTextureLevels`** — پل به encoderها: زنجیرهٔ آماده‌شده (از هر منبعی) را **سطح‌به‌سطح با
   encoder تک‌سطحی همان فرمت** رمز می‌کند و به یک `UploadPlan` می‌چسباند — یعنی یک فیلتر mip یکسان
   برای همهٔ فرمت‌ها (کار باقی‌مانده‌ای که در گزارش GPU upload اعلام شده بود). transactional؛
   کیفیت گزارش‌شده = سطح صفر (همان قرارداد TextureUpload).

افزوده‌ها: `Engine/Graphics/include/kimia/ImagePipeline.h` + `src/ImagePipeline.cpp` +
`Tests/src/ImagePipelineTests.cpp`؛ benchmark در همین پوشه (`benchmark.cpp`)؛ backup در
`backup/CMakeLists-before-image-pipeline.txt`. توابع `srgbByteToLinear`/`linearToSrgbByte` هم
export شدند تا crosscheck مستقیم با مرجع ممکن باشد.

## Crosscheck با stb_image_resize2 (nothings/stb)

ابزار `crosscheck/` در `.local/performance-image-pipeline/` (خروجی `resize-report.txt`) —
**CROSSCHECK-MATCH**:

- **منحنی sRGB:** بیشینهٔ انحراف بایتی `linearToSrgbByte` در برابر `stbir__linear_to_srgb_uchar`
  (۱۰۲۴ نمونه) = **۱ بایت**؛ بیشینهٔ انحراف مقدار خطی `srgbByteToLinear` در برابر جدول
  `stbir__srgb_uchar_to_linear_float` (۲۵۶ مقدار) = **‎0.000001‎** — یک فرمول واحد، هم‌ارز با مرجع.
- **Triangle (sRGB):** MSE برابر stbir با همان هسته (‎TRIANGLE + UINT8_SRGB‎): گرادیان 256→64
  = 0.125؛ 256→100 = 0.009؛ checker →37 = 0.024؛ نویز →33 = 1.25؛ بزرگ‌نمایی 256→400 = 0.009 —
  هم‌ارزی کیفی (نه بایت‌به‌بایت؛ گردکردن‌ها متفاوت‌اند).
- **Box (خطی):** در نسبت صحیح (جایی که تعریف BOX است با trapezoid stbir یکی می‌شود) MSE =
  **0.0000** روی گرادیان *و* نویز. در نسبت غیرصحیح، BOX در stbir عملاً «ذوزنقه با ramp ‏۱پیکسلی»
  است (در کامنت خودشان) و فقط در نسبت صحیح با box واقعی یکی است — انحراف نویز 33→128 (MSE≈113)
  *اطلاعاتی* گزارش شد نه خطا؛ box خودمان مرجع قطعی‌اش سازگاری بایتی با زنجیره‌های ETC2/BC7 است (پین
  تست‌ها).
- نکتهٔ صادقانه: stb_image_resize2 در upstream اخیراً به پوشهٔ `deprecated/` منتقل شده؛ همچنان
  مرجع مستقل گسترده‌ای است و برای crosscheck استفاده شد.

## آزمون‌ها

- **`imagepipe_` — ۱۴/۱۴ سبز**:
  - **پین اصلی یکپارچگی:** خروجی `buildMipChain` پیش‌فرض + `encodeTextureLevels` برای ETC2 و BC7
    **بایت‌به‌بایت** با زنجیره‌های داخلی `encodeEtc2RgbMipChain`/`encodeBc7RgbMipChain` یکسان است.
  - anchorهای sRGB: ‏`linearToSrgbByte(0.5)=188`‎ (‎0.735357×255=187.52‎)، ‏`srgbByteToLinear(128)=0.21586`‎،
    roundtrip ±1.
  - میانگین خطی نور: ۵۰٪ سیاه/سفید → sRGB مسیر = 188 در برابر box بایتی = 128.
  - alpha premultiplied: سفید مات کنار مشکی شفاف → رنگ 255 حفظ می‌شود (box مستقیم = 128 خاکستری).
  - نقشهٔ نرمال: (‎+X, +Z‎) → renormalize (218,128,218)؛ بازسازی Z → (192,128,238)؛ ردِ گزینه‌های
    نامربوط.
  - resize: box نسبت دقیق (ربع‌ها + shrink فردی 5→2 بدون ریزش texel)؛ **Triangle بزرگ‌نمایی بایت‌به‌بایت
    = `enlargeImageBilinear`**؛ ثبات تصویر ثابت و identity؛ ردِ BoxExact بزرگ‌کننده/بودجه؛ aliasing
    درجا؛ چیدمان زنجیره (سطوح/ابعاد) و transactional بودن.
  - پل: چیدمان offset/size، برابری کیفیت با encode مستقیم سطح صفر، مسیر RGBA8 خام، ردِ Etc2Rgba/
    ‏Bc1+alpha/ورودی شفاف بدون needsAlpha؛ budget و quality gate (transactional).
  - determinism بایت‌به‌بایت زنجیره‌ها و payload.
- **suite کامل: ۱۲۲۸/۱۲۲۸ سبز** (`.local/imagejob-regression/suite-imagepipe.log`؛ از ریشهٔ repo).
- **ASan+UBSan:** باینری جدا روی ImagePipeline + TextureUpload + هر چهار encoder + ImageResize +
  تست‌ها — **۱۴/۱۴ پاک، بدون هشدار** (کامپایل `-Wall -Wextra -Werror`).

## Benchmark (دو اجرا؛ `benchmark.cpp` — ۵۱۲×۵۱۲ چهارربع)

| مورد | اجرا ۱ | اجرا ۲ | خروجی |
|---|---|---|---|
| زنجیرهٔ box (legacy) | 19.34 ms | 19.26 ms | 10 سطح، 1,048,575 بایت |
| زنجیرهٔ sRGB (نور خطی) | 181.05 ms | 163.13 ms | 10 سطح، 1,048,575 بایت |
| زنجیرهٔ premultiplied (RGBA) | 21.10 ms | 37.06 ms | 10 سطح، 1,398,100 بایت |
| زنجیرهٔ نقشهٔ نرمال + بازسازی Z | 39.17 ms | 23.08 ms | 10 سطح، 1,048,575 بایت |
| box 1024→256 | 18.72 ms | 2.66 ms | 256×256 |
| triangle 512→37 sRGB | 399.63 ms | 393.22 ms | 37×37 |
| triangle 512→1024 (بزرگ‌نمایی) | 258.37 ms | 224.81 ms | 1024×1024 |
| پل: زنجیرهٔ ETC2 | 4662 ms | 4659 ms | 174,776 بایت، MSE 0.663 |
| پل: زنجیرهٔ BC1 | 40.6 ms | 40.4 ms | 174,776 بایت، MSE 2.826 |
| پل: concat RGBA8 | 0.35 ms | 0.28 ms | 1,048,575 بایت |
| پل: زنجیرهٔ BC7 (alpha) | 42,446 ms | 42,255 ms | 349,552 بایت، MSE 0.171 |

- زنجیره‌ها و پل‌ها در هر دو اجرا **آمار کیفیت/بایت یکسان** دارند (determinism)؛ فقط زمان‌های مسیرهای
  کوتاه نوسان دارند (box ‏18.7 در برابر 2.7 ms، نرمال 39 در برابر 23 ms) — هر دو عدد گزارش شد.
- هزینهٔ واقعی در پل، encoder است نه خط لوله (ETC2 ≈4.7s، BC7 ≈42s برای کل زنجیرهٔ ۱۰سطحی)؛
  آماده‌سازی تصویر (زنجیره/resize) در مقیاس میلی‌ثانیه است. sRGB حدود ۸-۹× box بایتی هزینه دارد.

## محدودیت‌های صادقانه

- **بدون GPU واقعی؛** همهٔ زمان‌ها/کیفیت‌ها CPU است. crosscheck با یک پیاده‌سازی مستقل (stb) است،
  نه استاندارد رسمی resize (چنین استانداردی وجود ندارد)؛ سازگاری کیفی/فرمولی اثبات شده، نه بایتی با
  stb (به‌جز مسیرهای پین‌شده با encoderهای خودمان).
- فیلترهای ما عمدتاً box/triangle‌اند — Mitchell/Lanczos/FSR و … پیاده‌سازی نشده‌اند.
- alpha در مسیر sRGB بدون premultiply، مستقیم (نه در فضای خطیِ رنگ) میانگین می‌گیرد؛ ترکیب
  ‏Srgb+premultiplied پشتیبانی می‌شود اما در benchmark جداگانه زمان‌گیری نشده.
- بازسازی Z نرمال‌ها فقط نیم‌کرهٔ مثبت است؛ precision مسیر u8 محدودیت ذاتی دارد (پین‌ها همین را
  نشان می‌دهند).
- `encodeTextureLevels` ترتیب سطوح را تحمیل نمی‌کند (هر اندازه‌ای می‌پذیرد)؛ اعتبارسنجی «زنجیرهٔ
  درست mip» با caller است.

## منابع و کار باقی‌مانده

- stb (stb_image_resize2.h) از `github.com/nothings/stb` در `.local/performance-image-pipeline/`
  (خارج از git)؛ خروجی crosscheck در `crosscheck/resize-report.txt`.
- **قدم بعدی: integration در asset pipeline** — اتصال ImagePipeline + TextureUpload به مسیر asset
  (که قبلاً فقط به‌صورت طراحی اعلام شده). پس از آن، طبق برنامهٔ کاربر، سه تکنولوژی کیمیا به ترتیب
  **افزاینده کیفیت ← تولید فریم ← نرم‌کننده لبه** (فقط پس از پایان بهینه‌سازی).
