# KGL — مشخصات طراحی زبان بازی KIMIA

> **مرجع رسمی:** ارزیابی وضعیت موجود در `Documentation/KGL/Audit.md`، مشخصات
> زبان در `Documentation/KGL/Spec.md` و برنامهٔ فازها در
> `Documentation/KGL/Plan.md` است. این سند «چشم‌انداز» است، نه قرارداد
> پیاده‌شده.

> **وضعیت سند:** مشخصات محصول/معماری برای زبان آیندهٔ بازی‌سازی KIMIA، نسخهٔ طراحی `0.2`، تاریخ 2026-10-28. این سند به‌معنی پیاده‌سازی تمام قابلیت‌ها نیست. پیاده‌سازی جاری فقط زیرمجموعهٔ Manifest v1 و build نمونهٔ Street Iran است.

## 1. هدف و تصمیم اصلی

KGL (**KIMIA Game Language**) قرار است راهی برای تعریف، برنامه‌نویسی، آزمون و ساخت بازی با موتور KIMIA باشد. کاربر باید بتواند پروژه‌ای را در پوشهٔ خودش بسازد، کد و دارایی‌ها را به موتور بدهد و یک خروجی قابل‌بازی دریافت کند؛ لازم نباشد برای هر تغییر موتور C++ را دستکاری کند.

تصمیم فعلی این نیست که یک زبان عمومی مثل C++ یا Rust از صفر ساخته شود. KGL یک زبان دامنه‌ایِ بازی است که به runtime و سیستم ساخت خود KIMIA متصل می‌شود:

1. **Manifest پروژه**: نام، نسخه، world، دارایی‌ها، ورودی‌ها و target.
2. **تعریف صحنه**: entityها، transformها، componentها و reference به asset.
3. **اسکریپت رفتار**: رویدادها و قواعد gameplay در sandbox محدود.
4. **Build**: validation، تبدیل به دادهٔ runtime، اجرای تست، build موتور/بازی و بسته‌بندی.

زبان کامل باید چندبازی و چندپلتفرمی باشد، اما target فقط وقتی پشتیبانی‌شده اعلام می‌شود که build و اجرای همان target واقعاً آزموده شده باشد. در حال حاضر خروجی محصول موردنظر **WebGL2/WASM ایستا** است که در مرورگر Android و Windows اجرا می‌شود؛ APK و EXE هدف این بسته نیستند.

## 2. اصول طراحی

- **بازی اول، زبان دوم:** ارزش KGL در ساخت بازی کامل با موتور است، نه در بزرگ‌کردن parser.
- **تعریف‌محور و خوانا:** فایل پروژه باید قابل‌ویرایش با editor معمولی باشد؛ ابزار بصری می‌تواند بعداً همین قالب را بخواند و بنویسد.
- **موتورمحور:** rendering، physics، assets، audio، input و networking از API عمومی KIMIA می‌آیند؛ زبان دوباره موتور موازی نمی‌سازد.
- **sandbox امن:** script بازی به فایل‌سیستم، shell، native pointer یا شبکهٔ دلخواه دسترسی ندارد.
- **قطعی برای شبیه‌سازی:** منطق داخل tick باید deterministic باشد تا تست، replay و lockstep چندنفره ممکن بماند.
- **خطای زودهنگام:** asset گم‌شده، نوع اشتباه، reference نامعتبر و target ناشناخته پیش از packaging خطا هستند، نه warning پنهان.
- **قابل‌نسخه‌بندی:** syntax و API دارای version هستند؛ پروژهٔ قدیمی باید diagnostic و مسیر migration داشته باشد.
- **بدون ادعای کاذب پلتفرم:** `target web` به‌تنهایی اثبات‌کنندهٔ اجرای مرورگر نیست؛ runtime smoke-test جداگانه لازم است.

## 3. نام فایل‌ها و پروژه

پیشنهاد نام‌گذاری پایدار:

