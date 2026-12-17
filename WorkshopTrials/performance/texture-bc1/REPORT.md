# بهینه‌سازی منابع — گام آزمایشی فشرده‌سازی BC1

## وضعیت واقعی

یک encoder مستقل CPU برای بلوک‌های خام **BC1/DXT1 opaque** اضافه شد (`Engine/Graphics/include/kimia/Bc1.h`, `src/Bc1.cpp`)؛ این **فشرده‌سازی فعال GPU نیست**. هیچ renderer آن را upload نمی‌کند و انتخاب قالب، query قابلیت دستگاه، mipmap، دادهٔ alpha و fallback GPU هنوز ادغام نشده‌اند. هیچ کاهش حافظه، پهنای باند یا زمان فریم روی GPU/دستگاه ثابت نشده است.

## قرارداد و محدودیت

- ورودی RGB یا RGBA هشت‌بیتی تا ۸۱۹۲ در هر بعد، با اندازهٔ دقیق buffer و alpha کاملاً ۲۵۵؛ alpha دیگر با `NotOpaque` رد می‌شود. ورودی تغییر نمی‌کند.
- خروجی یک mip به شکل بلوک‌های ۴×۴ و ۸ بایت در هر بلوک است؛ لبهٔ تصویر غیرمضرب چهار هنگام کدگذاری تکرار می‌شود. ظرفیت و طول buffer قبل از تخصیص کنترل می‌شوند. قواعد ابعاد و فرمت‌های مجاز upload به API و دستگاه وابسته‌اند؛ برای نمونه، مستند Direct3D 10 در مورد ابعاد مضرب چهار محدودیت بیان می‌کند و نباید از این payload مستقل، سازگاری D3D11 یا GLES نتیجه گرفت.
- endpointهای RGB565 از دورترین جفت رنگ هر بلوک انتخاب می‌شوند؛ این encoder ساده و lossy است، نه codec بهینه یا مرجع کیفی. انتخاب رنگ روی مقدار byte کدشده است، نه perceptual یا linear-light. هیچ تبدیل color-space، normal-map، alpha، mipmap یا container تولید نمی‌شود.
- کنترل اختیاری کیفیت CPU هم MSE و هم بزرگ‌ترین اختلاف هر کانال را محدود می‌کند (پیش‌فرض به‌ترتیب ۱۶ و ۱۶ در مقیاس byte). در رد کیفیت، مشاهدات کیفیت بازگردانده و خروجی قبلی حفظ می‌شود؛ در سایر خطاها خروجی و آمار دست‌نخورده می‌مانند. هیچ‌کدام از این سنجه‌ها تضمین کیفیت بصری، sampling یا دقت decode GPU نیست. بودجه فقط اندازهٔ buffer خروجی است، نه کل حافظهٔ موقت/منبع.
- نگهداری تصویر اصلی و انتخاب fallback بدون فشرده‌سازی بر عهدهٔ فراخوانندهٔ آینده است. برای تصاویر کوچک ممکن است بلوک‌های padded از دادهٔ اصلی بزرگ‌تر شوند. رمزگذاری مجدد در هر فریم نیز ممکن است بسیار پرهزینه باشد.
- CMake و تست‌ها پس از پشتیبان `backup/CMakeLists.txt` ویرایش شدند؛ SDK یا asset خارجی دریافت یا توزیع نشد و هیچ stage، commit، push یا تغییر شاخه انجام نشد.

## آزمون‌ها

- Linux x86-64، GCC 12.2 Release با هشدارهای سخت: build هدف‌های `kimia_tests` و `kimia_world_app` موفق.
- `bc1_`: **۶/۶** شامل block بایت‌به‌بایت معلوم قرمز/سبز و ترتیب selectorها، رنگ ثابت و endpoint مساوی، تصویر ۵×۳، ۱۱۷ تصویر شبه‌تصادفی ۱×۱ تا ۱۳×۹، حساب MSE، ثبات خروجی، شفافیت، ابعاد/داده/گزینهٔ نامعتبر، بودجه و رد کیفیت به‌صورت transactional.
- ASan/UBSan و leak detection: **۶/۶**. suite کامل **۱۱۱۵/۱۱۱۵** با exit 0، ولی **۹ SKIP** شامل دو Branding، سه EGL/GL و چهار asset اختیاری IFS/FBX؛ harness آنها را pass می‌شمارد.
- آزمون مستقل interoperability: fixture DDS دو بلوکی ۸×۴ با چهار رنگ و selectorهای مختلف از encoder ساخته شد؛ ImageMagick نصب‌شدهٔ محیط (۶.۹.۱۱-۶۰) آن را decode کرد. ۹۶ بایت RGB، بیشینهٔ اختلاف **۰**. این یک fixture است، نه اثبات سازگاری کامل با decoderها یا GPU.

