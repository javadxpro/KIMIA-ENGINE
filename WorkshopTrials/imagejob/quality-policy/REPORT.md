# گزارش توسعهٔ کیفیت تصویر: انتخاب واقعی و ادغام در World

## تغییرات

- `SoftwareQuality.h/.cpp`: قرارداد محدود و مستقل **فقط برای رندر نرم‌افزاری** اضافه شد. درخواست Native یا SSAA 2x، اجازهٔ fallback، بودجهٔ بافر، حالت واقعاً اجراشده و علت fallback/شکست تفکیک می‌شوند. مقدار نامعتبر به‌عنوان قابلیت پشتیبانی‌شده معرفی نمی‌شود؛ شکست خروجی قبلی را دست‌نخورده می‌گذارد. history و SDK فروشنده‌ای وجود ندارد.
- `Examples/WorldEditorApp.cpp`: با `KIMIA_SOFTWARE_AA=ssaa2x` تصویر نرم‌افزاری World از قرارداد فوق استفاده می‌کند. پیش‌فرض همچنان مسیر قبلی است؛ CLI اصلی و فرمت‌ها تغییر نکردند. انتخاب روی capture GL غیرفعال و در لاگ مشخص است. رندر مستقیم پنجرهٔ D3D11 تحت تأثیر این گزینه نیست؛ HUD پس از resolve رسم می‌شود. در صورت کمبود بودجه، حالت واقعی و علت fallback لاگ می‌شود. سقف برنامه برای برآورد بافرهای رنگ/عمق ۲۵۶ MiB است، نه کل حافظهٔ برنامه.
- برای نواحی یکنواخت، resolve بدون اجرای تابع انتقال رنگ مقدار ثابت را مستقیماً حفظ می‌کند. این بهینه‌سازی همچنان در لبه‌های غیرثابت، میانگین display-linear را حساب می‌کند. این روش SSAA نرم‌افزاری بعد از tone map است، نه MSAA، FXAA، FSR، DLSS یا HDR resolve.
- `Documentation/Rendering.md`: نحوهٔ فعال‌سازی و محدودیت‌ها ثبت شد و ادعای تضمین فراگیر مسیر CPU اصلاح شد.
- `CMakeLists.txt`: امکان تنظیم مسیر scratch آزمون به نام `KIMIA_TEST_SCRATCH_DIR` اضافه شد؛ مقدار پیش‌فرض قبلی حفظ شده است. گزینهٔ قبلی `KIMIA_TEST_ASSET_DIR` باید برای ساخت ایزوله تنظیم شود.

## آزمون‌های اجراشده

- Linux x86-64، GCC 12.2، CMake 3.31.6، Ninja 1.11.1، Release و SDL خاموش: ساخت `kimia_world_app` و `kimia_tests` موفق. assetهای ساخت در پوشهٔ `.local` بودند.
- فیلتر `software_`: **۲۱/۲۱**؛ `image_enlarge`: **۷/۷**؛ `display_pipeline` و `pbr_cook` هر کدام **۱/۱**. شامل آزمایش انتخاب واقعی، fallback مجاز/غیرمجاز، رد بودجه/ابعاد/حالت ناشناخته، حفظ خروجی در خطا، همهٔ ۲۵۶ مقدار یکنواخت sRGB، شفافیت و فریم‌های متفاوت است.
- ساخت مستقل با ASan/UBSan، leak detection و هشدارهای strict: **۹/۹** تست این ماژول موفق، در همین اجرا.
- آزمون واقعی برنامه با `EGL_PLATFORM=invalid`، تصویر نرم‌افزاری ۱۶۰×۱۲۰ و SSAA opt-in: لاگ `software SSAA 2x active`؛ HTTP محافظت‌شده `frame.jpg` پاسخ ۲۰۰ و JPEG با ابعاد ۱۶۰×۱۲۰ داد. درخواست بدون authorization پاسخ ۴۰۱ داد. این آزمایش GPU یا Android نیست. برنامه و سرورهای آزمایشی متوقف شدند.
- همان برنامه در ۲۴۰۰×۲۴۰۰ با بودجهٔ ۲۵۶ MiB: لاگ `native fallback: supersampling pixel buffers exceed budget` و دریافت JPEG موفق. علت و حالت واقعی صرفاً از روی درخواست فرض نشده‌اند.
- آزمایش عددی یک مثلث ثابت در ۳۲×۳۲ در برابر مرجع ۸× همان rasterizer، MSE در display-linear: native `0.001194030`، SSAA `0.000658641`. فقط شاهدی برای این صحنه و این مرجع است؛ اندازه‌گیری ادراکی جامع یا HDR نیست.
- تست‌های موجود با فیلترهای `renderer_draws_a_texture`, `renderer_texture_is_`, `renderer_survives_a_texture`: جمعاً **۴/۴** موفق. تست `egl_context_graceful_without_driver`: **۱/۱**. دو تست GL به‌علت نبود EGL با `SKIP` بازگشتند؛ شمارندهٔ harness آن‌ها را pass می‌شمارد، اما GL واقعاً تست نشد.
- `git diff --check`: در طول کار موفق؛ هیچ commit/push انجام نشد.

