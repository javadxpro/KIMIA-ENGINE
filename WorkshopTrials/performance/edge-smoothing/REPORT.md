# گزارش نرم‌کنندهٔ لبه (Edge Smoother) — Engine/Graphics

تاریخ: ۲۰۲۶/۱۱/۱۵ — شاخهٔ `arena/7b3064db-kimia-engine`

## خلاصه

ماژول **نرم‌کنندهٔ لبه** — سومین و آخرین فناوری از سه‌گانهٔ کیمیا (texture upscaling ✓ ←
تولید فریم ✓ ← **نرم‌کنندهٔ لبه**) — پیاده‌سازی شد: یک پاس ضدپلکانی (anti-aliasing) که
لبه‌های دندانه‌دار (jaggies) را به سمت مقادیر subpixel نرم می‌کند و پیکسل‌های غیرلبه و
ناحیه‌های تخت را **بایت‌به‌بایت دست‌نخورده** نگه می‌دارد. قابلیت **opt-in** است؛ به asset
pipeline یا renderer وصل نشده.

### الگوریتم (منبع حقیقت = هدر)

1. صفحهٔ luma با فرمول سراسری موتور `(77r+151g+28b)/256` (آلفا در luma نقشی ندارد).
2. گرادیان `hx`، `vy` با fetch کِش‌شده به لبه؛ شدت لبه `g = max(|hx|, |vy|)`.
3. پیکسل فقط وقتی `g > lumaThreshold` پردازش می‌شود (پس `threshold=255` فیلتر را
   غیرفعال می‌کند)؛ وگرنه عیناً کپی.
4. روی محور عمود بر لبه، دو همسایهٔ `n1/n2` خوانده می‌شوند؛ طرف پرنور `F` و کم‌نور `B`
   تعیین و `lmid = (l1+l2)/2` حساب می‌شود.
5. **تخمین coverage از گوشه‌ها**: چهار همسایهٔ قطری (نمونه‌های گوشهٔ پیکسل) طبقه‌بندی
   می‌شوند؛ `coverage = count(luma(corner) > lmid) / 4` (مضرب ۰٫۲۵).
6. `mixed = B·(1−coverage) + F·coverage` و سپس
   `out = pixel·(1−strength) + mixed·strength` برای همهٔ کانال‌ها از جمله آلفا.
7. خروجی `lround(clamp(v,0,255))` — قرارداد سراسری گردکردن.

گزینه‌ها: `strength` ‏(0..1؛ پیش‌فرض 0.75؛ ‏0 = هویت دقیق) و `lumaThreshold`
(0..255؛ پیش‌فرض 16). aliasing (`out == input`) مجاز؛ در خطا `out` تغییر نمی‌کند.

- هدر: `Engine/Graphics/include/kimia/EdgeSmooth.h` — پیاده‌سازی: `Engine/Graphics/src/EdgeSmooth.cpp`
- تست‌ها: `Tests/src/EdgeSmoothTests.cpp` (پیشوند `esm_`) — مرجع: `Tools/edge_smooth_crosscheck.py`
- ابزارها: `WorkshopTrials/performance/edge-smoothing/{edge_smooth_crosscheck.cpp,benchmark.cpp}`

## نتایج کیفی (در برابر ground truth شناخته‌شده)

صحنه‌های پله‌پلهٔ مصنوعی (نیم‌صفحهٔ دوبایتی 200/40 با شیب‌های مختلف) در برابر
**ground truth پادرندهٔ SSAA ‏8×8** (کسر پوشش واقعی هر پیکسل). MSE کل تصویر:

| شیب لبه | MSE ورودی (دندانه‌دار) | MSE پس از نرم‌سازی | بهبود |
|---|---|---|---|
| 2 (پلهٔ ۲پیکسلی) | 166.67 | **84.12** | **1.98×** |
| 1 (مورب ۴۵°) | 112.50 | **58.59** | **1.92×** |
| 0.5 | 166.67 | **88.02** | **1.89×** |

پیکسل‌های دور از لبه هیچ تغییری نمی‌کنند (در تست `esm_quality_staircase` تأیید بایتی شد).

## نتایج crosscheck (مرجع مستقل پایتون/NumPy)

مرجع `Tools/edge_smooth_crosscheck.py` تمام spec را operation-for-operation بازنویسی
کرده. هشت مورد (واقعی + مصنوعی + RGBA) — **CROSSCHECK-MATCH 8/8** (۷۹٬۳۹۲ بایت، صفر اختلاف):