| پسوند | کارکرد |
|---|---|
| `.kgame` | manifest و ریشهٔ پروژه |
| `.kg` | script منطق بازی |
| `.kscene` | تعریف صحنه/چیدمان متنی، در صورت جداشدن از world فعلی |
| `.kui` | تعریف رابط کاربری، در فاز بعدی |
| `.kasset` | فهرست/import profile دارایی، اختیاری |
| `.kgltest` | تعریف suite آزمون با نحو KGL؛ توسط ابزار مستقل `KTests` اجرا می‌شود |

پروژه یک پوشه با manifest یکتا است؛ زبان KGL علاوه‌بر manifest، نحو ساده‌ای برای تعریف suite دارد و ابزار KTests آن را اجرا می‌کند:

```text
MyGame/
  game.kgame
  Worlds/main.kimia
  Scripts/main.kg
  Assets/...
  Tests/engine.kgltest
  Build/                 # خروجی محلی، خارج از کنترل نسخه
```

مسیر assetها نسبت به ریشهٔ پروژه resolve می‌شوند؛ path absolute و traversal (`../` بیرون از project root) رد می‌شوند. Symlinkهایی که از ریشه خارج می‌شوند نیز در حالت sandbox رد می‌شوند.

## 4. قابلیت پیاده‌سازی‌شده و محدودیت فعلی

`Games/street_iran.kgame`، `Engine/KGL/` و `Tools/src/kimia_kgl.cpp` نمونهٔ اجرایی بومی KGL v1 هستند؛ frontend پایتونی حذف شده است. grammar manifest فعلی:

```text
KIMIA_GAME 1

game street-iran
title "فوتبال خیابونی ایران"
world "Worlds/street_iran.kimia"
target web
```

اعتبارسنجی با ابزار C++ موتور:

```sh
cmake --build build --target kimia_kgl_tool
build/bin/kimia_kgl validate Games/street_iran.kgame --root .
```

ابزار **KTests**، suite آزمون را از فایل `.kgltest` می‌خواند و اجرا می‌کند؛ فایل suite با زبان KGL نوشته می‌شود، اما KTests ابزار جداگانه‌ای از validator زبان `kimia_kgl` است. CTest و registrationهای آن از build حذف شده‌اند. اجرای کل suite:

```sh
build/bin/KTests run Tests/engine.kgltest --root . --build-dir build
# یا ورودی روزمرهٔ build + suite:
bash Tools/run_tests.sh -j 2
```

`cmake --build build --target check` نیز KTests را اجرا می‌کند. `include(CTest)`, test registrationهای CTest و `testPresets` حذف شده‌اند؛ KTests تنها مسیر رسمی اجرای test suite است.

همهٔ قالب‌های متنی KGL (manifest و suite، و در آینده script) یک lexer مشترک
دارند: `Engine/KGL/include/kimia/KGLLex.h`. قاعده‌های نقل‌قول، توضیح «#» و
پیام/ستون خطا فقط یک بار تعریف شده‌اند؛ گرامر جدید نباید lexer تازه بنویسد.

Manifest validator خود world را با `WorldIO` موتور load می‌کند و فایل‌های mesh/texture/animation را زیر project root بررسی می‌کند. KTests، suite فایل متنی KGL را parse می‌کند و commandهای test را به‌ترتیب اجرا می‌کند؛ `requires` برای ابزار اختیاری مثل `python`, `node`, `openssl` یا platform marker `unix`، و `expect-exit` برای exit status وجود دارد. Placeholderهای `{root}`, `{build}`, `{python}`, `{node}` هم پشتیبانی می‌شوند. خروجی child process مستقیم نمایش داده می‌شود. `.kgltest` کد مورداعتماد توسعه‌دهنده است و می‌تواند command اجرا کند؛ این sandbox اسکریپت gameplay نیست.

قابلیت فعلی عمداً محدود است: فقط `target web` و `Worlds/street_iran.kimia` در manifest، و اجرای ترتیبی process test در KTests. فیلتر، timeout سخت‌گیرانه، parallel execution، report JSON/JUnit، environment isolation، assertions داخل خود زبان، grammar gameplay، scene compiler و build orchestration عمومی هنوز پیاده‌سازی نشده‌اند. KTests آزمون‌های engine/JS/Python را از یک زبان suite واحد هماهنگ می‌کند؛ suite پروژه KGL و KTests را به‌عنوان subject تحت آزمون اجرا نمی‌کند.

