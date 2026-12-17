# گزارش مرحلهٔ کیفیت تصویر: supersampling رندر نرم‌افزاری

## دامنه و نتیجه

این مرحله کل `imagejob.md` را تکمیل نمی‌کند. یک مسیر **اختیاری** ۲ برابر در هر محور (چهار نمونهٔ رندر نرم‌افزاری برای هر پیکسل خروجی) به API موتور اضافه شده است. هنوز هیچ تنظیمات کاربر، برنامهٔ بازی یا backend دیگری آن را فراخوانی نمی‌کند؛ بنابراین تصویر پیش‌فرض و رفتار فعلی بازی تغییر نکرده است. این روش SSAA نرم‌افزاری است، نه MSAA، FXAA، FSR، GSR یا فناوری فروشنده‌ای دیگر.

`renderSoftwareSupersampled2x` در `Engine/Renderer/include/kimia/SoftwareQuality.h` صحنه را با ابعاد دو برابر توسط رندرر واقعی CPU رندر می‌کند، سپس بلوک ۲×۲ را پس از decode از sRGB در فضای display-linear میانگین می‌گیرد و دوباره encode می‌کند. این resolve بعد از tone mapping و compositing نرم‌افزاری اتفاق می‌افتد؛ resolve خطی HDR پیش از tone mapping نیست. برای شارپ ماندن متن باید UI پس از آن رسم شود. این مسیر چهار برابر پیکسل برای rasterization و همچنین زمان و حافظهٔ اضافه مصرف می‌کند؛ کارایی آن روی گوشی سنجیده نشده است.

ابعاد خروجی ۱ تا ۴۰۹۶ در هر محور است. فراخواننده بودجهٔ بافرهای پیکسلی را تعیین می‌کند؛ برآورد محافظه‌کارانه، بافر RGB و depth در ابعاد بزرگ و RGB خروجی را حساب می‌کند، نه کل حافظهٔ scene یا overhead تخصیص‌دهنده. ورودی نامعتبر، کمبود بودجه و شکست تخصیص خطا می‌دهند و خروجی را دست‌نخورده می‌گذارند. fallback به رندر native خودکار نیست و باید صریحاً توسط فراخواننده انجام شود.

فایل‌ها: `Engine/Renderer/include/kimia/SoftwareQuality.h`، `Engine/Renderer/src/SoftwareQuality.cpp` و `Tests/src/SoftwareQualityTests.cpp` جدیدند. `CMakeLists.txt` آن‌ها را به targetهای مربوط اضافه می‌کند و گزینهٔ `KIMIA_TEST_ASSET_DIR` را برای هدایت assetهای تولیدشده به پوشهٔ آزمون اضافه می‌کند. مقدار پیش‌فرض آن همچنان مسیر قبلی `Tests/assets` است؛ برای جداسازی حتماً مسیر متفاوت و موجود به CMake بدهید.

## آزمون‌های اجراشده

- پیکربندی و ساخت واقعی target `kimia_tests`، Linux x86-64، GCC 12.2، CMake 3.31.6، Ninja 1.11.1، Release، SDL2 خاموش و test assetهای نوبت دوم در `.local/imagejob-fixtures`: موفق.
- فیلتر `software_`: **۱۶ از ۱۶ موفق**؛ شامل چهار تست جدید SSAA و دوازده تست قبلی رندرر نرم‌افزاری.
- فیلتر `image_enlarge`: **۷ از ۷ موفق** برای ابزار اضافه‌شده در مرحلهٔ قبلی.
- فیلترهای `display_pipeline` و `pbr_cook`: هر کدام **۱ از ۱ موفق**، پیش از اضافه‌شدن تست چهارم SSAA.
- کامپایل مستقل رندرر نرم‌افزاری و تست‌های جدید با هشدارهای strict و ASan/UBSan و leak detection: **۴ از ۴ موفق** در این اجرا.
- تست SSAA یک مثلث واقعی را رندر و تمام پیکسل‌های خروجی را با resolve مستقل رندر ۲× مقایسه می‌کند؛ همچنین لبهٔ ترکیبی، رنگ زمینه، رد ابعاد و بودجه، حفظ خروجی در خطا، شفافیت و دو فریم متفاوت بدون history بررسی شده‌اند. این‌ها مقایسهٔ بصری، benchmark یا آزمون واقعی GPU نیستند.
- کل مجموعهٔ تست، benchmark، ارزیابی تصویری انسانی، Windows، Android، GPU و APK اجرا نشده‌اند. مجوز، ادغام و تأیید هیچ SDK فروشنده‌ای تکمیل نشده است.

