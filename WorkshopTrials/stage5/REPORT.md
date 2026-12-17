# گزارش کارگاه مستقل — مرحلهٔ پنجم

## جمع‌بندی و وضعیت پذیرش

**مرحلهٔ پنجم تکمیل نشده و پذیرش زنجیرهٔ Blender → FBX → KIMIA حاصل نشده است.** Blender مستقل در این محیط نصب و اجرا نشد؛ شخصیت جدید Blender، export آن، rig نرم و طبیعی و walk آن نیز ساخته و آزموده نشدند. کار انجام‌شده در این مرحله شناسایی و آزمایش یک ایراد مشخص bind در کپی مستقل موتور، رگرسیون کپی و یک ویدئوی تشخیصی از شخصیت قدیمی غیر Blender است. این نتایج مجوز یا پیشنهاد اعمال patch روی importer اصلی نیستند.

| شرط | وضعیت |
|---|---|
| اجرای واقعی Blender مستقل headless و کنترل Python | ناموفق؛ executable موجود نیست |
| شخصیت Blender با mesh، material، skeleton، bind معتبر و وزن‌دهی نرم؛ export FBX | انجام نشده |
| import و پخش walk همین شخصیت در KIMIA و تأیید بصری پیوستگی و مفاصل | انجام نشده |
| بررسی اختلاف bind cluster/rest و مقایسه با ufbx | در نمونه‌های مشخص انجام شد؛ اصلاح فقط آزمایشی |
| رگرسیون کپی اصلاح‌شده | KTests برابر ۳۲/۳۲، suite موتور ۹۲۳/۹۲۳ با skipهای داخلی؛ محدود به محیط و پوشش آزمون |

## محیط و محدودیت نصب

Linux x86_64، Debian 12، دو CPU، تقریباً ۳٫۸۵ GiB RAM، بدون swap و بدون display، `/dev/dri` و `/dev/snd`. Python 3.11.2، GCC 12.2، Git 2.39.5، CMake 3.31.10، Ninja 1.11.1، Node 22.22.3، FFmpeg 7.0.2 static؛ هدر ufbx داخل موتور نسخهٔ 0.23.0. ابزارهای جدید فقط در `.local` آزمایشی نصب شدند. نسخه‌های اجرایی برای همین اجرا هستند، نه تضمین پشتیبانی روی دستگاه دیگر.

دانلود AppImage از مسیر بررسی‌شده به EOF خورد و دسترسی به `deb.debian.org` با SSL_ERROR_SYSCALL شکست خورد. نصب آزمایشی wheel رسمی Python با نسخهٔ `bpy==4.2.23` مستقل انجام شد اما به علت نبود کتابخانه‌های X/GL حتی import نشد؛ هشت کتابخانهٔ گم‌شده و traceback در [`results/blender-environment.log`](results/blender-environment.log) هستند. مهم‌تر اینکه **حتی import موفق bpy هم جایگزین اجرای برنامهٔ مستقل Blender نیست**. از mirrorها یا binaryهای نامطمئن برای دور زدن محدودیت استفاده نشده است. GPU، رابط گرافیکی و پخش صوت آزموده نشدند.

## مسئلهٔ bind و آزمایش مستقل

