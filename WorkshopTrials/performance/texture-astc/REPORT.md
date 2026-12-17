# بهینه‌سازی منابع — گام آزمایشی فشرده‌سازی ASTC 4×4 LDR (RGB/RGBA)

## وضعیت واقعی

- **opt-in و بدون اتصال به asset pipeline / renderer** — دقیقاً مانند ETC2 و BC7؛ فقط API مستقل در `Engine/Graphics/include/kimia/Astc.h` + `src/Astc.cpp`.
- decoder LDR کامل: ۱ تا ۴ partition با hash مشخصات (C.2.21)، dual-plane، همهٔ CEMهای LDR (۰، ۱، ۴، ۵، ۶، ۸، ۹، ۱۰، ۱۲، ۱۳) شامل blue-contraction و BitTransferSigned، همهٔ حالت‌های block mode (grid وزن تا ۶۴ نقطه، هر ۱۲ range وزن)، BISE کامل (trit/quint/bits) با گروه‌های ناقص، unquantize وزن C.2.17 (با تنظیم `dq>32 → +1`)، infill دوخطی C.2.18، درهم‌سازی رنگ C.2.19، void-extent (LDR و ثابت)، و بلوک‌های غیرقانونی → **سیاه کدر (0,0,0,255)** طبق تصمیم مستند موتور.
- encoder LDR (تک‌partition): کاندیداهای CEM 8 (RGB) و CEM 12 (RGBA) با gridهای {4×4, 4×2, 2×4} × range وزن {31, 15} + void-extent برای بلوک‌های ثابت (بازنمایی دقیق)؛ برازش ramp با PCA + حداقل‌مربعات + تکرار بازتخصیص وزن روی سطوح unquantize؛ جلوگیری از blue-contraction ناخواسته با ترتیب endpointها (و بازتاب وزن‌ها)؛ انتخاب نهایی با **امتیاز decode واقعی** (الگوی `offerCandidate`)؛ گیت کیفیت MSE/حداکثر خطا transactional؛ زنجیرهٔ میپ با گیت per-level؛ آمار کیفیت از decode مستقل بایت‌های خروجی.
- تصمیم‌های semantics از **مرجع google/astc-codec** (Apache-2.0، در `.local/performance-astc/astc-codec-master/`) استخراج و سپس با crosscheck بیت‌به‌بیت تأیید شد.

## قرارداد بیتی و crosscheck با decoder مرجع

- crosscheck (`.local/performance-astc/crosscheck.cpp` + `probe_ise.cpp`) — **همه چیز MATCH**:
  - **BISE:** ۲٬۳۸۷٬۶۰۰ مقدار خام (همهٔ rangeها، ۱ تا ۶۴ مقدار) — decoder موتور با `IntegerSequenceDecoder` مرجع **۰ اختلاف**.
  - **بلوک‌های تصادفی خام:** ۱۰٬۸۷۹ بلوک معتبر (از ۱۰۰هزار) — ۰ اختلاف (۱۶ تکسل × RGBA هر بلوک).
  - **بلوک‌های mode-forced:** ۱٬۵۵۹ بلوک معتبر (از ۲۰هزار) — ۰ اختلاف.
  - **بلوک‌های خروجی encoder:** ۱٬۶۰۰ بلوک (۴۰۰ تصویر نویز/گرادیان RGB/RGBA) — ۰ اختلاف.
  - جمع: **۱۴٬۰۳۸ بلوک × ۱۶ تکسل × ۴ کانال ≈ ۹۰۰هزار تکسل تطبیق‌یافته با صفر خطا.** (بلوک‌های ردشده توسط مرجع یا دارای CEMهای HDR — که موتور عمداً decode نمی‌کند — از crosscheck کنار گذاشته می‌شوند.)
  - crosscheckِ sanitizer (ASan+UBSan، ۳۸هزار بلوک): نیز ۰ اختلاف و پاک.
- باگ‌هایی که همین crosscheck آشکار و رفع کرد (ثبت برای تاریخچه): حذف جملهٔ `seed*Z` در partition hash (z=0)، تنظیم C.2.17 وزن‌ها، خواندن گروه ناقص BISE فقط به‌اندازهٔ بودجهٔ بیت‌ها، offset بیت‌های selector دو-صفحه‌ای با extra-CEM، و سرریز بافر `grids[2][16]` برای gridهای بزرگ‌تر از ۱۶ نقطه (پین رگرسیونی در تست `astc_dual_plane_large_grid_matches_reference`).

## آزمون‌ها

- `Tests/src/AstcTests.cpp` — **۱۶ تست strict** (همه سبز):
  - بلوک‌های دستی با بایت‌های ازپیش‌محاسبه‌شده (مستقل از encoder): void-extent دقیق، CEM 8 وزن‌صفر → endpoint0 دقیق، مسیر blue-contraction (انتظار (20,25,30))، CEM 12 با alpha، بلوک غیرقانونی → سیاه کدر، و بلوک dual-plane با grid ۳×۱۰ (مقادیر پین‌شده از decoder مرجع).
  - گیت‌های ورودی/کیفیت/budget به‌صورت transactional؛ ثابت‌ها → void-extent با decode دقیق؛ کیفیت گزارش‌شده = MSE بازمحاسبه‌شده از decode بایت‌ها؛ alpha واقعاً encode می‌شود؛ ساختار زنجیرهٔ میپ؛ تعیین‌گرایی بایت‌به‌بایت؛ و یک تست صادق برای محتوای دوبعدی که MSE بالای ذاتی تک‌partition را **گزارش می‌کند نه پنهان**.
