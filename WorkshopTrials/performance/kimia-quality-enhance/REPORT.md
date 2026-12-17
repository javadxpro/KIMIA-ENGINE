# بهینه‌سازی منابع — فناوری اول: افزایندهٔ کیفیت

اولین فناوری از سه‌گانهٔ کیمیا به ترتیب خود کاربر (**افزایندهٔ کیفیت ← تولید فریم ← نرم‌کنندهٔ لبه**).

## این فناوری چیست

افزایندهٔ کیفیت = **تیزسازی سازگار با کنتراست (contrast-adaptive sharpening)** روی تصویر/فریم آماده، بدون تغییر اندازه. الگوریتم از خانوادهٔ **AMD FidelityFX CAS** (MIT، نسخهٔ مرجع در `.local/performance-quality-enhance/FidelityFX-CAS-master/`) الهام گرفته و به‌عنوان مرجع راستی‌آزمایی استفاده شده؛ اما پیاده‌سازی موتور spec مستقل خودش را دارد (هدر `QualityEnhance.h` متن قطعی را می‌نویسد). ویژگی کلیدی CAS: تیزسازی فقط در نواحی با کنتراست ملایم اعمال می‌شود (در نواحی پرکنتراست مهار می‌شود) و min/max همسایگی overshoot را در محدودهٔ محلی نگه می‌دارد — یعنی halo و ringing کمتر از unsharp ساده.

## قرارداد API (opt-in و افزودنی، مانند بقیهٔ مراحل)

- `enhanceQuality(input, options, maxOutputBytes, out, error)` در `Engine/Graphics/include/kimia/QualityEnhance.h` — تابع محض؛ **به asset pipeline و renderer وصل نیست**؛ بدون GPU، بدون thread، هیچ حالت سراسری ندارد.
- ورودی u8 با ۳ (RGB) یا ۴ (RGBA) کانال، ابعاد 1..8192؛ آلفا دست‌نخورده کپی می‌شود؛ خروجی با round-to-nearest (نیم به بالا).
- `sharpness` از 0 تا 1 (پیش‌فرض 0.5) با همان معنای چرخانندهٔ FidelityFX CAS؛ خارج از محدوده خطا می‌دهد (بی‌صدا clamp نمی‌کند). منحنی peak = ‏-1/(8-3s) که مستقیماً به `CasSetup` واقعی AMD لنگر انداخته شده.
- تراکنشی: در خطا `out` تغییر نمی‌کند؛ aliasing (out == input) مجاز است؛ بودجهٔ `maxOutputBytes` مانند resizeImage رعایت می‌شود.
- ریاضیات داخلی f64 در فضای بایت ذخیره‌شده (همان فضایی که CAS برایش طراحی شده)؛ لبه‌ها clamp-to-edge؛ پنجرهٔ mx=0 (سیاهِ مطلق) به‌جای تقسیم بر صفر صریحاً amp=0 می‌گیرد (حد فرمول).

## راستی‌آزمایی (همه سبز)

- **crosscheck دوطرفه: 42/42 = MATCH** — مرجع مستقل پایتون (`Tools/quality_enhance_crosscheck.py`، پیاده‌سازی دوباره از متن spec با ترتیب عملگرهای متفاوت) در برابر موتور C++، **۱۴۸٬۶۵۹ بایت مقایسه شد، صفر اختلاف (بدترین delta = 0)**. موارد: تخت (سطوح مختلف/سیاه/سفید)، لبهٔ عمودی/افقی با ابعاد فرد، ramp، نویز قطعی، الگوی شبه‌عکس، checker، تک‌پیکسل/تک‌ردیف، و **دو تصویر واقعی تست (2x3.png و crate_skin.png)** — هر کدام در سه sharpness ‏(0، 0.5، 1).
- **لنگر فرمول با کد واقعی AMD:** ثابت peak از `CasSetup` واقعی FidelityFX (با `#define A_CPU` همان هدر رسمی) در پنج sharpness مقایسه شد: بدترین اختلاف **5.7e-09** (فقط بازنمایی f32 در برابر f64).
- تست‌های واحد **5/5** (هویت نواحی تخت، قطعیت/خلوص/aliasing، عبور آلفا، ورودی‌های نامعتبر/بودجه، رفتار چرخانندهٔ sharpness)؛ **کل suite موتور 1250/1250**.
- **ASan/UBSan:** تست‌ها 5/5 پاک + crosscheck کامل زیر sanitizer پاک (MATCH 42/42).

