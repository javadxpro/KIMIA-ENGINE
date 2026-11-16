# معماری

لایه‌های موتور KIMIA و جریان داده میان آن‌ها.

---

## لایه‌ها (از پایین به بالا)

| لایه | مسئولیت |
| --- | --- |
| `Engine/Core` | انواع عددی، گزارش، پروفایلر، گام ثابت، `TextFormat.h` (قاعده‌های مشترک متن: عدد، trim، JSON escape) |
| `Engine/Runtime` | `RuntimeLoop` — ساعت گام‌ثابت که حلقهٔ بازی PC و ویرایشگر مشترک دارند (جدا از `WorldEditor` تا حالت موتور از بازی‌های مرجع جدا بماند) |
| `Engine/Math` | بردار، ماتریس، کواترنیون، دوربین، `Pbr.h` (ریاضی سایه‌زنی مشترک رستر/ردیاب) — header-only، بدون وابستگی |
| `Engine/Graphics` | `MeshData` و پریمیتیوها، بیت‌مپ‌فونت، اسکلت/انیمیشن، `Image` |
| `Engine/Assets` | خط لولهٔ دارایی: OBJ/FBX، تصویر PNG/JPG، صدا WAV/MP3/OGG/FLAC |
| `Engine/Scene` | موجودیت‌ها (هندل ۱‌مبنا) و `SceneIO` (خوانندهٔ v1–v4؛ نویسندهٔ قدیمی‌ترین نسخهٔ لازم) |
| `Engine/Physics` | فیزیک گام‌ثابت + کنترل‌گر کاراکتر + تماس نفر‌به‌نفر (جرم از ابعاد، `knock`/`stagger`) — [Physics.md](Physics.md) |
| `Engine/Renderer` | GL/GLES3/WebGL2/D3D11 + رسترایزر نرم‌افزاری |
| `Engine/Platform` | ورودی (LEVEL/EDGE) + پنجرهٔ `Window` روی SDL2؛ برای بیلد توسعه «اختیاری» است (بی‌آن فقط WebViewer)، ولی برای بستۀ سیستمی لینوکس **الزامی** است: `KIMIA_INSTALL_FHS` بی‌SDL2 اجازهٔ configure نمی‌دهد |
| `Engine/App` | بوت‌استرپ `Engine`، WebViewer، دارایی‌های جاسازی‌شده |
| `Engine/View` | نیمهٔ موتوریِ حلقهٔ فریم: `RenderSceneBuilder`، `CameraController`، `InputRouter`، `GameplayEvents` ([View.md](View.md)) |
| `Engine/Golf` | بازی مرجع گلف (`GolfGame` + سازندهٔ زمین) |
| `Engine/World` | `WorldEditor` — شبیه‌سازی بازی و پرسش/پاسخ سازنده (چند فایل، بخش پایین) |
| `Engine/Profile` | `GameProfile` + فرمت `*.kimiaprofile` |
| `Engine/Net` | شبکه، بدون نخ و بدون وابستگی: کدک MQTT 3.1.1، `MqttClient`، `MqttBroker` درون‌پردازه‌ای، `TcpStream`/`TcpListener`، لابی اتاق (`LobbyHost`/`LobbyClient`) — [StreetIran.md §۳](StreetIran.md) |
| `Engine/Raytracer` | ردیاب پرتو آفلاین (PBR + GI + BVH) |

## وابستگی‌ها

فقط رو به بالا است؛ لایه‌های پایین چیزی از بالایی نمی‌دانند:

```
Core → Math → Graphics/Assets/Scene → Physics/Renderer → World/Profile → App
Core → Net (→ World: فهرست اتاق، همان‌که لابی کوچه می‌کشد)
```

دو نقطهٔ عمدیِ جداسازی:

- **رندر** پشت `Renderer`/`renderSoftware` پنهان است؛ `World`/`App` فقط یک `RenderScene` می‌سازند و نمی‌دانند با GL، GLES3، D3D11 یا CPU رسم می‌شود.
- **منطق بازی** در `LogicRuntime` می‌گوید *چه* باید بشود؛ دنیا آن را انجام می‌دهد. منطق بدون رندر، پنجره یا فیزیک تست می‌شود.

## داخل `Engine/World`

‏`WorldEditor` یک کلاس است، ولی دیگر یک فایل نیست. هر فایل یک **حوزهٔ
مسئولیت** است و نامش می‌گوید کدام:

| فایل | مسئولیت |
| --- | --- |
| `World.cpp` | چرخهٔ عمر دنیا، ساخت/بارگذاری/ذخیره، `update` و حلقهٔ بازی، شوت/پاس/ترفند، توپ و جعبه‌ها |
| `WorldBuilder.cpp` | صفحه‌ها و منوهای سازنده (`choose`, `press`, `beginPlace`, …) |
| `WorldIO.cpp` | فایل `.kimia` (سرصفحهٔ دنیا + `SceneIO`) |
| `Rules.cpp` | قاعده‌های بازی: توقف‌ها، آفساید، استقامت، سرعت بازیکن، `updateRules` |
| `Ai.cpp` | بازیکنان کامپیوتری: توپ‌گیر/دروازه‌بان/نقش/فاصلهٔ شخصی/`updateAi` |
| `Animation.cpp` | کلیپ‌ها و поз: `playClip`، اسکلت FBX و ریگ دست‌ساز |
| `Camera.cpp` | سوژهٔ دوربین و فاصله‌اش (ریگ در `Engine/View`) |
| `Dialogue.cpp` | خط‌های گفتاری: کامپوننت، تریگر، کپشن |
| `Arena.cpp` | حالت آخرین‌بازمانده: جان، مهمات، راند |
| `Logic.cpp` | اجرای کتاب منطق (`LogicRuntime`) |
| `Picking.cpp` | انتخاب با پرتو/صفحه |
| `Hud.cpp` | چیدمان HUD و ویجت‌ها |
| `Particles.cpp` | افکت‌های ذره‌ای |
| `AssetScan.cpp` | پویش پوشهٔ دارایی‌ها (`assetscan`: چه مدل/بافت/صدایی آنجاست) — نام متمایز از ماژول `Engine/Assets` |
| `Input.cpp` | نگاشت ورودی به صفحه‌ها |
| `Studio.cpp` | پاسخ‌های `/api/*` ویرایشگر وب (JSON) |
| `web/editor.html` | خودِ صفحهٔ ویرایشگر (`/bench`): یک فایل HTML واقعی که `cmake/EmbedFile.cmake` هنگام ساخت به آرایهٔ بایت تبدیل می‌کند؛ باینری چیزی از دیسک نمی‌خواند |
| `WorldInternal.h` | ابزار خصوصی ماژول (constant و helper مشترک). **API نیست** |
| `include/kimia/WorldTuning.h` | همهٔ ثابت‌های تنظیم شبیه‌سازی (`kWorld*`, `kAi*`, `kArena*`, …) در یک جا؛ `World.h` آن را include می‌کند |
| `include/kimia/Sky.h` | **یک** مدل روز/شب و آب‌وهوا: ارتفاع خورشید، مرز شب، کف نورافکن، کاهش نور باران، جهت نور و متن ساعت. `World.cpp` و `Engine/Raytracer` هر دو از همین توابع می‌خوانند تا HUD با رندر آفلاین ناسازگار نشود |

قاعده‌ها:

* `WorldInternal.h` خصوصی است: نه install می‌شود، نه از بیرون `Engine/World/src`
  include می‌شود. هرچه در `World.h` است API است؛ هرچه در `worldinternal` است
  جزئیات پیاده‌سازی.
* شکستن‌ها **بدون تغییر رفتار** انجام شد: متن جابه‌جا شده بایت‌به‌بایت همان
  است. سنجشش یک مقایسهٔ خط‌به‌خط با کامیت قبلی است (صفر خط گم‌شده/تغییریافته)،
  به‌علاوهٔ همان ۵۲۹ تست.

## جریان یک فریم (Play)

```
poll ورودی (پنجره/وب/لمس) → editor.update(گام ثابت) → buildScene → render → HUD → present
```

حلقهٔ مرجع در `Examples/WorldEditorApp.cpp` است؛ نسخهٔ اندروید همان گام‌ها را در `Android/app/src/main/cpp/jni_glue.cpp` اجرا می‌کند (لمس به `WorldEditor` + `OrbitCamera` نگاشت می‌شود).

## قراردادها

- C++17، بدون استثنا در مسیر داغ، `-Werror` (کلنگ/GCC) و `/W4 /WX` (MSVC).
- شماره‌گذاری معنایی نسخه در `Version.h`؛ دفترچهٔ `CHANGELOG.md` با نسخهٔ فعلی هم‌خوان است (تست دارد).
- قابلیتی که دو مصرف‌کننده دارد (مثل ساعت/آب‌وهوا که HUD و ردیاب پرتو هر دو می‌خوانند) یک پیاده‌سازی مشترک دارد، نه دو کپی با اعداد نزدیک؛ آزمون `raytrace_sky_and_the_world_editor_are_one_model` این هم‌خوانی را روی تمام شبانه‌روز می‌سنجد.
- هر زیرسیستم پیش از رفتن به مرحلهٔ بعد، تست مستقل دارد.

---

## جرم حجمی (0.43.0)

دادهٔ اختیاری چگالی از `GameProfile` یا `BodyComponent` وارد `World` می‌شود؛
`World` آن را بدون فرمول دوم به بدنهٔ فیزیکی می‌دهد. فرمول‌های حجم و `massKg()`
فقط در `Engine/Physics` هستند. `SceneIO v4` و `WorldIO` قرارداد ذخیره و ردشدن
فایل در موتورهای قدیمی را نگه می‌دارند؛ جزئیات در [Physics](Physics.md) و
[Scene](Scene.md) است. پیش‌فرض‌های قدیمی برای حفظ رفتار بازی‌ها عوض نشده‌اند.
