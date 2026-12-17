# رندر

مسیرهای رندر KIMIA و خط لولهٔ رنگ مشترک میان آن‌ها.

---

## مسیرها

| مسیر | کجا | وضعیت |
| --- | --- | --- |
| GL 3.3 Core | دسکتاپ (dlopen + EGL) | اصلی |
| GLES 3.0 | اندروید (EGL window surface) | اصلی APK |
| WebGL2 | مرورگر (Emscripten) | اصلی وب |
| D3D11 | Windows PC | اصلی PC |
| رسترایزر نرم‌افزاری | مسیر CPU در کد | fallback در مسیرهای متصل؛ اجرا و منابع روی دستگاه باید آزموده شوند |

همهٔ مسیرها یک `RenderScene` می‌گیرند و یک تصویر می‌دهند، و **ریاضیِ رنگ** را از یک منبع می‌خوانند: `Pbr.h` برای Cook–Torrance و `acesToneMap` + `srgbEncode` برای خط لولهٔ نمایش.

> **این را با «تصویر یکسان» اشتباه نگیر.** ادعای «فریم در همهٔ backendها بیت‌به‌بیت یکسان است» در این درخت اندازه‌گیری نشده — هیچ تستی فریم GL را پیکسل‌به‌پیکسل با فریم نرم‌افزاری مقایسه نمی‌کند — و دو تفاوتِ ساختاری هم در کد دیده می‌شود: رستر نرم‌افزاری **flat** سایه می‌زند (نرمالِ وجه، یک نمونهٔ BRDF در مرکزِ مثلث) و سایهٔ PCF ندارد، در حالی که GL/GLES3/WebGL2 نرمال را هر پیکسل می‌خوانند و shadow map دارند. پس «هم‌فرمول» بله، «هم‌پیکسل» نه؛ اگر روزی ادعای پیکسلی لازم شد، اول `captureImage` دو مسیر را روی یک صحنه بنویس و مقایسه‌اش را به `Tests/src/RendererTests.cpp` اضافه کن.

## مدل نوری

- **PBR Cook-Torrance**: roughness/metallic هر جسم، با Fresnel شلیک برای دی‌الکتریک و فلز.
- **نور جهت‌دار** (key light) + سقف **۸ نور نقطه‌ای** (`PointLight`: مکان، رنگ، شعاع افت).
- **سایه**: shadow map با PCF در GL/GLES3/WebGL2.
- **تون‌مپ فیلمی + sRGB** دقیق: `Shaders.cpp` همان `acesToneMap`/`srgbEncode` را که نرم‌افزاری صدا می‌زند آینه می‌کند (فرمول مشترک، نه خروجِ تأییدشدهٔ پیکسل‌به‌پیکسل — یادداشتِ بالا).
- مه و فاصلهٔ محو.

## ساختار

| فایل | نقش |
| --- | --- |
| `Renderer` | حالت GL؛ `initialize/render/captureImage/shutdown` |
| `renderSoftware` | رسترایزر CPU: z-buffer، درون‌یابی پرسپکتیو-صحیحِ UV، برش مثلث در برابر near، **Cook–Torrance** (نه Lambert) با flat shading در مرکز هر مثلث؛ بدون shadow map |
| `GLFunctions` | لودر توابع GL بدون هدر؛ روی اندروید `dlopen("libGLESv3.so")` |
| `EGLContext` | کانتکست: `create` (pbuffer) و `createWindow` (سطح پنجرهٔ اندروید) + `swapBuffers` |
| `Shaders` | یک بدنهٔ شیدر، `#version 330 core` روی دسکتاپ و `#version 300 es` روی Emscripten/اندروید |

## فونت بیت‌مپ و HUD

`kimia::font` (در `Engine/Graphics/BitmapFont.h`) فونت ۵×۷ داخلی برای ASCII ۳۲…۱۲۶ است — بدون فایل فونت. ابزارها: `textWidth`، `drawText`، `fillRect` (پس‌زمینهٔ نیمه‌شفاف)، `drawBar` (نوار قدرت/جان).

HUD روی خودِ فریم کشیده می‌شود (پیش از کدگذاری/ارسال) و از همان `kimia::font` می‌خواند، پس متنِ GL و نرم‌افزاری و APK یکی است — «یک‌شکلِ پیکسلی» نه، به همان دلیلِ یادداشتِ بالا.

---

## نرم‌افزاری — مسیر جایگزین

رسترایزر CPU به GPU یا درایور GL وابسته نیست؛ وجود کد، اجرای موفق روی همهٔ دستگاه‌ها یا کافی‌بودن حافظه و سرعت را تضمین نمی‌کند. ویژگی‌ها:

- z-buffer با عمق پرسپکتیو-صحیح (`clipZ/clipW` جداگانه درون‌یابی می‌شوند)
- حذف سطح پشتی با نرمال جهان
- برش مثلث در برابر صفحهٔ near (Sutherland–Hodgman) — زمینِ بزرگ که دوربین داخلش است درست رسم می‌شود
- سقف تصویر ۸۱۹۲²