## Benchmark (دو اجرا، بیست تکرار، همین ماشین)

| اندازه | اجرا ۱ | اجرا ۲ |
|---|---|---|
| 512×512 RGB | 79.2 ms | 78.4 ms |
| 512×512 RGBA | 78.1 ms | 73.7 ms |
| 1280×720 RGB | 274.5 ms | 281.8 ms |
| 1280×720 RGBA | 281.6 ms | 278.4 ms |
| 1920×1080 RGB | 629.2 ms | 621.1 ms |
| 1920×1080 RGBA | 648.3 ms | 631.2 ms |

(پردازش تک‌رشته، ~3.3 مگاپیکسل/ثانیه؛ پیکرهٔ تست شامل لبه‌ها و نویز است تا مسیر محاسباتی واقعی فیلتر اجرا شود، نه میان‌بر نواحی تخت.)

## محدودیت‌ها (صادقانه)

1. **سرعت:** حدود 0.63 ثانیه برای 1080p در یک هسته — برای استفادهٔ real-time به SIMD/چندریته‌شدن نیاز است (آینده؛ این نسخه عمداً تک‌رشته و بدون وابستگی است). به‌عنوان فیلتر آفلاین/کیفیت capture قابل استفاده است.
2. **فقط تیزسازی:** «افزایندهٔ کیفیت» در این مرحله یعنی همین فیلتر؛ نه حذف نویز، نه بزرگ‌نمایی (upscaler).
3. **انحراف‌های مستند نسبت به CAS اصلی:** ریاضیات دقیق f64 به‌جای تقریب‌های سریع GPU (`APrxLoRcp` و …)؛ پردازش روی بایت‌های u8 ذخیره‌شده (فضای perceptual، همان‌طور که CAS توصیه می‌کند)؛ گوشه‌های 3×3 در این variant استفاده نمی‌شوند (همان رفتار پیش‌فرض FidelityFX)؛ نگه‌دار mx=0 یک تصمیم صریح CPU است (مرجع GPU در آن حالت رفتار تعریف‌نشده دارد).
4. **سبک وزن‌دهی سبز:** مانند variant پیش‌فرض FidelityFX، وزن مشترک از کانال سبز می‌آید و برای هر سه کانال به کار می‌رود (نه وزن مستقل per-channel).

## فایل‌ها و بازتولید

- ماژول: `Engine/Graphics/include/kimia/QualityEnhance.h` + `src/QualityEnhance.cpp` (در `kimia_assets`، بدون دست‌زدن به AssetPipeline.cpp)؛ تست‌ها: `Tests/src/QualityEnhanceTests.cpp`.
- مرجع مستقل + تولید موارد: `Tools/quality_enhance_crosscheck.py` (پایتون، Pillow برای decode تصاویر واقعی).
- crosscheck: `crosscheck_quality.cpp` + `cas_anchor.cpp` (هدرهای واقعی FidelityFX) در همین پوشه؛ benchmark: `benchmark.cpp`؛ خروجی‌ها در `.local/performance-quality-enhance/`.
- بازتولید: `python3 Tools/quality_enhance_crosscheck.py gen --out-dir …` سپس اجرای `crosscheck_quality`؛ همه‌چیز قطعی است.

## گام بعدی در صف

**تولید فریم** (فناوری دوم)، سپس **نرم‌کنندهٔ لبه**.

---

## پیوست — اتصال به موتور (به‌درخواست کاربر)

این قابلیت دیگر فقط opt-in نیست؛ در کد موتور سیم‌کشی شد:

- **TextureUpscale + QualityEnhance (CAS)** → گزینه‌های `minDimension`/`upscaleFilter`/`sharpen`
  در `TextureCookOptions` (مسیر cookTexture در pipeline دارایی‌ها).
- **EdgeSmooth** → گزینه‌های `edgeSmoothStrength`/`edgeSmoothThreshold` در
  `SoftwareQualityRequest` (پاس post در `renderSoftwareWithQuality`).
- **FrameGeneration** → کلاس `FrameInterpolator` در `Engine/Renderer/include/kimia/FrameInterpolation.h`
  (جریان capture/presentation).

تست‌های اتصال: `software_quality_edge_smooth_post_pass_matches_module` (برابری بایتی با
فراخوانی مستقیم ماژول)، `texcook_min_dimension_upscales_base_level`،
`texcook_sharpen_option_changes_edges_only`، `finterp_motion_matches_generate_frame_byte_exact`.
suite پس از اتصال: 1277/1277.
