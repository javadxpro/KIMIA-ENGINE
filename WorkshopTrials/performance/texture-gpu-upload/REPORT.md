# بهینه‌سازی منابع — گام آزمایشی آپلود بافت به GPU (query قابلیت + fallback per-backend)

## وضعیت واقعی

`TextureUpload` اضافه شد: **آماده‌سازی payload آپلود بافت به‌صورت opt-in و مستقل** — بدون هیچ
اتصالی به renderer یا asset pipeline و بدون تماس با GPU. دو بخش دارد:

- **`queryTextureCaps(backend, facts)`** — جدول قابلیت هر backend از روی «حقایق گزارش‌شده توسط
  لایهٔ platform» (نسخهٔ API، سطح feature دایرکت‌اکس 11، فلگ‌های feature). جدول از قراردادهای منتشرشدهٔ
  APIها مشتق شده (Vulkan: بیت‌های `textureCompressionETC2/ASTC_LDR/BC`؛ GLES3: ETC2 اجباری core،
  ASTC از `GL_KHR_texture_compression_astc_ldr`، BC1 از `GL_EXT_texture_compression_s3tc`، بدون BC7؛
  GL4: از فلگ‌های extension/core؛ D3D11: BC1 در FL10.0+ و BC7 در FL11.0+ و بدون ETC2/ASTC؛ Metal:
  passthrough پاسخ‌های خود API؛ Software: همه‌چیز). این ماژول **هرگز خودش از دستگاهی نمی‌پرسد** —
  فقط منطق جدولی روی ورودی caller.
- **`prepareTextureUpload(image, caps, options)`** — زنجیرهٔ fallback کیفیت‌محور (ASTC 4×4 → ETC2 RGB →
  BC7 → BC1 → RGBA8 غیرفشرده) از `preferred` تا انتهای زنجیره؛ برای محتوای alpha زنجیره
  [ASTC → BC7 → RGBA8] است. خروجی: `UploadPlan` با فرمت نهایی، payload همهٔ سطح‌های mip، دلیل fallback
  و آمار کیفیت تخمین‌زده‌شده با decode CPU. همهٔ encoderهای استفاده‌شده همان‌هایی‌اند که در گام‌های قبلی
  ساخته و راستی‌آزمایی شده‌اند.

افزوده‌ها: `Engine/Graphics/include/kimia/TextureUpload.h` + `Engine/Graphics/src/TextureUpload.cpp` +
`Tests/src/TextureUploadTests.cpp`؛ benchmark در همین پوشه (`benchmark.cpp`)؛ backup کامپایل در
`backup/CMakeLists-before-gpu-upload.txt`.

## قواعد capability و crosscheck با رجیستری‌های Khronos

قواعد روی نام‌ها/ساختارهای رجیستری‌های رسمی راستی‌آزمایی شدند
(`.local/performance-upload/crosscheck/` — vk.xml از Vulkan-Headers و gl.xml از OpenGL-Registry،
هر دو از مخازن KhronosGroup در GitHub؛ خروجی `registry-report.txt`):

**CROSSCHECK-MATCH — هر ۱۹ ادعا پشتیبانی رجیستری دارد:**

- بیت‌های `textureCompressionETC2` / `textureCompressionASTC_LDR` / `textureCompressionBC` دقیقاً با
  همین نام‌ها در `VkPhysicalDeviceFeatures` وجود دارند؛ و **دقیقاً یک** بیت BC وجود دارد (خانوادهٔ
  BC1..BC7+BC6H در Vulkan all-or-nothing است — ادعای قاعدهٔ `bc1=bc7=textureCompressionBC`).
- فرمت‌های `BC1_RGB_UNORM_BLOCK`، `BC7_UNORM_BLOCK`، `ETC2_R8G8B8_UNORM_BLOCK`،
  `ETC2_R8G8B8A8_UNORM_BLOCK`، `ASTC_4x4_UNORM_BLOCK` با همین نام‌ها در vk.xml هستند؛ فرمت ASTC
  با `blockExtent="4,4,1"` و `compressed="ASTC LDR"` ثبت شده.
- در gl.xml: enumهای `GL_COMPRESSED_RGB8_ETC2` و `GL_COMPRESSED_RGBA8_ETC2_EAC` داخل بلاک feature
  ‏`GL_ES_VERSION_3.0` هستند (**ETC2/EAC در GLES 3.0 اجباری است** — قاعدهٔ «etc2 بدون نیاز به فلگ»)؛
  `GL_ARB_texture_compression_bptc` (BC7) در **هیچ** feature بلاکی از gles2 نیست (قاعدهٔ «بدون BC7 روی
  ES»)؛ `GL_EXT_texture_compression_s3tc`، `GL_KHR_texture_compression_astc_ldr` و
  `GL_COMPRESSED_RGBA_ASTC_4x4_KHR` (در همان extension) موجودند.