نمونهٔ بازتولید با CMake/Ninja نصب‌شده در محیط آزمایشی، از ریشهٔ مخزن:

```sh
mkdir -p .local/imagejob-fixtures
cp -a Tests/assets/. .local/imagejob-fixtures/
cmake -S . -B .local/imagejob-build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DKIMIA_ENABLE_SDL2=OFF \
  -DKIMIA_BUILD_TOOLS=OFF -DKIMIA_BUILD_TESTS=ON \
  -DKIMIA_TEST_ASSET_DIR="$PWD/.local/imagejob-fixtures"
cmake --build .local/imagejob-build --target kimia_tests -j 4
.local/imagejob-build/bin/kimia_tests software_
.local/imagejob-build/bin/kimia_tests image_enlarge
```

ابزارهای ساخت فقط زیر `.local/imagejob-toolchain` نصب شدند، نه در سیستم؛ wheelهای PyPI با نسخهٔ مشخص در `.local/imagejob-toolchain-download` بودند. SHA-256 فایل cmake: `1c8b05df0602365da91ee6a3336fe57525b137706c4ab5675498f662ae1dbcec` و ninja: `a27e78ca71316c8654965ee94b286a98c83877bfebe2607db96897bbfe458af0`؛ این‌ها checksum مشاهده‌شده‌اند، نه تأیید مستقل اصالت. هیچ SDK گرافیکی دانلود نشد.

## حادثهٔ مسیر asset و حفظ کار

در اولین ساخت، پیش از اینکه مسیر مولد asset بررسی و جدا شود، target موجود `kimia_generate_assets` پنج فایل زیر را در پوشهٔ منبع بازنویسی کرد: `Tests/assets/tone.wav`، `2x3.png`، `2x2.jpg`، `cube.obj` و `quad.obj`. هر پنج مورد طبق `Tests/assets/.gitignore` توسط Git نادیده گرفته می‌شوند؛ برای محتواهای پیشین آن‌ها پشتیبان قبل از این اجرا نداریم و نمی‌توان تأیید کرد که قبلاً متفاوت نبوده‌اند. ساخت متوقف شد؛ بازگردانی حدسی انجام نشد. سپس مسیر قابل تنظیم اضافه و پیکربندی دوم با پوشهٔ مجزا تأیید شد. فایل `Tests/assets/skinned_materials.fbx` پیش‌موجود و untracked دست‌نخورده باقی ماند.

از `CMakeLists.txt` پیش از تغییرات این مرحله در `WorkshopTrials/imagejob/software-ssaa/backup/` کپی گرفته شد؛ این snapshot تغییرات مرحلهٔ قبلی را هم دارد. برای بازگشت گزینشی، ابتدا کارهای احتمالی جدید را بررسی و فقط خطوط افزوده‌شدهٔ همین مرحله را حذف کنید؛ snapshot را بدون بررسی روی فایل جاری کپی نکنید. هیچ commit یا push انجام نشد.

## ادامهٔ ضروری

تکمیل ممیزی نسخه‌دار، مجوز و محدودیت API/دستگاه برای همهٔ روش‌های درخواستی؛ طراحی targetهای واقعی، تنظیمات، capability negotiation و fallback؛ طراحی temporal input، history و reset؛ پیاده‌سازی و آزمون روش‌های واقعی و ادغام‌های مجاز هر backend؛ ارزیابی تصویری و عملکردی و آزمون واقعی Windows/Android. تا انجام و تأیید آن‌ها ادعای تکمیل کیفیت تصویر یا پشتیبانی فروشندگان مجاز نیست.