### آزمون کامل مجموعه

اجرای نخست از پوشهٔ مجزا بدون کپی assetهای نسبی، خطاهای متعدد مربوط به فایل‌های پیدا‌نشده گزارش کرد و با exit 139 / segmentation fault متوقف شد. ارتباط crash با نبود asset ثابت نشده است و این اجرا **موفق نبوده**. لاگ `suite.log` در `.local/imagejob-run` است.

برای تلاش دوم، assetها، Worlds و Profiles به محیط آزمایش مجزا کپی و scratch جدا تنظیم شد. اجرا با خروجی **۱۰۷۹/۱۰۷۹ tests passed** و exit 0 پایان یافت؛ harness موارد skip را هم pass می‌شمارد. در لاگ **۹ پیام SKIP** دیده شد: دو مورد نبود فیلم Branding، سه مورد نبود EGL/GL، دو مورد متغیر اختیاری IFS برای انیمیشن و actions، یک مورد تنظیم‌نشدن asset پای FBX و یک مورد نبود IFS materials. بنابراین این اعداد اثبات اجرای آن سناریوها نیستند. لاگ دوم `.local/imagejob-regression/suite.log` است.

برای بازتولید، از مسیرهای آزمایشی تازه استفاده کنید تا تست‌ها دادهٔ قبلی را پاک یا بازنویسی نکنند. پوشهٔ مقصد را پیش از اجرا بررسی کنید؛ دستور زیر به‌صورت نمونه مسیر `repro` را در نظر می‌گیرد:

```sh
mkdir -p .local/repro/{Tests,runtime,tmp}
chmod 700 .local/repro/runtime
cp -a Tests/assets .local/repro/Tests/
cp -a assets Worlds Profiles .local/repro/
cmake -S . -B .local/repro-build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DKIMIA_ENABLE_SDL2=OFF -DKIMIA_BUILD_TOOLS=OFF -DKIMIA_BUILD_TESTS=ON \
  -DKIMIA_TEST_ASSET_DIR="$PWD/.local/repro/Tests/assets" \
  -DKIMIA_TEST_SCRATCH_DIR="$PWD/.local/repro/scratch"
cmake --build .local/repro-build --target kimia_tests -j 4
(cd .local/repro && TMPDIR="$PWD/tmp" XDG_RUNTIME_DIR="$PWD/runtime" \
  EGL_PLATFORM=invalid ../repro-build/bin/kimia_tests)
```

این دستور عمداً GL را فعال نمی‌کند و GPU را آزمون نمی‌کند. برخی تست‌ها مسیرهای منبع را صرفاً برای خواندن از مقادیر کامپایل‌شده استفاده می‌کنند.

## هزینهٔ CPU (صرفاً یک اندازه‌گیری آزمایشی)

`benchmark.cpp` در همین پوشه یک مثلث ثابت را بدون UI، JPEG، GPU یا شبکه روی Linux x86-64، پردازندهٔ گزارش‌شده `Intel Xeon Processor @ 2.60GHz`، GCC `-O3`، ۳ warmup و ۱۵ نمونه اجرا کرد. سیستم اشتراکی است؛ maxها نوسان زمانی بالایی دارند و نتیجه برای گوشی یا صحنهٔ واقعی تعمیم‌پذیر نیست.