---

## تست

`Tests/src/RendererTests.cpp`: رنگ پیکسل وجه جلو، پاک‌سازی دقیق، حذف سطح پشتی، ردّ اندازهٔ نامعتبر، و مسیر GL (در نبود EGL تمیز skip می‌شود).

---

## SSAA آزمایشی برای تصویر نرم‌افزاری World

با تنظیم متغیر محیطی `KIMIA_SOFTWARE_AA=ssaa2x` پیش از اجرای `kimia_world`، فقط اگر تصویر خروجی World از رسترایزر CPU گرفته شود، صحنه با دو برابر عرض و ارتفاع رسم و به اندازهٔ خروجی resolve می‌شود. تنظیم پیش‌فرض هیچ تغییری ندارد و این گزینه نه مسیر D3D11 پنجره و نه capture مسیر GL را ارتقا نمی‌دهد؛ برای capture GL، لاگ صریحاً می‌گوید درخواست غیرفعال است. HUD پس از resolve کشیده می‌شود. این قابلیت فعلاً به APK Android یا WebGL متصل نیست.

برآورد بافرهای پیکسلی در World به ۲۵۶ MiB محدود شده است؛ اگر SSAA از بودجه عبور کند، به native نرم‌افزاری برمی‌گردد و دلیل را لاگ می‌کند. بودجه شامل تمام مصرف حافظهٔ scene و allocator نیست. resolve پس از tone mapping در display-linear انجام می‌شود، نه در HDR؛ SSAA جای MSAA، FXAA یا SDK فروشندگان نیست و می‌تواند بسیار پرهزینه باشد. معیارهای آزمایش و محدودیت‌ها: `WorkshopTrials/imagejob/quality-policy/REPORT.md`.

گزینهٔ آزمایشی جداگانهٔ `KIMIA_SOFTWARE_AA=auto` فقط کیفیت capture نرم‌افزاری را بین native و SSAA تغییر می‌دهد. از native شروع می‌کند، از زمان واقعی raster/resolve و بودجهٔ فریم استفاده می‌کند، و برای نمونه‌های سریع/کند و تلاش مجدد hysteresis و backoff دارد. زمان ساخت صحنه، JPEG، GPU، باتری و دما را اندازه نمی‌گیرد و تضمین FPS یا کیفیت پایدار نیست؛ آزمون headless هنوز تغییر مکرر حالت را نشان داد. هنگام capture از GL غیرفعال است و در D3D11، Android و WebGL آزموده یا یکپارچه نشده است. استفاده نکردن از متغیر، مسیر پیش‌فرض قبلی را حفظ می‌کند؛ `ssaa2x` نیز انتخاب دستی قبلی است. جزئیات: `WorkshopTrials/performance/adaptive-quality/REPORT.md`.

## Culling و LOD نرم‌افزاری در World capture

دو متغیر opt-in دیگر فقط مسیر capture نرم‌افزاری (`renderSoftwareWithQuality`) را تغییر می‌دهند؛ مسیر GL هرگز فیلتر یا LOD نمی‌گیرد و پیام «requested but inactive on GL capture (…)» با برچسب ترکیبی صادقانهٔ قابلیت‌ها چاپ می‌شود. هر سه ویژگی (AA/adaptive، culling، LOD) با هم ترکیب می‌شوند و ساختار state پسوندهای `(culling=side|parallel)` و `(lod=distance)` را نشان می‌دهد.

- `KIMIA_SOFTWARE_CULLING=off|side|parallel` — culling نرم‌افزاری پیش از render با `filterSoftwareSceneSideCulling` (سری یا `JobSystem` همگام، بدون detach؛ `parallel` بدون هستهٔ کارگر رد می‌شود). `side` فقط جسم‌های قطعاً بیرون را حذف می‌کند (sphere از هشت گوشهٔ AABB مدل-فضا در world؛ face-orientation در تصمیم دخیل نیست) و جسم‌های نامشخص می‌مانند. `renderSoftwareWithQuality` با `SoftwareCullingMode`/`SoftwareQualityStatus` همان فیلتر را داخل quality path هم دارد. جزئیات و benchmark ادغام: `WorkshopTrials/performance/software-culling/REPORT.md`.
- `KIMIA_SOFTWARE_LOD=off|distance` — LOD فاصله‌محور با `MeshLodCache` (cellSize پایهٔ ۰٫۰۸، factor ۲، حداکثر ۳ سطح اضافی، `errorSlope` ۰٫۰۱): فاصلهٔ هر جسم از `scene.cameraPosition` (translation مدل) و درشت‌ترین سطحِ `positionErrorBound ≤ slope × distance` جایگزین `object.mesh` فریم می‌شود؛ سطح ۰ خود mesh اصلی و fail-safe همیشه source است. bound هندسی است نه تضمین تصویری؛ کش نامحدود و thread-safe نیست. جزئیات و benchmark ادغام: `WorkshopTrials/performance/mesh-lod/REPORT.md`.