### 4.1. زبان suite آزمون `.kgltest`

```text
KIMIA_TESTS 1

test "engine unit suite" {
  exec "{build}/bin/kimia_tests"
  expect-exit 0
}

test "touch input behavior" {
  requires node
  exec "{node}" Tests/WebGLTouchStickTests.cjs
  expect-exit 0
}
```

Grammar جاری از `KIMIA_TESTS 1`, بلاک‌های `test "name" { ... }`, `exec <executable> [args...]`, `requires <tool>` و `expect-exit <0..255>` تشکیل می‌شود. هر case یک فرمان دارد؛ quote و comment `#` پشتیبانی می‌شوند. `requires` ابزار غایب را به‌صورت SKIP نشان می‌دهد؛ `unix` marker پلتفرم است. هر case در ریشهٔ project و به‌ترتیب اجرا می‌شود. Placeholderهای `{root}`, `{build}`, `{python}`, `{node}` هنگام اجرا expand می‌شوند.

اجرای فرمان از shell سیستم استفاده می‌کند؛ بنابراین `.kgltest` فقط باید از منبع مورداعتماد پروژه بیاید و **sandbox اجرای بازی نیست**. timeout، cancel کردن process hung و ایزوله‌سازی environment در نسخهٔ فعلی موجود نیست؛ از testهای hangشونده خودداری شود.

## 5. شکل نهایی پیشنهادی manifest

Manifest خوانا و declarative است؛ blockها ساختار ایجاد می‌کنند و هر block فقط کلیدهای تعریف‌شده را می‌پذیرد:

```text
kgl 1

project street-iran {
  title "فوتبال خیابونی ایران"
  version "0.1.0"
  start-scene "Scenes/street.kscene"
  script "Scripts/match.kg"

  assets {
    import "Assets/characters/player.fbx" as player
    import "Assets/football/ball.glb" as ball
    import "Assets/audio/kick.ogg" as kick
  }

  input {
    axis move { negative left, positive right, up forward, down backward }
    action jump { key space, touch button "پرش", pad a }
    action pass { key p, touch button "پاس", pad x }
  }

  build {
    target webgl2
    quality mobile
    package static-web
  }
}
```

این block syntax، مثال طراحی است و **با parser فعلی سازگار نیست**. مهاجرت از syntax line-oriented v1 باید با converter یا حداقل diagnostic روشن انجام شود.

### 5.1. قواعد manifest

- هر پروژه یک شناسهٔ یکتا، title غیرخالی و version دارد.
- dependencyها باید داخل project باشند مگر آن‌که از dependency registry امن و قفل‌شده آمده باشند.
- import alias یکتا است؛ asset type از محتوا تشخیص داده می‌شود و در صورت نیاز با `as <type>` محدود می‌شود.
- scene/script entrypointها باید وجود داشته باشند.
- target options schema-checked هستند؛ کلید ناشناخته خطاست.
- build configuration فقط تنظیمات را نگه می‌دارد؛ secrets یا credential داخل فایل پروژه ممنوع است.

## 6. Grammar پیشنهادی برای script `.kg`

KGL script یک زبان imperative کوچک با statementهای محدود و type checking است. Syntax هدف از بلوک، مقدارهای ساده، شرط، تابع و event استفاده می‌کند:

```text
script 1

const MAX_SCORE: Int = 5

on game.start {
  match.clock.start(seconds: 180)
  entity("Ball").physics.set_enabled(true)
}

on input.pass(player: Player) {
  let target: Entity? = match.nearest_teammate(player)
  if target != none {
    ball.pass(from: player, to: target, speed: 8.0)
  }
}

on match.goal(team: Team) {
  ui.score.set(team: team, value: match.score(team))
  if match.score(team) >= MAX_SCORE {
    match.finish(winner: team)
  }
}
```

Grammar مفهومی (نه grammar parser پیاده‌شده):