## benchmark مصنوعی encoder

Linux مشترک، GCC `-O3`، تصاویر مصنوعی ۲۵۶×۲۵۶ RGBA، ۲ warmup و ۱۲ نمونه؛ زمان encode شامل تخصیص خروجی و سنجش کیفیت است. اندازهٔ RGBA و BC1 به‌ترتیب ۲۶۲۱۴۴ و ۳۲۷۶۸ بایت برای هر سه تصویر است؛ نسبت دادهٔ خام برای این ابعاد **۸:۱**، نه اندازهٔ واقعی allocation در GPU یا فایل روی دیسک.

| تصویر | MSE byte | بیشترین اختلاف کانال | سیاست پیش‌فرض | میانه / بیشینهٔ encode |
|---|---:|---:|---|---:|
| رنگ ثابت | ۳٫۳۳۳ | ۳ | پذیرش | ۱٫۴۶۷ / ۱۷٫۲۳۳ ms |
| گرادیان خاکستری | ۱٫۶۲۵ | ۴ | پذیرش | ۱٫۲۵۰ / ۱۷٫۲۹۰ ms |
| نویز RGB | ۳۷۰۵٫۴۵۵ | ۲۳۹ | رد کیفیت | ۱۶٫۱۷۶ / ۱۸٫۴۳۵ ms |

این داده‌ها بدون GPU و فقط برای تصاویر مصنوعی هستند. نویز نشان می‌دهد که فشرده‌سازی می‌تواند نامناسب باشد؛ بار سیستم و توزیع رنگ زمان را تغییر می‌دهند.

بازتولید benchmark:

```sh
mkdir -p .local/performance-bc1
c++ -std=c++17 -O3 -DNDEBUG -Wall -Wextra -Wpedantic -Wshadow -Wconversion \
  -Wsign-conversion -Wdouble-promotion -Werror -IEngine/Core/include \
  -IEngine/Math/include -IEngine/Graphics/include Engine/Graphics/src/Bc1.cpp \
  WorkshopTrials/performance/texture-bc1/benchmark.cpp -o .local/performance-bc1/benchmark
.local/performance-bc1/benchmark
```

بازتولید آزمایش decoder مستقل، اگر ImageMagick با پشتیبانی DDS موجود است:

```sh
c++ -std=c++17 -O2 -IEngine/Core/include -IEngine/Math/include -IEngine/Graphics/include \
  Engine/Graphics/src/Bc1.cpp WorkshopTrials/performance/texture-bc1/interop.cpp \
  -o .local/performance-bc1/interop
.local/performance-bc1/interop
convert .local/performance-bc1/interop.dds -depth 8 RGB:.local/performance-bc1/decoded.rgb
python3 -c 'from pathlib import Path; a=Path(".local/performance-bc1/expected.rgb").read_bytes(); b=Path(".local/performance-bc1/decoded.rgb").read_bytes(); assert len(a)==len(b)==96; d=[abs(x-y) for x,y in zip(a,b)]; print("max=",max(d),"mismatched=",sum(x!=0 for x in d)); assert max(d)<=1'
```

## افزونهٔ بعدی — زنجیرهٔ mip، DDS و alpha یک‌بیتی

سه شکاف CPU-side ماژول برطرف شدند (پشتیبان‌های `-before-mips` در `backup/`):

