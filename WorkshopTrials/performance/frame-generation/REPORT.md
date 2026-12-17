# گزارش تولید فریم (Frame Generation) — Engine/Graphics

تاریخ: ۲۰۲۶/۱۱/۱۵ — شاخهٔ `arena/7b3064db-kimia-engine`

## خلاصه

ماژول **تولید فریم میانی** بین دو فریم ویدیویی A و B پیاده‌سازی شد — دومین فناوری از
سه‌گانهٔ کیمیا (texture upscaling ✓ ← **تولید فریم** ← نرم‌کنندهٔ لبه). دو حالت دارد:

1. **`Lerp`** — درهم‌نهی خطی سادهٔ دو فریم در موقعیت `t∈[0,1]`.
2. **`MotionCompensated`** (پیش‌فرض) — **جبران حرکت بلوکی**: برای هر بلوک، بردار حرکت
   با جست‌وجوی SAD روی luma (`(77r+151g+28b)/256`) بین دو فریم پیدا می‌شود؛ سپس هر
   پیکسل خروجی با **warp دوجهته** (`A(x−t·dx)` و `B(x+(1−t)·dx)` با bilinear) نمونه‌برداری
   و با `(1−t)·a + t·b` ترکیب می‌شود. اگر دو نمونهٔ warp‌شده در luma بیش از
   `occlusionThreshold` اختلاف داشته باشند (اکلوژن/ناسازگاری)، همان پیکسل به lerp ساده
   برمی‌گردد.

قراردادهای عددی عیناً از مراحل قبلی پیروی می‌کند: محاسبات f64، افزودن چپ‌به‌راست،
bilinear با الگوی `enlargeImageBilinear` (کِش نمونه به لبه و سپس floor/lerp)، گردکردن
`lround(clamp(v,0,255))`. موقعیت `0` عین فریم A و `1` عین فریم B برمی‌گرداند (بایت‌به‌بایت).
قابلیت **opt-in** است؛ به asset pipeline یا renderer وصل نشده.

- هدر (منبع حقیقت): `Engine/Graphics/include/kimia/FrameGeneration.h`
- پیاده‌سازی: `Engine/Graphics/src/FrameGeneration.cpp`
- تست‌ها: `Tests/src/FrameGenTests.cpp` (پیشوند `fgen_`)
- مرجع مستقل + موارد: `Tools/frame_gen_crosscheck.py`
- ابزارها: `WorkshopTrials/performance/frame-generation/{frame_gen_crosscheck.cpp,benchmark.cpp}`

## API

```cpp
struct FrameGenOptions {
  enum class Mode { Lerp, MotionCompensated };
  Mode mode = Mode::MotionCompensated;
  f32 position = 0.5f;          // 0..1
  i32 blockSize = 8;            // 4..32
  i32 searchRadius = 8;         // 0..64
  u8 occlusionThreshold = 30;   // واحدهای luma؛ 255 = غیرفعال
};
bool generateFrame(const Image& frameA, const Image& frameB,
                   const FrameGenOptions& options, usize maxOutputBytes,
                   Image& out, std::string& error);
```

ورودی‌ها باید هم‌اندازه و هم‌کانال (RGB/RGBA، ابعاد 1..8192، بایت‌های دقیق) باشند؛
`out` فقط در موفقیت تغییر می‌کند؛ aliasing (`out == frameA`) مجاز است؛ قطعی و خالص.

## نتایج کیفی (در برابر ground truth شناخته‌شده)

صحنهٔ مصنوعی با بافت تصادفی LCG ‏64×48 که **دقیقاً ۲ پیکسل جابه‌جا** شده؛ فریم میانیِ
حقیقی = جابه‌جایی ۱ پیکسلی. MSE روی ناحیهٔ داخلی (بدون لبه‌ها):

| روش | MSE در برابر فریم نیمه‌راه واقعی |
|---|---|
| **MotionCompensated** | **۰٫۰۰۰۰۰۰** (بازسازی دقیق) |
| Lerp ساده | ۸۴۸۷٫۶ (گوستینگ شدید) |

برای جابه‌جایی صحیح با الگوی subsample صحیح، جبران حرکت فریم نیمه‌راه را **عیناً**
بازسازی می‌کند؛ lerp ساده میانگین دو موقعیت را می‌دهد و تصویر دوبار می‌افتد.

## نتایج crosscheck (مرجع مستقل پایتون/NumPy)

مرجع `Tools/frame_gen_crosscheck.py` تمام spec را **operation-for-operation** بازنویسی
کرده (همان ترتیب عملیات f64، همان tie-break ‏`(|dx|+|dy|, dy, dx)`، همان lround). هفت
مورد با تصاویر واقعی (`2x3.png`، `crate_skin.png`) و مصنوعی:

| مورد | ورودی | حالت | نتیجه |
|---|---|---|---|
| identity_real | 128×84 RGB (واقعی) | motion t=0.5 | MATCH |
| shift_real_rgb | 128×84 RGB (واقعی، جابه‌جایی 3,2) | motion t=0.5 | MATCH |
| shift_real_rgba | 96×96 RGBA (واقعی، جابه‌جایی 2,1) | motion t=0.5 | MATCH |
| quarter_real | 128×84 RGB (واقعی، جابه‌جایی 2,1) | motion t=0.25 | MATCH |
| lerp_real | 128×84 RGB (واقعی) | lerp t=0.5 | MATCH |
| occlusion_strip | 32×16 مصنوعی (نوار محتوای جدید، threshold=0) | motion t=0.5 | MATCH |
| random_rgba | 31×17 RGBA نویز (block=4, radius=3) | motion t=0.5 | MATCH |

```
CROSSCHECK-MATCH 7/7 cases   (۱۶۹٬۵۳۲ بایت مقایسه‌شده، صفر اختلاف)
```

## تست‌ها و سلامت

- تست‌های ماژول: **6/6** (`fgen_endpoints_identity`, `fgen_lerp_blend_and_rounding`,
  `fgen_determinism_purity_aliasing`, `fgen_invalid_inputs`, `fgen_motion_beats_lerp`,
  `fgen_occlusion_fallback`) — شامل هویت انتهاها، گردکردن، قطعیت/خلوص/aliasing،
  ورودی‌های نامعتبر (بودجه، ابعاد، پارامترها)، برتری MC بر lerp، و مسیر fallback اکلوژن.
- suite کامل: **1262/1262**.
- **ASan/UBSan**: 6/6 بدون هیچ گزارشی (`detect_leaks=1`).

## بنچمارک (دو اجرا، تک‌رشته، ms برای هر فراخوانی)

| سناریو | اجرای ۱ | اجرای ۲ |
|---|---|---|
| motion r=8 ‏256×256 | 141.50 | 157.84 |
| motion r=8 ‏512×288 | 341.33 | 361.84 |
| motion r=8 ‏512×288 (تکرار) | 357.67 | 337.75 |
| motion r=4 ‏640×360 | 219.07 | 219.33 |
| lerp ‏512×288 | 42.18 | 58.33 |
| lerp ‏1280×720 | 330.65 | 339.43 |

(خاموش‌شدن نزدیک به ۳ ثانیه برای ۲۵۶×۲۵۶ با radius=8 — جست‌وجوی بلوکی ساده است، نه بهینه.)

## محدودیت‌ها (صادقانه)

- **کند**: جست‌وجوی فورس-بروت بلوکی تک‌رشته با هزینهٔ O(بلوک‌ها × radius² × مساحت) — برای
  استفادهٔ real-time نیست؛ SIMD/چندریته/سلسله‌مراتبی (pyramid) نشده.
- **حرکت بلوکی است، نه پیکسلی**: در مرز اجسام بین بلوک‌ها پرش (blockiness) ممکن است؛
  subpixel فقط با bilinear است (فیلتر نیم‌پله‌ای ندارد).
- **فقط ترجمه را دقیق حل می‌کند**: چرخش/مقیاس/دفورماسیون را تقریب می‌زند؛ برای صحنه‌های
  پیچیده خطای میدان حرکت طبیعی است.
- **fallback اکلوژن = lerp ساده**: در اکلوژن‌های سخت ممکن است گوستینگ بماند (گرچه نوارِ
  ناسازگار در حد threshold تشخیص داده می‌شود).
- مرجع crosscheck **بیرونی/استاندارد نیست** (کتابخانهٔ مرجعی برای frame interpolation
  با قرارداد بایتی وجود ندارد)؛ قدرت شاهد در بازنویسی مستقل با ترتیب عملیات یکسان
  (۷/۷ بایتی) و در تست ترجمهٔ شناخته‌شده (MSE=۰) است.
- فریم‌ها باید هم‌اندازه/هم‌کانال باشند؛ فقط RGB/RGBA؛ حداکثر ۸۱۹۲.
- میانی f64 است؛ برای فریم‌های بزرگ مصرف موقت چند برابر تصویر می‌شود.

## بازتولید

```bash
python3 Tools/frame_gen_crosscheck.py generate     # ساخت موارد در .local/performance-frame-generation/cases
# build frame_gen_crosscheck (دستور کامل در هدر فایل cpp) و اجرای آن روی case-list
./.local/imagejob-build/bin/kimia_tests fgen_
cmake --build .local/imagejob-build --target kimia_tests --parallel 4
```

خروجی‌های این اجرا: `.local/performance-frame-generation/{crosscheck-run.txt,benchmark-run1.txt,benchmark-run2.txt}`.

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