```ebnf
file          = "script" integer, { declaration } ;
declaration   = constDecl | functionDecl | eventDecl ;
constDecl     = "const", identifier, ":", type, "=", expression ;
functionDecl  = "fn", identifier, "(", [ parameters ], ")", [ "->", type ], block ;
eventDecl    = "on", eventName, [ "(", [ parameters ], ")" ], block ;
block         = "{", { statement }, "}" ;
statement     = letDecl | assignment | call | ifStmt | repeatStmt | returnStmt ;
ifStmt        = "if", expression, block, [ "else", block ] ;
repeatStmt    = "repeat", integer, block ;
letDecl       = "let", identifier, ":", type, "=", expression ;
```

نسخهٔ اول runtime نباید loop نامحدود، recursion نامحدود، pointer، reflection آزاد، dynamic library، native code، `eval`، thread یا memory allocation نامحدود داشته باشد. اجرای هر callback fuel/budget دارد؛ عبور از بودجه، script را با trace متوقف می‌کند و simulation را از خرابی محافظت می‌کند.

## 7. Type system و مقدارها

### نوع‌های پایه

- `Bool`, `Int` (صحیح signed با رفتار overflow تعریف‌شده), `Float` (IEEE-754، مقدار NaN/Infinity در ورودی gameplay رد یا normalize شود), `String`.
- نوع‌های موتور: `Vec2`, `Vec3`, `Color`, `Entity`, `Player`, `Team`, `Scene`, `Asset<T>`, `Duration`.
- nullable با `T?` و `none`; هیچ dereference ضمنی مجاز نیست.
- آرایه‌های ثابت/محدود با حداکثر اندازهٔ پروژه؛ dictionary دلخواه تا تعیین هزینهٔ deterministic عقب می‌ماند.
- enumهای بسته برای eventها، وضعیت مسابقه، سطح/حرکت و انواع asset.

### Type checking

- type checking در build زمان‌اجرا انجام نمی‌شود؛ نوع‌های شناخته‌شده پیش از build خطا می‌دهند.
- تبدیل عددی ضمنی فقط بین `Int` و `Float` طبق قواعد مستند؛ bool و عدد هرگز truthy/falsy نمی‌شوند.
- هر API سطح دسترسی و phase مجاز دارد؛ مثلاً `render.*` از callback شبیه‌سازی قابل صدا نیست.
- import asset به `Asset<Model>` یا `Asset<AudioClip>` تبدیل می‌شود؛ mismatch فایل و نوع خطاست.

## 8. Runtime و مدل اجرای بازی

### چرخهٔ عمر

1. `project.load`: manifest و dependencyها بررسی می‌شوند.
2. `scene.create`: entity/componentها ایجاد و referenceها resolve می‌شوند.
3. `game.start`: initialization یک‌بار اجرا می‌شود.
4. هر fixed tick: input جمع‌آوری، callbackهای input و gameplay، physics، collision eventها، سپس state commit.
5. render: موتور از snapshot شبیه‌سازی صحنه را می‌سازد؛ script render-phase فقط read-only است.
6. `scene.unload`/`game.stop`: منابع متعلق به scene آزاد می‌شوند.

### Event ordering

ترتیب قطعی هر tick باید قراردادی و تست‌شده باشد:

1. timestamped input frame;
2. input/action callbacks؛
3. منطق بازی؛
4. physics fixed-step؛
5. collision/trigger events با sort ثابت (entity ID سپس event kind);
6. اعمال command buffer؛
7. محاسبهٔ state hash و snapshot در صورت فعال‌بودن.

تغییرات ساختاری entity در حین iteration مستقیم اعمال نمی‌شوند؛ با `spawn`, `destroy`, `set_component` وارد command buffer می‌شوند و در نقطهٔ commit مرتب اعمال می‌شوند. این کار از iterator invalidation و order غیرقطعی جلوگیری می‌کند.

### Determinism و چندنفره