| خروجی | پیش از fast path: میانهٔ native / SSAA | پس از fast path: میانهٔ native / SSAA | max پس از fast path |
| --- | --- | --- | --- |
| 320×180 | 0.085 / 16.847 ms | 0.083 / 0.701 ms | native 16.177، SSAA 16.683 ms |
| 640×360 | 0.379 / 92.222 ms | 0.387 / 15.249 ms | native 12.695، SSAA 19.200 ms |

این صحنه بخش وسیع یکنواخت دارد و بنابراین بهینه‌سازی به‌طور خاص از آن سود می‌برد؛ بدون آزمون صحنه‌های بافت‌دار و سخت‌افزار هدف، این اعداد تخمین عمومی نیستند. بازتولید:

```sh
c++ -std=c++17 -O3 -DNDEBUG -Wall -Wextra -Wpedantic -Wshadow -Wconversion \
  -Wsign-conversion -Wdouble-promotion -Werror -IEngine/Core/include \
  -IEngine/Math/include -IEngine/Graphics/include -IEngine/Renderer/include \
  Engine/Renderer/src/SoftwareRenderer.cpp Engine/Renderer/src/SoftwareQuality.cpp \
  WorkshopTrials/imagejob/quality-policy/benchmark.cpp -o .local/imagejob-tests/software_quality_benchmark
.local/imagejob-tests/software_quality_benchmark
```

## تکمیل جزئی تحقیق نسخه‌دار فروشندگان

هیچ SDK دانلود یا ادغام نشده و این تحقیق هنوز ماتریس کامل پلتفرم/مجوز/سخت‌افزار نیست.