- **suite کامل:** `1199/1199` (لاگ: `.local/imagejob-regression/suite-astc.log`؛ اجرا از ریشهٔ repo).
- **Sanitizer:** ASan+UBSan با g++ مستقیم روی Astc.cpp + تست‌ها — **۱۶/۱۶ پاک، بدون هشدار** (کامپایل با `-Wall -Wextra -Werror`).

## Benchmark (`benchmark.cpp` — دو اجرا؛ صحنهٔ ۵۱۲×۵۱۲ چهارربع گرادیان/checker/نویز/ثابت + RGBA و نویز ۱۰۲۴²)

| سناریو | اجرای ۱ | اجرای ۲ | MSE (هر دو) | حداکثر خطا |
|---|---|---|---|---|
| تک‌سطحی ۵۱۲×۵۱۲ RGB (median ۳ نمونه) | 5562.636 ms | 5369.484 ms | 549.468 | 190 |
| زنجیرهٔ میپ ۵۱۲×۵۱۲ (۱۰ سطح، 349,552 بایت) | 7331.347 ms | 7228.500 ms | 549.468 (سطح پایه) | — |
| RGBA ۲۵۶×۲۵۶ | 2330.027 ms | 2413.469 ms | 414.838 | 205 |
| نویز ۱۰۲۴×۱۰۲۴ (تک‌اجرا، بدترین حالت) | 45049.284 ms | 45939.240 ms | 2596.477 | 218 |
| decode (۶۵۵۳۶ بلوک) | 0.0018 ms/بلوک | 0.0021 ms/بلوک | — | — |

- توزیع بلوک‌های صحنهٔ ۵۱۲²: **void-extent 8192 / weighted 8192** (ربع‌های ثابت و checker هر بلوکشان دقیق).
- کیفیت در هر دو اجرا **بایت‌به‌بایت یکسان** (تعیین‌گرایی encoder).
- سرعت decode حدود **۰٫۵ میلیون بلوک/ثانیه** روی CPU.

## محدودیت‌های صادقانه

- **بدون GPU و بدون Android واقعی** — همهٔ آمار decode/encode CPU است؛ گام‌های upload به GPU (query قابلیت + fallback) هنوز انجام نشده.
- encoder **تک‌partition و بدون dual-plane** است؛ برای محتوای دوبعدیِ با‌دامنهٔ زیاد در مقیاس بلوک (مثل گرادیان تند ۸×۸) MSE بالا می‌ماند (حد ذاتی ramp تک‌بعدی) — تست `astc_two_dimensional_content_reports_honest_quality` این را صادقانه ثبت می‌کند. (partition‌بندی از مسیرهای آینده است.)
- **CEMهای HDR (2, 3, 7, 11, 14, 15) decode نمی‌شوند** — طبق مستندات Astc.h این بلوک‌ها سیاه کدر می‌شوند؛ BC6H/FP16 و profile HDR پوشش داده نشده.
- محدودهٔ endpoint مطابق قاعدهٔ implicit مشخصات (بزرگ‌ترین range جا‌شده) است؛ حالت‌های غیرقانونی (بیت وزن خارج از 24..96، grid نامعتبر، void-extent رزرو) → رنگ خطا؛ مرجع در این موارد کلا fail می‌کند و crosscheck آن‌ها را skip می‌کند.
- container دسکتاپ (`.ktx`/`.astc`)، sRGB decode و مپ‌سازی مقادیر وزن encoder با astcenc (کیفیت رقابتی) از محدودهٔ این گام است؛ کیفیت encoder با best-of فعلی برای محتوای نرم مناسب است اما به پای astcenc نمی‌رسد.

## منابع و کار باقی‌مانده

- مرجع semantics و crosscheck: [google/astc-codec](https://github.com/google/astc-codec) (Apache-2.0) — نسخهٔ محلی: `.local/performance-astc/astc-codec-master/`.
- فایل‌ها: `Engine/Graphics/include/kimia/Astc.h`، `Engine/Graphics/src/Astc.cpp`، `Tests/src/AstcTests.cpp`، `WorkshopTrials/performance/texture-astc/{benchmark.cpp, backup/CMakeLists-before-astc.txt}`؛ ابزارها و لاگ‌ها در `.local/performance-astc/` (crosscheck, probe_ise, benchmark-run1/2.txt).
- گام‌های بعدیِ فاز بهینه‌سازی (به‌ترتیب پیشنهادی خودِ گام‌ها): **گام GPU upload** (query قابلیت ASTC توسط backend + fallback)، سپس image pipeline (mip/resize مشترک)، سپس integration در asset pipeline (پس از تصمیم صریح کاربر).