- gameplay tick از fixed timestep موتور استفاده می‌کند؛ زمان wall-clock مستقیماً در نتیجهٔ physics/gameplay دخالت نمی‌کند.
- random باید از `rng.next()` با seed session استفاده کند؛ global random ممنوع.
- hash باید از state قابل‌مشاهده و canonical serialization ساخته شود؛ hash pointer یا platform padding ممنوع.
- commandها و eventها نسخه/شناسه دارند تا lockstep و replay بتوانند mismatch را گزارش کنند.
- APIهای شبکه فقط از لایهٔ `net` و message schema ثبت‌شده عبور می‌کنند؛ script نمی‌تواند socket باز کند.
- render interpolation مجاز است، اما state شبیه‌سازی را تغییر نمی‌دهد.

## 9. API سطح موتور (طرح)

تمام APIها باید از capabilityهای محدود و نام‌دار به script داده شوند:

| Namespace | مسئولیت | نمونه |
|---|---|---|
| `input` | actionها و وضعیت input | `input.down("sprint")`, `input.pressed("jump")` |
| `entity` | پیدا/ایجاد/تخریب entity و component | `entity.find("Ball")`, `entity.spawn("Projectile")` |
| `transform` | position/rotation/scale | `ball.transform.position` |
| `physics` | velocity، impulse، ray/query، trigger | `ball.physics.apply_impulse(v)` |
| `animation` | state و clip | `player.animation.play("run")` |
| `audio` | one-shot، loop و volume | `audio.play(kick, at: ball)` |
| `scene` | load/unload و transition | `scene.load("Results")` |
| `ui` | text، score، menu و action binding | `ui.score.set(team, value)` |
| `match` | clock، score، team، player و lifecycle | `match.finish(winner)` |
| `net` | sync var و message محدود | `net.sync("score", score)` |
| `rng` | generator deterministic | `rng.range(1, 6)` |
| `log` | log با level و entity context | `log.info("goal", team)` |

API فهرست نهایی نیست. هر function باید side effect، phase، determinism، هزینه و test مشخص داشته باشد. برای قابلیت‌های عمومی جدید، اول C++ API و test موتور نوشته می‌شود؛ KGL فقط facade قابل‌استفاده برای سازندهٔ بازی است.

## 10. Scene و Componentها

KGL به جای inheritance سنگین از entity/component استفاده می‌کند. Entity ID پایدار داخل scene و component schema versioned است. نمونهٔ design-only:

```text
scene "Street" {
  entity "Ball" {
    transform { position (0, 0.15, 0) scale (0.3, 0.3, 0.3) }
    render.mesh Asset<Model>("ball")
    physics.body { shape sphere, mass 0.43, restitution 0.62 }
    gameplay.ball { radius 0.11, owner none }
  }
}
```

کامپوننت‌های script باید از registry نوع‌دار موتور بیایند؛ script نمی‌تواند layout حافظهٔ C++ دلخواه بسازد. فایل‌های `.kimia` موجود تا زمانی که مسیر migrate و load با test کامل نشده، format اصلی world می‌مانند.

## 11. Asset pipeline

- import asset یک manifest report می‌سازد: نوع، ابعاد، تعداد mesh، bones/clips، format، size و warningها.
- asset GUID پایدار از path تنها مستقل است تا rename فایل world reference را نشکند.
- مدل‌ها پیش از build به format runtime مناسب تبدیل می‌شوند؛ textureها mipmap/compression و budget دارند.
- asset referenceها از root، case-sensitive، قابل‌ردیابی در package و قابل‌تست هستند.
- missing asset در release build fatal است؛ placeholder فقط در editor/debug مجاز است و باید در report مشخص شود.
- dependency graph و حجم نهایی bundle گزارش می‌شوند؛ asset unused را می‌توان از target bundle حذف کرد.

## 12. Compiler و pipeline ساخت

فرمان‌های بومی موجود frontend: `kimia_kgl` (نام کوتاه `kgl` می‌تواند بعداً alias شود):

```sh
build/bin/kimia_kgl validate Games/street_iran.kgame --root .
build/bin/KTests run Tests/engine.kgltest --root . --build-dir build
```

فرمان‌های برنامه‌ریزی‌شده برای نسخه‌های بعدی:

```sh
kgl fmt MyGame/game.kgame
kgl check MyGame/game.kgame
kgl build MyGame/game.kgame --target webgl2 --profile release
kgl package MyGame/game.kgame --out release/MyGame.tar.gz
```

Pipeline نهایی:

1. normalize project root و version;
2. parse با source span (file/line/column);
3. schema validation;
4. name resolution و type checking;
5. asset/world validation و dependency graph;
6. compile script به bytecode محدود یا C++ glue generated؛ تصمیم backend پس از benchmark و sandbox review؛
7. generate runtime data/scene registry;
8. configure/build KIMIA engine target;
9. run unit/gameplay tests;
10. audit package و produce manifest/checksum;
11. optional browser smoke test؛ نباید با artifact checker جایگزین شود.

اولین backend باید ترجیحاً bytecode ساده و versioned باشد تا sandbox و hot reload آسان شوند؛ اگر bytecode روی موبایل ضعیف بود، AOT به C++ می‌تواند target دوم باشد. تصمیم فقط پس از اندازه‌گیری روی گوشی می‌گیرد. کاربر بازی‌ساز نباید نیازمند C++ compiler برای نوشتن منطق باشد؛ build machine می‌تواند toolchain موتور را اجرا کند.

## 13. Diagnostic و developer experience

Diagnostic استاندارد:

```text
Scripts/match.kg:18:12: error[KGL-TYPE-014]: expected Player, got Entity?
  ball.pass(from: player, to: target, speed: 8.0)
                   ^^^^^^
help: check target for `none` before passing it to `ball.pass`
```

حداقل diagnosticها: syntax, duplicate declaration, unknown symbol, type mismatch, unavailable phase, unbounded/over-budget operation, missing asset, incompatible version, unsupported target. Errorها باید deterministic و exit code غیرصفر داشته باشند. Warning در release قابل‌پنهان‌کردن نیست مگر rule شناخته‌شده‌ای با suppression توضیح‌دار.

ابزارهای موردنیاز:

- `kgl fmt` قالب‌بندی یکنواخت و بدون تغییر معنایی.
- `kgl check` سریع و بدون build.
- `kgl test` اجرای logic test بدون renderer.
- `kgl run` اجرای game/dev build و log.
- `kgl build/package` خروجی release.
- stack trace با script line و entity/event context.
- hot reload فقط در editor/dev؛ release state machine باید با reload تغییرناپذیر باشد.

## 14. Security و resource limits

- script به file/network/process/environment access ندارد.
- package loader فایل‌ها را با canonical path زیر ریشه می‌خواند؛ archive traversal رد می‌شود.
- هر event budget تعداد instruction، entity creation و allocation دارد.
- محدودیت‌های قابل‌پیکربندی و پیش‌فرض: حداکثر entity، event queue، string/array، asset size، recursion depth (پیش‌فرض صفر/بدون recursion)، bytecode و پیام شبکه.
- log و error نباید دادهٔ خصوصی کاربر را چاپ کند.
- network messages از schema whitelist شده و size cap عبور می‌کنند؛ payload ناشناخته/بزرگ رد می‌شود.
- third-party script یا package در sandbox برابر پروژهٔ مورداعتماد تلقی نمی‌شود.

## 15. Testing و معیارهای پذیرش زبان کامل

زبان کامل زمانی «قابل استفاده برای ساخت بازی» است که همهٔ موارد زیر برقرار باشند:

1. grammar، manifest، scene و script reference parserهای versioned داشته باشند.
2. type checker حداقل خطاهای type/name/phase را با span دقیق بدهد.
3. یک game از دو پروژهٔ مستقل با asset setهای متفاوت build شود؛ path ثابت Street Iran در compiler باقی نماند.
4. gameplay test deterministic و بدون renderer اجرا شود؛ seed ثابت hash تکرارپذیر بدهد.
5. sandbox resource exhaustion را مهار کند و خطای اسکریپت runtime را process-safe گزارش کند.
6. asset pipeline غیبت/فرمت ناسازگار را در `check` یا `build` متوقف کند.
7. package بازی واقعی HTML/JS/WASM/data را شامل کند و checker تمام dependencyهای shell را بررسی کند.
8. smoke test در browser واقعی load، render، control و audio (اگر فعال) را تأیید کند.
9. migration و compatibility test برای حداقل یک version قبلی داشته باشد.
10. Tutorial پروژهٔ خالی تا اولین بازی قابل‌کنترل را بدون تغییر C++ پوشش دهد.