نکتهٔ صادقانه: crosscheck نام‌ها/ساختارها را تأیید می‌کند؛ «اجبار ETC2 در سخت‌افزارهای GLES3» و
«الزام BC1/BC7 در سطوح FL دایرکت‌اکس» ادعاهای سطح spec‌اند که در گزارش‌های رسمی آمده‌اند و با vk.xml
قابل رد نیستند. برای D3D11 عمداً محافظه‌کارانه عمل کردیم (BC1 را فقط از FL10.0 به بالا می‌پذیریم،
هرچند D3D11 آن را در سطوح پایین‌تر هم عرضه می‌کند) — قاعده در هدر مستند است.

## زنجیرهٔ fallback و قواعد alpha

- زنجیرهٔ opaque (کیفیت‌محور): **ASTC 4×4 (8bpp) → ETC2 RGB (4bpp) → BC7 (8bpp) → BC1 (4bpp) → RGBA8**.
  نکته: برای محتوای opaque روی دستگاه BC-only، BC7 بر BC1 ترجیح دارد (کیفیت بالاتر با هزینهٔ دو برابر
  — تصمیم آگاهانه و مستند).
- زنجیرهٔ alpha: **ASTC → BC7 → RGBA8**. ETC2 خارج است (encoder این موتور فقط RGB است — EAC alpha
  پیاده‌سازی نشده) و BC1 خارج است (alpha یک‌بیتی punch-through معنای متفاوتی دارد؛ از زنجیرهٔ خودکار
  حذف شده نه این‌که مخفیانه انتخاب شود).
- ردِ هر گام (unsupported / quality gate / budget) با ثبت اولین دلیل در `fallbackReason` ادامه می‌یابد؛
  RGBA8 انتهای زنجیره همیشه برای محتوای معقول جا می‌شود و در نهایت BudgetExceeded ممکن است برگردد.
  ‏`preferred` زنجیره را از هر فرمتی که caller بخواهد شروع می‌کند (pin کردن). `Etc2Rgba` و
  ‏`Bc1Rgb+needsAlpha` از ابتدا InvalidInput می‌گیرند.
- ورودی دارای alpha بدون `needsAlpha` رد می‌شود (هرگز alpha بی‌صدا drop نمی‌شود)؛ transactional بودن
  کامل (در خطا `out` دست‌نخورده می‌ماند).

## آزمون‌ها

- **`upload_` — ۱۶/۱۶ سبز** (۱۵ تست این ماژول + یک تست قبلی با نام upload‌دار): جدول قابلیت per-backend
  (Vulkan/GLES3/GL4/D3D11 با سطوح 9.1/10.0/11.0/12.1/Metal/Software)، ترتیب زنجیره و قواعد alpha،
  pin کردن preferred، **برابری بایتی payload با صدازدن مستقیم encoder**، چیدمان mip (offset/size)،
  budget و transactional، عبور quality gate، اعتبارسنجی ورودی، کمکی `imageHasTransparency`، و
  **determinism بایت‌به‌بایت**.
- **suite کامل: ۱۲۱۴/۱۲۱۴ سبز** (`.local/imagejob-regression/suite-upload.log`؛ اجرا از ریشهٔ repo —
  اجرای filtered از scratch مسیرهای نسبی تست‌های studio را می‌شکند؛ این ویژگیِ خود تست‌هاست نه رگرسیون).
- **ASan+UBSan:** باینری جدا با `g++ -fsanitize=address,undefined -Wall -Wextra -Werror` روی
  TextureUpload + هر چهار encoder + تست‌ها — **۱۵/۱۵ پاک، بدون هشدار** (تست شانزدهم متعلق به فایل‌های
  دیگر است).

## Benchmark (دو اجرا؛ `benchmark.cpp` — ۵۱۲×۵۱۲ چهارربع + RGBA با alpha شعاعی)

زمان = `prepareTextureUpload` کامل (query جدولی + encode CPU). هر پروفایل caps زنجیره را به فرمت
متفاوتی می‌رساند (`fallback=unsupported by caps` یعنی گام‌های قبلی زنجیره رد شدند):

