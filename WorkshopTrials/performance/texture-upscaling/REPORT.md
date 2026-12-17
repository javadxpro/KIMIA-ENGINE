# بهینه‌سازی منابع — texture upscaling (بالا بردن پیکسل‌ها)

بر اساس تصحیح کاربر: منظور از «افزایندهٔ کیفیت» **بالا بردن پیکسل‌ها** بوده، پس این مرحله **texture upscaling** است (تیزسازی CAS مرحلهٔ قبل به‌عنوان ابزار مکمل می‌ماند؛ ترکیب upscale ← sharpen مسیر طبیعی است). صف جاری: **texture upscaling (کامل شد) ← تولید فریم ← نرم‌کنندهٔ لبه**.

## این فناوری چیست

بزرگ‌نمایی تصویر/تکسچر 8-bit با کرنل‌های واقعی درون‌یابی (نه فقط bilinear): چهار فیلتر `Nearest`، `Bilinear`، `CatmullRom` (پیش‌فرض، کیفیت بالا)، `Lanczos3` (تیزترین، کمی ringing) — جداپذیر در دو پاس افقی/عمودی، با پشتیبانی فضای رنگ (Linear/Srgb مطابق قراردادهای pipeline میپ) و ضرب آلفای پیش‌توفیق (premultiplied alpha) برای جلوگیری از پدیداری halo در لبه‌های آلفا.

## قرارداد API (opt-in و افزودنی)

- `upscaleTexture(input, width, height, options, maxOutputBytes, out, error)` در `Engine/Graphics/include/kimia/TextureUpscale.h` — تابع محض؛ **به asset pipeline و renderer وصل نیست**؛ بدون GPU و thread.
- فقط بزرگ‌نمایی: مقصد ≥ مبدأ؛ کوچک‌کردن رد می‌شود (`resizeImage`/`buildMipChain` مسئول آن‌اند). ابعاد 1..8192، ورودی RGB/RGBA، بودجهٔ خروجی مانند بقیهٔ APIها، aliasing مجاز، خروجی در خطا تغییر نمی‌کند.
- نگاشت پیکسل‌ها: `u = (x+0.5)*src/dst - 0.5` با clamp به لبه (همان فرمول `enlargeImageBilinear`)؛ وزن‌های کرنل نرمال می‌شوند؛ تبدیل‌های رنگ/آلفا دقیقاً با قراردادهای `ImagePipeline` (واحدهای 0..255، `srgbByteToLinear`/`linearToSrgbByte`، `clampToByte`).
- هم‌اندازه = **هویت دقیق برای همهٔ فیلترها** (کرنل‌ها در 0 برابر 1 و در اعداد صحیح دیگر برابر 0‌اند).

## راستی‌آزمایی (همه سبز)

- **crosscheck دوطرفه: 88/88 = MATCH** — مرجع مستقل پایتون (`Tools/texture_upscale_crosscheck.py`، بازنویسی مستقل از متن spec با همان ترتیب عملگرها) در برابر موتور C++: **۲۰۱٬۱۶۸ بایت مقایسه شد، صفر اختلاف (بدترین delta = 0)**. ماتریس موارد: ۴ فیلتر × حالت‌های Linear/Srgb × بدون/با premultiply × تصاویر مصنوعی (تخت، لبه، ramp، نویز، شبه‌عکس، تک‌پیکسل) و **تصاویر واقعی تست (2x3.png و crate_skin.png)**.
- **لنگر درون‌مخزنی:** مسیر `Bilinear + Linear + بدون premultiply` با `enlargeImageBilinear` موجود **بایت‌به‌بایت یکسان** است (تست `tupscale_bilinear_anchor` آن را میخ‌کوب می‌کند).
- تست‌های واحد **6/6** (هویت هم‌اندازه در همهٔ ترکیب‌ها، بلوک‌های Nearest، لنگر bilinear، آلفا/premultiply، تفاوت کرنل‌ها و Srgb/Linear، ورودی‌های نامعتبر/بودجه/aliasing)؛ **کل suite موتور 1256/1256**.
- **ASan/UBSan:** 6/6 پاک (کد ماژول و تست‌ها زیر sanitizer).

## Benchmark (دو اجرا، ده تکرار، RGB، همین ماشین)

| فیلتر | 256→512 | 512→2048 | 1280→2560 |
|---|---|---|---|
| bilinear | 87.3 / 85.4 ms | 1192 / 1172 ms | 2417 / 2286 ms |
| catmull | 113.0 / 108.6 ms | 1478 / 1454 ms | 3003 / 2872 ms |
| lanczos3 | 421.7 / 373.9 ms | 5408 / 5227 ms | 9680 / 9789 ms |

(تک‌رشته؛ پیکرهٔ تست شامل لبه/نویز است تا مسیر کرنل‌ها واقعی اجرا شود.)

## محدودیت‌ها (صادقانه)

1. **سرعت:** پیاده‌سازی مرجع تک‌رشته و راست است، نه بهینه؛ 512→2048 با Catmull حدود 1.5 ثانیه طول می‌کشد. برای استفادهٔ سنگین به SIMD/چندریته‌شدن نیاز است (آینده).
2. **میان‌گیر f64 جداپذیر:** تا 512 MiB (سقف داخلی) — برای ابعاد خیلی بزرگ رد می‌شود؛ خروجی‌های تا حدود 8K پوشش داده می‌شوند.
3. **فقط بزرگ‌نمایی:** کوچک‌کردن با این کرنل‌ها antialiasing کافی ندارد و عمداً رد می‌شود.
4. **Lanczos3 با کنتراست‌های شدید ringing دارد** (طبیعت کرنل با لوب منفی)؛ CatmullRom پیش‌فرض تعادل است. این «upscaler عصبی/FSR» نیست — درون‌یابی کلاسیک است، نه بازسازی جزئیات ازدست‌رفته.
5. **تفاوت‌های f64 جزئی با `enlargeImageBilinear`** در حالت‌های نادر ممکن است (نرمال‌سازی وزن‌ها) — در همهٔ موارد آزمایش‌شده یکسان بود ولی تضمین ریاضی بایتی داده نمی‌شود؛ crosscheck با مرجع پایتون اما قطعی است.

## فایل‌ها و بازتولید

- ماژول: `Engine/Graphics/include/kimia/TextureUpscale.h` + `src/TextureUpscale.cpp` (در `kimia_assets`، AssetPipeline.cpp دست‌نخورده)؛ تست‌ها: `Tests/src/TextureUpscaleTests.cpp`.
- مرجع مستقل + تولید موارد: `Tools/texture_upscale_crosscheck.py`؛ crosscheck: `crosscheck_upscale.cpp`؛ benchmark: `benchmark.cpp` (همه در `WorkshopTrials/performance/texture-upscaling/`)؛ خروجی‌ها در `.local/performance-texture-upscale/`.
- بازتولید: `python3 Tools/texture_upscale_crosscheck.py gen --out-dir …` سپس اجرای `crosscheck_upscale`؛ قطعی.

## گام بعدی در صف

**تولید فریم**، سپس **نرم‌کنندهٔ لبه**.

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