parser test یا اجرای suite به‌تنهایی این معیارها را پاس نمی‌کند.

## 16. نسخه‌بندی و سازگاری

- syntax version فایل با header روشن است؛ compiler نسخهٔ نامعلوم را fail-closed می‌کند.
- Runtime bytecode و package manifest نسخهٔ جدا دارند.
- format دادهٔ world و script API version مستقل دارند؛ تغییر API breaking موجب major increment یا migrator می‌شود.
- migration ابزار جدا و dry-run دارد؛ فایل منبع را بدون backup overwrite نمی‌کند.
- release package دارای engine version، source project version، target، asset list، build commit و checksum است.

## 17. نقشهٔ پیاده‌سازی زبان

| گام | خروجی | معیار عبور |
|---|---|---|
| KGL-0 | native manifest parser/validator | C++ frontend، WorldIO integration، diagnostics و نمونهٔ Street/Web؛ انجام‌شده، محدود به یک world |
| KTests-1 | ابزار آزمون بومی KTests | suiteهای `.kgltest` (نحو KGL) فرمان‌های engine/JS/Python را اجرا کنند؛ اجرای سریال موجود، timeout/isolation/report formats باز |
| KGL-2 | چند world/profile و project root عمومی | دو world جدا build/check شوند و reference path ثابت حذف شود |
| KGL-3 | Scene declarations/type schema | scene نو از متن ساخته و با world loader اجرا شود |
| KGL-4 | Script parser + type checker | script سادهٔ game event اجرا و diagnostics source-span داشته باشد |
| KGL-5 | sandboxed deterministic runtime | fixed tick، fuel limit، seed/replay hash test |
| KGL-6 | APIهای input/entity/physics/UI/audio | نمونهٔ بازی کامل بدون تغییر C++ logic ساخته شود |
| KGL-7 | tests/editor/hot reload/tutorial | سازنده بتواند بازی را از UI بسازد، اجرا و debug کند |
| KGL-8 | چند target و package | فقط پس از build و smoke هر target روی دستگاه واقعی |

**اولویت اکنون:** KGL بومی برای manifest validation مستقر شده؛ ابزار مستقل KTests، test suite نوشته‌شده با syntax KGL را اجرا می‌کند. Gameplay scripting و compiler عمومی بعداً توسعه می‌یابند؛ هیچ‌کدام پیش‌نیاز پیشرفت موتور یا Street Iran نیستند.

## 18. تصمیم‌های باز

- script backend نهایی: bytecode VM، WASM guest، یا transpile به C++؟ تصمیم پس از benchmark و threat model.
- scene declarations در `.kscene` جدا باشند یا syntax موجود `.kimia` با schema افزوده ادامه یابد؟ باید compatibility را مقایسه کرد.
- API networking تا چه حد deterministic و authorable باشد؟ sync variableها باید محدودتر از network RPC بمانند.
- آیا module/package registry لازم است؟ تا روشن‌شدن trust/signing، dependency خارجی خارج از scope است.
- target native عمومی بعد از پایداری WebGL بررسی شود؛ قرارداد فعلی کاربر بر delivery وب تأکید دارد.

## پیوندها

- نمونهٔ اجرایی فعلی: `Games/street_iran.kgame`
- frontend و test runner فعلی: `Engine/KGL/`, `Tools/src/kimia_kgl.cpp`, `Tools/src/kimia_ktests.cpp` و `Tests/engine.kgltest`
- ساخت WebGL: `Documentation/WebGL.md`
- دارایی‌ها: `Documentation/Assets.md`
- roadmap موتور: `ROADMAP.md`