- [FSR 1.0.2 رسمی AMD](https://github.com/GPUOpen-Effects/FidelityFX-FSR/tree/a21ffb8f6c13233ba336352bdff293894c706575)، commit `a21ffb8f6c13233ba336352bdff293894c706575`: منبع shader و مجوز MIT با شرط حفظ اخطار در مخزن آمده؛ نمونهٔ آن DX12/Vulkan است. این به‌تنهایی پشتیبانی GLES یا ادغام KIMIA را ثابت نمی‌کند.
- [NVIDIA Streamline 2.14.16](https://github.com/NVIDIA-RTX/Streamline/tree/v2.14.16)، tag dereference به commit `625db07d4bca5abc67d781c42af7e7fb0761f1b6`: راهنمای رسمی [DLSS](https://github.com/NVIDIA-RTX/Streamline/blob/v2.14.16/docs/ProgrammingGuideDLSS.md) ورودی رنگ، عمق و motion را لازم می‌داند و header همان نسخه `eDLAA` دارد. مثال راهنما D3D11/D3D12 را ذکر می‌کند، اما پشتیبانی واقعی باید روی adapter/driver و API هدف query و آزمایش شود. وابستگی NGX به application ID NVIDIA طبق راهنما نیازمند بررسی دسترسی است.
- [DLSS Frame Generation](https://github.com/NVIDIA-RTX/Streamline/blob/v2.14.16/docs/ProgrammingGuideDLSS_G.md) در همین نسخه presentation/proxy، depth، motion، تصویر بدون HUD و Reflex را لازم می‌داند؛ guide، Windows 10 build 19041 و HWS را در بخش Windows ذکر می‌کند، و محدودیت‌های D3D12/Vulkan و قابلیت‌ها باید برای هر ترکیب جداگانه بررسی شوند. این integration در D3D11 فعلی موتور وجود ندارد.
- [DLSS Ray Reconstruction](https://github.com/NVIDIA-RTX/Streamline/blob/v2.14.16/docs/ProgrammingGuideDLSS_RR.md) ورودی ray-traced نویزی، albedo خطی، normal/roughness، motion و depth و دادهٔ انعکاس را توضیح می‌دهد؛ مسیر raster فعلی این قرارداد را فراهم نمی‌کند.
- مجوز اصلی [Streamline](https://github.com/NVIDIA-RTX/Streamline/blob/v2.14.16/license.txt) متن MIT دارد، اما README همان نسخه می‌گوید DLSS-G فقط binary از پیش ساخته است و binaryهای feature در release جدا هستند؛ وجود مجوز مخزن به معنی تأیید مجوز redistribution همهٔ DLLها یا کتابخانه‌های ثالث نیست. پیش از دریافت و توزیع، مجوزهای artifact جداگانه باید بررسی شوند.
- [Arm ASR generic 25.06](https://github.com/arm/accuracy-super-resolution-generic-library/tree/0501f490bd9946a2e1806b5363d7ab8a9a6a5e0a) commit `0501f490bd9946a2e1806b5363d7ab8a9a6a5e0a`: راهنمای نسخه می‌گوید backend آماده فقط Vulkan است؛ GLES 3.2 نیاز به مسیر یکپارچه‌سازی مناسب دارد. قرارداد motion از فریم فعلی به قبلی، jitter، depth و mask را توضیح می‌دهد. فایل `LICENSES/MIT.txt` متن MIT و شرط حفظ notice دارد؛ وابستگی‌ها و توزیع نهایی هنوز بررسی نشده‌اند.
- [Snapdragon GSR](https://github.com/SnapdragonGameStudios/snapdragon-gsr/tree/d926f074bcb9d714e179f1ce0fcb9ee2eeb5074e) commit `d926f074bcb9d714e179f1ce0fcb9ee2eeb5074e`: مخزن تاریخچهٔ 1.0.0، 1.1.0 و 2.0.0، GSR 1 مکانی و GSR 2 temporal را ثبت می‌کند. متن BSD-3-Clause توزیع source/binary را با شرایط notice و عدم endorsement مجاز می‌داند. tag نسخه‌ای در پاسخ API یافت نشد و انطباق دقیق هر فایل shader و شرایط API/GPU هنوز باید تأیید شود.
- [Intel XeSS 2.0.1](https://github.com/intel/xess/tree/f03bde3a73b22a85b39d9bc90ccbfcec2b97d611) commit `f03bde3a73b22a85b39d9bc90ccbfcec2b97d611`: [راهنمای SR نسخهٔ 2.0](https://github.com/intel/xess/blob/v2.0.1/doc/XeSS-SR%20Developer%20Guide%202.0%20English.pdf) برای Windows x64، DX11 را محدود به Intel Arc یا جدیدتر ذکر می‌کند؛ DX12 و Vulkan شرایط جداگانه دارند و SR به jitter، motion و depth نیاز دارد. [راهنمای FG نسخهٔ 1.1](https://github.com/intel/xess/blob/v2.0.1/doc/XeSS-FG%20Developer%20Guide%201.1%20English.pdf) DX12، GPU واجد XMX، driver حداقل 32.0.101.6252 و XeLL 1.1 یا جدیدتر را برای آن نسخه ذکر می‌کند. این محدودیت‌ها را به نسخه‌های بعدی تعمیم ندهید. متن license این نسخه توزیع binary بدون تغییر را با شرایط notice و دیگر قیود اجازه می‌دهد؛ مجوز third-party، هر artifact و امکان استفاده روی دستگاه هدف باید جداگانه بررسی شود.
- [FidelityFX SDK 2.4.0](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/tree/7539ae8b6568ad29ed78a753404351daf3b5cca7) commit `7539ae8b6568ad29ed78a753404351daf3b5cca7`: بررسی مجوز artifact، backend، API و سخت‌افزار تکمیلی باز است.

## حفظ کار و باقی‌مانده

پشتیبان نسخهٔ پیش از ویرایش هر فایل موجود در `WorkshopTrials/imagejob/quality-policy/backup/` قرار دارد. بازگردانی بدون بررسی تغییرات بعدی ممنوع؛ برای undo گزینشی patch همین مرحله را بررسی کنید. خطای مرحلهٔ قبل در بازنویسی پنج فایل تولیدی و نادیده‌گرفته‌شدهٔ `Tests/assets` در `WorkshopTrials/imagejob/software-ssaa/REPORT.md` ثبت شده؛ محتوای پیشین آن‌ها بدون پشتیبان قابل احراز نیست. در این مرحله مولد روی کپی آزمایشی هدایت شد.

پذیرش کامل `imagejob.md` هنوز محقق نشده: کیفیت/کارایی بصری گسترده، backend واقعی GPU، MSAA/SMAA/FXAA/TAA، قرارداد temporal، capability manager چند backend، SDKهای فروشندگان، frame generation، ray reconstruction، Windows و Android واقعی باقی مانده‌اند. ابزار CPU جدید جای این‌ها نیست.