- **`encodeBc1MipChain`**: زنجیرهٔ کامل از اندازهٔ پایه تا ۱×۱. هر سطح، box average بایتی روی footprint دقیق `[x*w/dw, (x+1)*w/dw)` است (بدون gamma/premultiply؛ در ابعاد فرد هیچ texelی حذف نمی‌شود؛ برای halving زوج همان 2×2 است). هر سطح جداگانه encode و به همان gate کیفیت پایبند است؛ در QualityRejected آمارِ اولین سطحِ ردشده گزارش و کل خروجی دست‌نخورده می‌ماند.
- **`encodeBc1PunchThrough`**: حالت DXT1 با color0 ≤ color1 و alpha یک‌بیتی. texel با alpha کمتر از `alphaThreshold` شفاف (selector 3) است؛ بلوک دارای texel شفاف در حالت punch-through و بلوک تماماً opaque در حالت معمولی encode می‌شود (خروجی با `encodeBc1Opaque` برای ورودی opaque یکسان است). آمار کیفیت فقط خطای RGB texelهای opaque را می‌شمرد؛ alpha طبقه‌بندی سخت است نه تخمین خطا. زنجیرهٔ mip برای punch-through هنوز نیست.
- **`writeBc1Dds`**: فایل DDS کامل در حافظه (header 128 بایتی legacy با FourCC DXT1 و payload زنجیره)؛ اعتبارسنجی ابعاد و اندازهٔ payload هر سطح، بدون هیچ ادعای قابلیت GPU.

### آزمون‌ها و اعتبارسنجی مستقل

- `bc1_`: **۱۴/۱۴** (۶ قبلی بدون تغییر رفتار + ۸ جدید: ساختار زنجیره و برابری سطح پایه با encode مستقیم، فرمول box و پوشش ابعاد فرد، gate چندسطحی، بودجه/ورودی نامعتبر، حالت‌های punch-through و طبقه‌بندی threshold، برابری با encoder معمولی، آمار opaque-only، round-trip DDS و زنجیره‌های خراب). ASan/UBSan/leak: **۱۴/۱۴**؛ suite کامل: **۱۱۳۹/۱۱۳۹** با ۹ SKIP.
- decoder مستقل ImageMagick 6.9 (بدون استفاده از کد encoder): `interop.dds` و `mips.dds` سطح بالایی **byte-identical** با خروجی مورد انتظار؛ `punch.dds` با **صفر اختلاف** در alpha و RGB نسبت به `punch.rgba` decode شد. همچنین header دستی قدیمی و `writeBc1Dds` برای همان ورودی byte-identical‌اند. این‌ها decode نرم‌افزاری x86-64 هستند، نه GPU.

### Benchmark افزوده (256×256، ۱۲ نمونه پس از ۲ گرم‌کردن)

| مسیر | نتیجه | median/max |
|---|---|---|
| mip chain گرادیان | ۹ سطح، ۴۳۷۰۴ بایت (سطح پایه MSE ۱٫۶۲۵) | 14.698 / 22.676 ms |
| punch-through checker | ۳۲۷۶۸ بایت، خطای RGB صفر (endpointهای دقیق) | 0.776 / 16.835 ms |

مسیرهای opaque قبلی بدون تغییر ماهوی ماندند. زمان‌ها فقط CPU میزبان‌اند. هنوز upload GPU، capability check، sRGB/linear، texture mutable، BC7/ETC2/ASTC و punch-through-mip نیست.

## افزونهٔ بعدی — زنجیرهٔ mip برای punch-through

پشتیبان‌های `-before-punch-mip` در `backup/`. شکاف ثبت‌شدهٔ «mip chain برای punch-through» برطرف شد:

- **`encodeBc1PunchThroughMipChain`** (`Engine/Graphics/include/kimia/Bc1.h`): زنجیرهٔ کامل با همان تعداد سطح، بودجه و قواعد transactional مثل `encodeBc1MipChain`، ولی هر سطح با قواعد `encodeBc1PunchThrough` کد می‌شود و آلفا در هر سطح دوباره با `alphaThreshold` طبقه‌بندی می‌شود. downsample با زنجیرهٔ opaque فرق دارد: RGB با وزن آلفای source (premultiplied box) و آلفا به‌صورت خطی میانگین می‌گیرند (half-up روی footprint دقیق)؛ اگر وزن‌های آلفا صفر شوند RGB به box بدون وزن برمی‌گردد. ورودی ۳ کاناله (یا RGBA با آلفای یکنواخت) **بایت‌به‌بایت با زنجیرهٔ opaque یکسان** است (در تست parity ثبت شد). هیچ آگاهی gamma نیست؛ با mip سمت driver ممکن است متفاوت باشد.
- **کانتینر DDS**: نیاز به تغییر نداشت — در DXT1 قدیمی، حالت opaque/punch-through per-block در payload است و header نمی‌تواند فرق بگذارد (بیت DDPF_ALPHAPIXELS از قبل همیشه در هدر هست). punch chain با همان `writeBc1Dds` نوشته می‌شود؛ هیچ GPU capability ای implied نیست.

### آزمون‌ها