| صحنه / پروفایل | فرمت نهایی | اجرا ۱ | اجرا ۲ | بایت | MSE / maxErr |
|---|---|---|---|---|---|
| RGB — Vulkan full (→ASTC) | astc-ldr-4x4 | ۸۰۹۸ ms | ۷۷۷۵ ms | 262,144 | 0.108 / 1 |
| RGB — GLES3 (→ETC2) | etc2-rgb | ۳۵۱۹ ms | ۳۳۱۰ ms | 131,072 | 0.663 / 3 |
| RGB — D3D11 FL11 (→BC7) | bc7-rgba | ۳۱۸۸۰ ms | ۳۱۷۰۸ ms | 262,144 | 0.096 / 1 |
| RGB — BC1-only (→BC1) | bc1-rgb | 38.3 ms | 38.4 ms | 131,072 | 2.826 / 4 |
| RGB — بدون caps (→RGBA8) | rgba8 | 0.63 ms | 0.63 ms | 786,432 | 0 / 0 |
| RGBA — Vulkan full | astc-ldr-4x4 | ۱۰۲۶۲ ms | ۱۰۱۴۰ ms | 262,144 | 1.006 / 41 |
| RGBA — D3D11 FL11 | bc7-rgba | ۳۲۴۲۷ ms | ۳۳۸۷۲ ms | 262,144 | 0.171 / 4 |
| RGBA — BC1-only | rgba8 | 1.03 ms | 1.05 ms | 1,048,576 | 0 / 0 |
| RGB mips — Vulkan full | astc-ldr-4x4 | ۱۰۸۶۱ ms | ۱۰۹۱۱ ms | 349,552 (10 lvl) | 0.108 / 1 |
| RGB mips — بدون caps | rgba8 | 2.73 ms | 19.87 ms | 1,048,575 (10 lvl) | 0 / 0 |
| Noise + quality gate (۱۶=کرانهٔ MSE) | rgba8 | ۴۹۰۶۹ ms | ۴۹۳۰۵ ms | 786,432 | دلیل: `quality gate` |

- **آمار کیفیت هر دو اجرا بایت‌به‌بایت یکسان** (MSE/maxErr و اندازه‌ها؛ فقط زمان‌ها نوسان دارند —
  نمونه: ۲.۷۳ در برابر ۱۹.۸۷ ms برای مسیر RGBA8+mips که نشان‌دهندهٔ حساسیت این مسیر کوتاه به بار
  سیستم است؛ میانگین نگرفتیم، هر دو عدد صادقانه گزارش شد).
- زمان‌های هر مسیر با زمان encoderهای مستقلِ همان فرمت (گام‌های قبلی) هم‌خوان است (مثلاً BC7 ≈ ۳۱ ثانیه
  همان‌قدری است که benchmark گام BC7 دیدیم) — سربار «برنامه‌ریزی آپلود» در برابر encode ناچیز است.
- **مسیر quality gate هزینه‌اش مجموعِ ردشدنِ همهٔ encoderها تا RGBA8 است** (~۴۹ ثانیه برای این صحنه)؛
  برای کاربرد واقعی یعنی فعال‌کردن gate فقط وقتی معنا دارد که کیفیت برای محتوای critical الزامی باشد.
  این رفتارِ عمدی و مستند است.

## محدودیت‌های صادقانه

- **بدون GPU واقعی:** هیچ‌کدام از این‌ها روی درایور/سخت‌افزار اجرا نشده؛ کیفیت‌ها decode CPU است، نه
  نمونه‌برداری GPU. تنها «مرجع» این گام رجیستری‌های Khronos برای نام/ساختار قابلیت‌هاست — نه اجرای زنده.
- `GpuDeviceFacts` ورودی caller است؛ صحتش بر عهدهٔ لایهٔ platform (که هنوز وصل نشده). قواعد D3D11/Metal
  محافظه‌کارانه یا passthrough هستند (در بالا مستند شد).
- زنجیره‌های mip برای فرمت‌های فشرده از encoder خودِ همان فرمت ساخته می‌شوند که فیلترشان یکسان نیست
  (ETC2/BC7 = box نسبت دقیق؛ ASTC = 2×2 با تکرار لبه)؛ مسیر RGBA8 از box نسبت دقیق استفاده می‌کند.
  یکنواخت‌سازی فیلتر mip در زنجیره‌ها کار آینده است.
- BC1 punch-through (alpha یک‌بیتی) و ETC2 RGBA (EAC) در هیچ زنجیره‌ای انتخاب نمی‌شوند (encoder نداریم /
  معنای متفاوت)؛ فقط capability ETC2Rgba گزارش می‌شود.
- کیفیت‌سنجِ گزینه‌ای (`enforceQualityGate`) فقط با decode خودمان قضاوت می‌کند؛ برای gate سخت‌گیرانه
  توصیه می‌شود محتوای chaotic از ابتدا RGBA8 گرفته شود (یا gate خاموش بماند) — هزینهٔ ردشدن زنجیره بالاست.
- کامپایل با toolchain داخلی (`-Wsign-conversion -Werror`) و sanitizer با g++ سیستم انجام شد (الگوی
  گام‌های قبلی).

## منابع و کار باقی‌مانده

- Vulkan-Headers (vk.xml) و OpenGL-Registry (gl.xml) از `github.com/KhronosGroup` — در
  `.local/performance-upload/` (خارج از git). نام‌ها/ساختارها در `crosscheck/registry-report.txt`.
- کار باقی‌مانده: **image pipeline** (قدم بعدی بهینه‌سازی) و سپس integration در asset pipeline؛ اتصال
  این ماژول به Renderer/`GLFunctions`/`D3D11Renderer` بعد از آن مراحل. یکنواخت‌سازی فیلتر mip در
  زنجیره‌های فشرده و پشتیبانی از punch-through/EAC در صورت نیاز محصول.