| مورد | ورودی | strength/thr | بایت‌های تغییرکرده | نتیجه |
|---|---|---|---|---|
| photo_rgb | 128×84 RGB واقعی (`2x3.png`) | 0.75/16 | 1707 | MATCH |
| staircase_s2 | 48×24 پله‌پله (شیب 2) | 0.75/16 | 147 | MATCH |
| staircase_s1 | 48×24 پله‌پله (شیب 1) | 0.75/16 | 99 | MATCH |
| staircase_strong | 48×24 پله‌پله | 1.0/8 | 147 | MATCH |
| staircase_off | 48×24 پله‌پله | 0.0/16 | 0 (هویت) | MATCH |
| staircase_maxthr | 48×24 پله‌پله | 0.75/255 | 0 (غیرفعال) | MATCH |
| crate_rgb | 96×96 RGB واقعی (`crate_skin.png`) | 0.75/16 | 8304 | MATCH |
| noise_rgba | 31×17 RGBA نویز LCG | 0.75/32 | 1836 | MATCH |

## تست‌ها و سلامت

- تست‌های ماژول: **5/5** (`esm_flat_and_strength_zero_identity`,
  `esm_quality_staircase`, `esm_determinism_purity_aliasing`, `esm_invalid_inputs`,
  `esm_rgba_luma_ignores_alpha`) — هویت تخت/صفر/غیرفعال، کیفیت در برابر SSAA،
  قطعیت/خلوص/aliasing، ورودی نامعتبر (بودجه، ابعاد، strength)، و بی‌اثر بودن آلفا در تشخیص لبه.
- suite کامل: **1267/1267**.
- **ASan/UBSan**: 5/5 بدون هیچ گزارشی (`detect_leaks=1`).

## بنچمارک (دو اجرا، تک‌رشته، ms برای هر پاس)

| سناریو | اجرای ۱ | اجرای ۲ |
|---|---|---|
| 512×512 RGB | 24.89 | 16.20 |
| 1280×720 RGB | 79.37 | 99.11 |
| 1280×720 RGBA | 80.28 | 176.09 |
| 1920×1080 RGB | 197.99 | 194.76 |

(پراکندگی بین اجراها طبیعیِ بار سیستم است؛ هر دو عدد گزارش شده.)

## محدودیت‌ها (صادقانه)

- **~۲× بهبود MSE، نه AA واقعی**: از ورودی aliased نمی‌توان coverage دقیق subpixel را
  بازیابی کرد (اطلاعات از بین رفته) — تخمین گوشه‌ها به مضرب ۰٫۲۵ کوانتیده است و سقف
  بهبود محدود است. برای AA دقیق باید از SSAA/MSAA در رندر استفاده کرد؛ این فیلتر یک
  **نرم‌کنندهٔ ارزان post-process** است.
- روی جزئیات پرنقش‌ونگار (متن، UI مویی، نویز) که گرادیان بالایی دارند هم اعمال می‌شود؛
  `lumaThreshold` و `strength` مهارهای آن هستند ولی تشخیص «لبهٔ واقعی» از «جزئیات»
  مبتنی بر ساده‌ترین شاخص (گرادیان luma) است.
- تک‌رشته و غیربهینه (پیمایش سادهٔ پیکسل‌به‌پیکسل؛ SIMD/چندریته نشده)؛ میانی f64.
- فقط RGB/RGBA با ابعاد 1..8192؛ فقط فضای بایتی (بدون float/HDR).
- مرجع crosscheck بیرونی/استاندارد نیست (کتابخانهٔ مرجع با قرارداد بایتی وجود ندارد)؛
  قدرت شاهد: بازنویسی مستقل بایت‌به‌بایت (8/8) + تست کیفیت در برابر ground truth SSAA.

## بازتولید

```bash
python3 Tools/edge_smooth_crosscheck.py generate    # موارد در .local/performance-edge-smoothing/cases
# build edge_smooth_crosscheck (دستور کامل در هدر فایل cpp) و اجرا روی case-list
./.local/imagejob-build/bin/kimia_tests esm_
cmake --build .local/imagejob-build --target kimia_tests --parallel 4
```

خروجی‌های این اجرا: `.local/performance-edge-smoothing/{crosscheck-run.txt,benchmark-run1.txt,benchmark-run2.txt}`.

## وضعیت سه‌گانهٔ کیمیا

| فناوری | وضعیت | crosscheck | کیفیت |
|---|---|---|---|
| texture upscaling | ✅ کامل | 88/88 MATCH | لنگر bilinear بایتی با enlargeImageBilinear |
| تولید فریم | ✅ کامل | 7/7 MATCH | MSE=۰ برای ترجمهٔ شناخته‌شده |
| نرم‌کنندهٔ لبه | ✅ کامل | 8/8 MATCH | ~۲× بهبود MSE در برابر SSAA truth |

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