ورودی‌ها شش fixture upstream ufbx از commit [`1d097696e33b367bb3152b175aeb2d95193f9b6e`](https://github.com/ufbx/ufbx/tree/1d097696e33b367bb3152b175aeb2d95193f9b6e/data) هستند، نه خروجی Blender ساخته‌شده در این مرحله. SHA-256ها در [`results/fixture-sha256.txt`](results/fixture-sha256.txt) ثبت شده‌اند:

| فایل کارگاه | نام اصلی upstream در `data/` |
|---|---|
| `blender_293_half_skinned.fbx` | `blender_293_half_skinned_7400_binary.fbx` |
| `max_transformed.fbx` | `max_transformed_skin_6100_ascii.fbx` |
| `maya_advanced.fbx` | `maya_advanced_skinned_pivot_6100_ascii.fbx` |
| `maya_transformed.fbx` | `maya_transformed_skin_6100_ascii.fbx` |
| `synthetic_bind_root.fbx` | `synthetic_bind_to_root_7700_ascii.fbx` |
| `synthetic_sausage.fbx` | `synthetic_sausage_wiggle_no_bind_7500_ascii.fbx` |

برای این نمونه‌ها importer اصلی inverse ماتریس rest node را به‌عنوان inverse bind به کار می‌برد، در حالی که FBX می‌تواند bind cluster متفاوتی داشته باشد. مش واردشده به مختصات جهانی پخته می‌شود؛ در کپی آزمایشی برای هر bone، inverse bind از `cluster.geometry_to_bone * inverse(mesh.geometry_to_world)` محاسبه شد. تبدیل تکین mesh و bindهای ناسازگار برای یک bone در partهای متفاوت عمداً رد می‌شوند؛ bone بدون cluster همان fallback قبلی را دارد. نمایش patch در [`AssetPipeline-experimental.patch`](AssetPipeline-experimental.patch) و نسخهٔ اولیه در [`backup/AssetPipeline.cpp`](backup/AssetPipeline.cpp) است. SHA-256 importer اصلی و backup هر دو `c586c5bf3efe50bd7774f851f8c831490dd08feefab2ebd93121003cd3c811ce` است؛ importer اصلی تغییر نکرد.

مقایسه [`compare_skin.cpp`](compare_skin.cpp) خروجی rest-skin موتور را در سطح رأس‌های مثلثی با محاسبهٔ جداگانه از ماتریس‌های cluster ufbx، تحت همان تبدیل محور/واحد و حداکثر influence موتور، می‌سنجد. ufbx کتابخانهٔ مشترک با loader است: **مرجع، محاسبهٔ جداگانه با همان کتابخانه است، نه یک parser کاملاً مستقل**. مقدارهای زیر بیشینهٔ فاصلهٔ رأس، در واحد متر هستند:

| fixture | قبل | اصلاح کپی | رأس مثلثی / دارای چند وزن |
|---|---:|---:|---:|
| blender half-skinned | 1 | 0 | ۶ / ۰؛ ۳ رأس بدون وزن |
| max transformed | 0.454237 | 2.54384e-16 | ۵۲۸ / ۴ |
| maya advanced | 0.0166774 | 3.57622e-18 | ۱۰۸ / ۱۰۸ |
| maya transformed | 0.032113 | 1.44097e-17 | ۱۰۸ / ۱۰۸ |
| synthetic bind root | 0.0380518 | 2.81266e-17 | ۲۴۰ / ۲۴۰ |
| synthetic sausage | 9.81308e-18 | 0 | ۱۳۲ / ۰ |

لاگ‌ها: [`baseline.log`](results/baseline.log)، [`modified.log`](results/modified.log). در سه مورد دارای کلیپ، [`compare_animation.cpp`](compare_animation.cpp) با ارزیابی صحنهٔ ufbx و نمونه‌برداری در ۳۰ Hz هم مقایسه شد: max به‌ترتیب برای max transformed، bind root و sausage برابر `5.05921e-16`، `3.46945e-17` و `1.96262e-17` متر، روی ۱۰۰، ۱۴۸ و ۲۳ فریم؛ جزئیات [`animation_reference.log`](results/animation_reference.log). نقاط پایانی دقیق و زمان‌های بین نمونه‌ها آزموده نشده‌اند. این آزمایش نمونه‌ها را به تعداد influence مجاز موتور محدود و normalize می‌کند؛ اثبات تطابق کامل همهٔ ویژگی‌های FBX یا همهٔ exporterها نیست. موارد non-TRS، multi-skin، چند part با bind متفاوت و رفتار reject نیازمند نمونه و آزمون اختصاصی هستند. نتایج برای محصول نهایی کافی نیستند.

## پیش‌نمایش walk تشخیصی

[`walk_preview.mp4`](walk_preview.mp4) و ۳۰ تصویر [`walk_frames_checked/`](walk_frames_checked/) از شخصیت جعبه‌ای مرحلهٔ چهارم و animation موجود مخزن ساخته شده‌اند؛ **هیچ‌کدام خروجی Blender این مرحله نیستند**. کد [`walk_preview.cpp`](walk_preview.cpp) FBXها را با کپی آزمایشی موتور می‌خواند، Animator و skinning خود KIMIA را اجرا و از `renderSoftware` تصاویر ۳۲۰×۳۲۰ تولید می‌کند؛ ویدئو H.264، یک ثانیه و ۳۰ fps است. این رندر نرم‌افزاری است، نه رندر بازی یا GPU.

هر ۳۰ تصویر طی یک چرخه بازبینی شد. شکل کاملاً جعبه‌ای است و فاصله‌های واضح بین اجزای تنه، گردن و اندام وجود دارد؛ در چند وضعیت پا و مفاصل ظاهر نامطلوب دارند. به همین دلیل پیوستگی بدن، طبیعی بودن مفاصل یا کیفیت walk تأیید نمی‌شود. مقایسهٔ بصری بالا و عدد جابه‌جایی `1.5444` متر در [`walk_checked.log`](results/walk_checked.log) هیچ‌کدام مدرک کیفیت نیست. اجرای اول در انتهای دقیق duration متوقف شد چون Animator غیرحلقوی آنجا از حالت قابل نمونه‌برداری خارج می‌شود؛ اجرای اصلاح‌شده ۳۰ زمان در `[0,duration)` را تولید کرد. گذار از فریم آخر به اول از نظر نرمی تأیید نشده است.

## رگرسیون و بازتولید

- اجرای کامل KTests در کپی: **۳۲ موفق، ۰ ناموفق، ۰ مورد skip در سطح harness**؛ درون تست C++ سه مورد EGL و آزمون‌های full-pack/foot-contact/material به علت نبود محیط یا منابع skip شدند. خود تست C++ عدد **۹۲۳/۹۲۳** را چاپ کرد. جزئیات در [`results/ktests.log`](results/ktests.log). اجرای اول KTests به دلیل ارجاع hard-coded یکی از recipeها به `source/build`، با ۳۱ موفق و ۱ شکست مواجه شد؛ با symlink فقط داخل کپی به build واقعی، مجدداً ۳۲/۳۲ گذشت. این اصلاح محیط بود، نه تغییر کد پروژه.
- تست‌های ایمنی CLI، **۷/۷**، و intake، **۲/۲**: [`cli-tests.log`](results/cli-tests.log)، [`intake-tests.log`](results/intake-tests.log). یک اجرای اولیهٔ جداگانه با نام binary اشتباه `kimia_assets` به خطای FileNotFoundError رسید؛ [`cli-tests-wrong-path.log`](results/cli-tests-wrong-path.log) حفظ شده و اجرای صحیح با `kimia_assets_cli` انجام شد.
- سه تست ارجاع، با چند subtest، موفق: [`reference-tests.log`](results/reference-tests.log).
- [`reproduce.sh`](reproduce.sh) یک کپی تازه در `.local/stage5-reproduction` می‌سازد، hash importer اولیه را چک می‌کند، قبل و بعد از patch فقط در کپی build می‌کند و آزمون‌های ارجاع، C++، CLI و intake را اجرا می‌کند. اجرای موفق آن در [`reproduction.log`](results/reproduction.log) ثبت شده است. از ریشهٔ مخزن: `bash WorkshopTrials/stage5/reproduce.sh`؛ ابزارهای CMake، Ninja، GCC، Python و `patch` باید در PATH باشند. برای اجرای KTests نیز `FULL_CHECK=1 bash WorkshopTrials/stage5/reproduce.sh`؛ قابلیت‌های اختیاری و وجود Node/ffmpeg بر پوشش اثر دارند. اجرای تازه snapshot کنونی سورس را کپی می‌کند؛ در صورت تغییر فایل‌های دیگر، نتایج ممکن است متفاوت باشند. پوشهٔ `.local` پایدار نیست، اما patch، کدها، لاگ‌ها و خروجی‌های کارگاه پایدارند.

## قدم بعد برای تکمیل واقعی

۱. در محیط آزمایشی با دسترسی معتبر به انتشار رسمی Blender و وابستگی‌های سازگار، نسخه و checksum رسمی را تأیید و `blender --background` و کنترل Python را واقعاً اجرا کنید. در صورت نیاز به نصب یا تغییر **بیرون** از کارگاه، ابتدا مجوز کاربر لازم است.
۲. یک mesh پیوسته با material، skeleton و وزن‌های نرم هم‌پوشان، bind pose سازگار، محور/واحد و walk کامل در Blender بسازید؛ فایل `.blend` و FBX export را نگه دارید.
۳. همان FBX را با importer اصلی و کپی آزمایشی مقایسه، skeleton/bind/animation/skin را در چند وضعیت و تمام چرخه بررسی و تصاویر و ویدئو را در KIMIA تولید کنید؛ نمای نزدیک مفاصل، اتصال و loop را نیز بررسی کنید.
۴. fixtureهای منفی و پیچیده و آزمون‌های GPU/پلتفرم واقعی را اضافه و کل رگرسیون را تکرار کنید. سپس گزارش را برای تصمیم کاربر دربارهٔ importer ارائه دهید. تغییر فرمت موتور بخشی از این کار نیست.

**حقوق:** fixtures از upstream ufbx دریافت شده‌اند؛ [مجوز نرم‌افزار upstream](https://github.com/ufbx/ufbx/blob/1d097696e33b367bb3152b175aeb2d95193f9b6e/LICENSE) دوگزینه‌ای MIT/Unlicense است، اما مجوز مستقل تمامی فایل‌های آزمون پیش از بازتوزیع یا استفادهٔ تجاری جداگانه تأیید نشده؛ در اینجا فقط در کارگاه استفاده شده‌اند. هیچ asset آزمایشی به نسخهٔ نهایی بازی وارد نشد و پوشهٔ `FootballStreetIran` ساخته نشد.