- `bc1_`: **۱۹/۱۹** (۱۴ قبلی + ۵ جدید: ساختار زنجیره و برابری سطح ۰ با encode تک‌سطحی، box وزن‌دار آلفا (جلوگیری از نشت رنگ texel شفاف — مرجع ساده red≈128 می‌دهد، خروجی ≤8) و میانگین‌گیری چندسطحه، re-threshold با مرز دقیق 64/65 و 128/129 (semantics «alpha < threshold → شفاف» و rounding half-up)، parity بایتی با زنجیرهٔ opaque برای ورودی opaque و ۳ کاناله، و gate/budget/transactional شامل ورودی کاملاً شفاف). ASan/UBSan/leak: **۱۹/۱۹**. suite کامل: **۱۱۵۷/۱۱۵۷** با ۹ SKIP.

### Benchmark زنجیرهٔ punch-through (`punch-mip-benchmark.cpp` — حلقهٔ 1024×1024 با ~۲۵٪ ناحیهٔ شفاف)

median **125.761 / 123.076 ms** (دو اجرا؛ آمار بلوک‌ها در هر دو یکسان — encoder قطعی است). ۱۱ سطح (1024…1)، payload کل 699064 بایت (DDS با هدر: 699192). بلوک‌های punch-through در هر سطح: 39704 → 10016 → 2556 → 664 → 188 → 56 → 16 → 4 → 1 → 1 → 1 (طبقه‌بندی شفاف تا عمیق‌ترین سطح زنده می‌ماند). کیفیت پایه با gate آزاد (mse 2359.122، max channel 234) فقط اندازه‌گیری است نه قبول — بافت نویزی عمداً فشرده‌سازی سخت دارد. همه نمونه‌ها مصنوعی و زمان‌ها فقط CPU میزبان sandbox است.

## منابع و کار باقی‌مانده

- مشخصات Khronos [EXT_texture_compression_s3tc](https://registry.khronos.org/OpenGL/extensions/EXT/EXT_texture_compression_s3tc.txt) قالب‌ها، بلوک‌ها، تفاوت RGB/RGBA و محدودیت‌های extension را توضیح می‌دهد. خود متن دربارهٔ مسائل IP و تفاوت مجوز پشتیبانی Direct3D و OpenGL هشدار دارد؛ این گزارش ادعای مجوز حقوقی برای همهٔ سناریوهای توزیع نمی‌کند.
- مستند Microsoft [Block Compression](https://learn.microsoft.com/en-us/windows/win32/direct3d10/d3d10-graphics-programming-guide-resources-block-compression) ساختار BC و هزینهٔ کیفیت را توصیف می‌کند؛ مستند [CheckFormatSupport](https://learn.microsoft.com/en-us/windows/win32/api/d3d11/nf-d3d11-id3d11device-checkformatsupport) query واقعی D3D11 را توضیح می‌دهد. صرف فرمت یا نام GPU اثبات پشتیبانی عملی نیست.
- برای ادغام واقعی: query و آزمون قابلیت و ابعاد هر backend، fallback درست، اندازه‌گیری کیفیت با تصاویر واقعی و در passهای shader، sRGB/linear، تولید/فیلتر mip سمت GPU (زنجیره‌های فعلی CPU‌اند و با فیلتر driver ممکن است متفاوت باشند)، به‌روزرسانی بافت mutable، بودجه و lifetime، و benchmark حافظه/زمان روی Windows/D3D11 و Android/GLES. BC1 روی Android به معنی پشتیبانی ETC/ASTC نیست؛ این دو قالب در این مرحله پیاده‌سازی نشده‌اند. هیچ Windows، Android، GL/GLES یا GPU واقعی برای این کد آزموده نشده است.
- باقی‌مانده‌های codec: BC7/ETC2/ASTC (پیاده‌سازی نشده)، mip برای حالت‌های خاص BC7 اگر روزی بیاید، و upload GPU. از پنج بهینه‌سازی مصوب، LOD (تخت + clustering + چندسطحی + cache) با `KIMIA_SOFTWARE_LOD=distance` و culling با `KIMIA_SOFTWARE_CULLING` در capture نرم‌افزاری integrate شده‌اند، Frustum و Job System مسیر اختیاری دارند و adaptive در `adaptive-quality/REPORT.md` ثبت است؛ پس از این‌ها مراحل image pipeline، character، hair، mesh و battleground طبق ترتیب مصوب ادامه دارند.
