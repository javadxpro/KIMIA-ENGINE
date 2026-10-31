# KGL Language Specification — v0.1 (پیش‌نویس)

> **وضعیت:** پیش‌نویس طراحی، ۲۰۲۶-۱۰-۳۱. **هیچ‌یک از این مشخصات پیاده‌سازی
> نشده است.** مرجع رفتار امروز، `Audit.md` است. این سند مرجع *هدف* فاز ۲ به
> بعد است.

نسخهٔ زبان: `kgl 0.1` · نسخهٔ فایل: `.kg` · نسخهٔ پروژه: `KIMIA_GAME 2`

---

## ۱. اصول و سطوح انطباق

پنج اصل که هر تصمیم بعدی را می‌سنجد:

1. **موتور، تنها موتور.** KGL هیچ سیستم موازی نمی‌سازد؛ فیزیک، رندر،
   دارایی و شبکه از API میزبان می‌آیند.
2. **قطعی بودن.** همان ورودی، همان حالت، در هر دستگاه و هر نرخ فریم.
3. **شکست زودهنگام.** خطای نوع/مسیر/دارایی در build، نه در دست کاربر.
4. **بدون GC توقف‌دهنده.** هیچ‌گاه یک فریم طولانی برای جمع‌آوری.
5. **قابل سنجش.** هر قابلیت معیار پذیرش اجرایی دارد.

### سطوح انطباق

| سطح | شامل | الزام |
| --- | --- | --- |
| **L0** | عبارت‌ها، متغیرها، توابع، `if`/`while`/`for`، struct/enum، ماژول، فراخوانی API میزبان | برای بازی‌های کوچک کافی |
| **L1** | class/trait، generics (monomorphized)، pattern matching، Result/`?`، closure | زبان کامل «قابل استفاده در تولید» |
| **L2** | async/await، comptime، operator overloading، reflection محدود | پیشرفته، پس از تثبیت L0/L1 |

هر ابزار KGL باید نسخهٔ پشتیبانی‌شده را اعلام کند: `kgl --version --conformance`.
ادعای پشتیبانی از L2 بدون تست انطباق، ممنوع است.

---

## ۲. ساختار واژگانی

- کد UTF-8؛ شناسه‌ها ASCII (`[A-Za-z_][A-Za-z0-9_]*`) تا خطای ابزار در
  زبان‌های راست‌به‌چپ رخ ندهد. متن فارسی فقط در رشته‌ها و کامنت‌ها.
- کامنت: `//` تا پایان خط، `/* ... */` تودرتو مجاز.
- جداکنندهٔ دستور: انتهای خط **یا** `;` (هر دو مجاز، برای سازگاری با سبک
  خط‌محور فعلی KGL).
- اعداد: `123`, `1_000`, `0x1F`, `1.5`, `2.0e-3`. عدد صحیح پیش‌فرض `Int`
  (i64)، اعشاری `Float` (f64).
- رشته: `"..."` با escapeهای `\" \\ \n \t \r \u{...}`؛ رشتهٔ خام `` `...` ``.
- بولی: `true`/`false`. `none` برای nullable.
- بلوک: `{ }`. پایتون‌وار تودرتویی با فاصله **پشتیبانی نمی‌شود** (ابهام‌زدایی
  گرامر آسان‌تر و ابزار بهتر).

---

## ۳. گرامر (EBNF، هستهٔ L0)

```ebnf
file        = { item } ;
item        = constDecl | fnDecl | structDecl | enumDecl | traitImpl | useDecl
            | eventDecl | systemDecl ;

useDecl     = "use" path [ "as" ident ] ;
path        = ident { "." ident } ;

constDecl   = "const" ident [":" type] "=" expr ;
fnDecl      = ["pub"] "fn" ident generics? "(" params? ")" ["->" type] block ;
params      = param {"," param} ;
param       = ident ":" type ["=" expr] ;

structDecl  = "struct" ident generics? "{" { field } "}" ;
field       = ident ":" type ;
enumDecl    = "enum" ident "{" variant {"," variant} [","] "}" ;
variant     = ident [ "(" [type {"," type}] ")" ] ;

eventDecl   = "on" eventName "(" params? ")" block ;
systemDecl  = "system" ident ["(" params? ")"] block ;   // هر tick، ترتیب صریح

block       = "{" { stmt } "}" ;
stmt        = letStmt | assign | exprStmt | ifStmt | whileStmt | forStmt
            | loopStmt | breakStmt | continueStmt | returnStmt | matchStmt
            | block ;

letStmt     = "let" ident [":" type] "=" expr ;
ifStmt      = "if" expr block { "else" "if" expr block } [ "else" block ] ;
whileStmt   = "while" expr block ;
forStmt     = "for" ident "in" expr block ;
returnStmt  = "return" [expr] ;
matchStmt   = "match" expr "{" { "case" pattern ["if" expr] block } "}" ;

expr        = logicOr ;
logicOr     = logicAnd { "||" logicAnd } ;
logicAnd    = equality { "&&" equality } ;
equality    = relational { ("==" | "!=") relational } ;
relational  = additive { ("<" | "<=" | ">" | ">=") additive } ;
additive    = multiplicative { ("+" | "-") multiplicative } ;
multiplicative = unary { ("*" | "/" | "%") unary } ;
unary       = ("!" | "-") unary | postfix ;
postfix     = primary { "(" args? ")" | "." ident | "[" expr "]" | "?" } ;
primary     = literal | ident | "(" expr ")" | lambda | listLit | structLit ;
lambda      = "|" params? "|" block ;
structLit   = path "{" { ident ":" expr [","] } "}" ;
```

**تفاوت آگاهانه با سند قدیمی:** بلوک `project { ... }` تودرتو در manifest v2
عمداً ساده می‌ماند (`target web tier mid`) و بدنهٔ زبان در `.kg` است. یک
گرامر برای هر فایل، نه دو مدل تودرتو.

---

## ۴. نوع‌ها

### پایه

| نوع | معنا | یادداشت |
| --- | --- | --- |
| `Int` | i64 | سرریز: **خطا در حالت debug، wrap مستند در release** |
| `Float` | f64 IEEE-754 | `NaN`/`Inf` از ورودی رد می‌شوند (همان قاعدهٔ `parseF64Token` موتور) |
| `Bool` | true/false | هیچ truthy/falsy ضمنی نیست |
| `String` | UTF-8، تغییرناپذیر | مقایسه بایتی |
| `Vec2`, `Vec3`, `Quat`, `Color` | نوع مقداری موتور | عملیات برداری بومی |
| `Entity` | دسته (handle) به موجودیت | هیچ اشاره‌گر خامی نیست |
| `Duration` | ثانیه، `Float` با نام | جلوگیری از اشتباه ms/s |

### ترکیب

- `struct` = نوع **مقداری** (کپی هنگام انتساب، بدون heap).
- `class` = نوع **مرجعی** با هویت؛ در arena تخصیص می‌یابد (بخش ۹).
- `enum` = جمع بدون برچسب؛ pattern matching اجباری برای دسترسی.
- `[T]` = لیست پویا؛ `[T; n]` = آرایهٔ ثابت.
- `T?` = nullable؛ برای دسترسی باید `match`/`if let` یا `?` به کار رود.
- `Result<T, E>` = برای خطا (بخش ۷).
- `Asset<T>` = دارایی با نوع (`Asset<Model>`، `Asset<Clip>`، `Asset<Sound>`).

### قواعد نوع

- استنتاج نوع فقط برای `let` محلی؛ امضای `pub fn` و فیلد `pub` باید صریح
  باشد.
- هیچ تبدیل ضمنی عددی جز `Int` → `Float` نیست (در جایگاه `Float`). تبدیل
  عکس باید `to_float`/`to_int` صریح باشد.
- generic با monomorphization در زمان کامپایل، با سقف
  `maxMonomorphizations` (پیش‌فرض ۶۴) تا انفجار کد رخ ندهد.
- trait = مجموعهٔ امضا؛ implementation صریح (`impl Trait for Type`)، بدون
  impl سرگردان. dispatch در monomorphization استاتیک است؛ dyn فقط اگر بعداً
  لازم شد و با هزینهٔ مستند.

---

## ۵. توابع، closure و ماژول

- تابع اول‌کلاس نیست؛ `fn` مقداری نیست. برای callback از `handler` استفاده
  می‌شود که فقط در API میزبان معنا دارد (جهت جلوگیری از indirect call در
  مسیر داغ).
- closure فقط برای `for_each`/`map` روی مجموعه‌های کوچک و با capture صریح
  (`|x| -> ...`)؛ capture مرجع با طول عمر arena همان فریم.
- ماژول = یک فایل `.kg`؛ نام ماژول از مسیر نسبی. `use physics.ray` و
  دیدپذیری `pub`/خصوصی.
- چرخهٔ import خطاست؛ ترتیب import تعیین‌کنندهٔ مقدار اولیه نیست (مقداردهی
  `const` فقط comptime).

---

## ۶. قطعیت عددی (قاعدهٔ سخت)

برای اینکه یک بازی روی گوشی ARM و PC x86 همان نتیجه را بدهد:

- در کد شبیه‌سازی فقط `+ - * /` و `sqrt` مجازند (IEEE دقیق و یکسان).
- `sin/cos/tan/exp/pow` **ممنوع** در شبیه‌سازی؛ نسخهٔ قطعی موتور
  (`math.sin`, `math.cos` با جدول/پیاده‌سازی ثابت) باید استفاده شود.
- ترتیب پیمایش موجودیت‌ها همیشه صعودی بر اساس `Entity` id است؛ `map` بدون
  ترتیب در API شبیه‌سازی عرضه نمی‌شود.
- زمان فقط از `time.sim` (گام ثابت) می‌آید؛ `time.wall` در شبیه‌سازی ممنوع.
- RNG فقط `rng.next()` با seed نشست؛ `random()` سراسری وجود ندارد.

این بند دلیل وجودی خود را در تست دارد: اجرای ۶۰۰ گام با دو معماری و مقایسهٔ
hash حالت (بخش ۱۷).

---

## ۷. خطا

- خطای قابل‌بازیابی: `Result<T, E>` و عملگر `?` برای انتشار.
- خطای برنامه‌نویس (index بیرون، تقسیم بر صفر، unwrap روی `none`):
  **fault** در runtime با trace، توقف همان callback — نه کل بازی، مگر
  `fatal` صریح.
- هیچ exception unwinding وجود ندارد (هزینهٔ جدول‌های unwind و رفتار
  غیرقطعی با `setjmp`).
- هر فراخوانی میزبان یا `T` برمی‌گرداند یا `Result<T, E>`.

---

## ۸. هم‌روندی (L2)

- `async fn` فقط برای کارهای I/O-محور: بارگذاری دارایی، شبکه، ذخیره.
- `await` فقط درسیستم‌های غیرشبیه‌سازی مجاز است؛ `on tick` نمی‌تواند await
  کند.
- زمان‌بندی cooperative و **قطعی**: تکمیل‌ها در صف مرتب بر اساس شناسهٔ درخواست
  تحویل می‌شوند؛ ترتیب وابسته به زمان دیسک/شبکه نیست.
- هیچ thread کاربری وجود ندارد. موازی‌سازی داخلی موتور (job system، فاز ۶)
  پشت API میزبان پنهان است.
- برای اطمینان از قطعیت، هر async یک `ticket: Int` دارد و نتیجه در tick بعد
  با ترتیب ticket اعمال می‌شود.

---

## ۹. مدل حافظه

- **هیچ GC tracing.** سه ناحیه:
  1. `frame arena` — تخصیص‌های موقت هر tick، آزادسازی دسته‌ای در پایان tick.
  2. `world arena` — موجودیت/کامپوننت، عمر برابر با صحنه.
  3. `persist arena` — ذخیره/replay، با `@persist` علامت می‌خورد.
- `class` فقط از این ناحیه‌ها تخصیص می‌یابد؛ `new` سراسری وجود ندارد.
- تلاش برای نگه‌داشتن مرجع به فریم arena در world arena خطای تحلیل استاتیک است.
- هیچ finalizer/destructor قطعی‌نشدنی وجود ندارد؛ آزادسازی رویدادساز نیست.

---

## ۱۰. مدل اجرا: bytecode و VM

- خروجی کامپایلر: **bytecode پشته‌ای**، ۳۲-bit opcode، ثابت‌ها در pool.
  دلیل: کوچک، قابل بازرسی، سریع‌تر از walk AST، بدون JIT (iOS اجازهٔ W^X
  نمی‌دهد و سود JIT برای منطق بازی کم است).
- فایل: `.kgbc` با هدر جادویی `KGLB`, نسخه، hash منبع، جدول ماژول‌ها،
  ثابت‌ها، کد، متادیتا.
- VM: `Value` ۱۶ بایتی tagged (nil/bool/int/float/ref/entity)；بدون boxing
  برای عدد و بولی.
- **Fuel**: هر callback بودجهٔ دستور دارد (پیش‌فرض ۱ میلیون)؛ عبور از بودجه
  = fault با trace. هیچ حلقهٔ بی‌پایان نمی‌تواند فریم را قفل کند.
- فراخوانی میزبان از یک **جدول ثبت‌شده** (`HostFunction{name, signature, id}`)
  عبور می‌کند؛ VM نام رشته‌ای را در runtime resolve نمی‌کند.
- نقطهٔ ورود: `on game.start`, `on tick(dt)`, `system name { }` ها به ترتیب
  اعلام اجرا می‌شوند. ترتیب اجرا بخشی از قرارداد زبان است، نه جزئیات موتور.

---

## ۱۱. API میزبان (شکل نهایی، نام‌ها ثابت‌اند)

| فضا | نمونه | نگاشت موتور |
| --- | --- | --- |
| `entity` | `entity.find("Ball")`, `entity.spawn(...)`, `entity.destroy(e)` | `Scene` |
| `transform` | `e.position`, `e.rotation`, `e.scale` | `Transform` |
| `physics` | `physics.apply_impulse(e, v)`, `physics.velocity(e)`, `physics.gravity` | `PhysicsWorld` |
| `character` | `character.move(e, dir)`, `character.jump(e, h)` | `CharacterBody`/motor |
| `animation` | `animation.play(e, "run")`, `animation.ik(...)` | `Animator`, `Skeleton` |
| `render` | `render.material(e, m)`, `render.camera(style)` | `RenderScene`, `CameraController` |
| `audio` | `audio.play(sound, at)` | `Audio` |
| `input` | `input.down("sprint")`, `input.pressed("jump")` | `InputState`/`Control` |
| `ai` | `ai.personality(e, p)`, `ai.nav_to(e, p)` | `Ai`, نقش‌ها |
| `world` | `world.profile()`, `world.weather(hour, rain)` | `WorldEditor`, `GameProfile`, `Sky` |
| `match` | `match.score(team)`, `match.clock()` | `WorldEditor` rules |
| `hud` | `hud.set("score", n)` | `Panel` |
| `net` | `net.sync("score", n)` | `Net`/lobby |
| `save` | `save.slot(1)` | `WorldIO`/snapshot |
| `math`, `rng`, `time`, `log` | قطعی | موتور |

قواعد API:

- هر تابع میزبان **side effect، phase، determinism، هزینه** مستند دارد.
- APIهایی که در phase شبیه‌سازی ممنوع‌اند (مثل `render.*`) در تحلیل نوع
  خطا می‌دهند، نه در runtime.
- API جدید فقط بعد از وجود API و تست در C++ اضافه می‌شود (قاعدهٔ سند قدیمی،
  بند ۹).

---

## ۱۲. کتابخانهٔ استاندارد (حداقل L0/L1)

`core` (Option/Result/ordering)، `math` (قطعی)، `collections` (`List`,
`FixedList`, `Map` با ترتیب قطعی یا صریحاً بدون ترتیب)، `string`، `json`
(خواندن/نوشتن قطعی)، `io` (فقط از طریق capability)، `test` (assert در زبان)،
`profiling` (خواندن شمارنده‌ها، بدون تغییر حالت).

---

## ۱۳. تشخیص خطا (قرارداد ابزار)

متن، یک خط، قابل تجزیه:

```text
error[E0308]: type mismatch
  --> Scripts/round.kg:14:9
   |
14 |   let x: Int = speed
   |            ^^^^^ expected Int, found Float
   = help: use `speed.to_int()` or declare `let x: Float`
```

- کد پایدار `E####` برای هر دسته؛ متن قابل تغییر، کد نه.
- `--json` همان رکورد را ساخت‌یافته می‌دهد (برای IDE).
- زبان پیام: قابل تنظیم (`--lang fa|en`)؛ کد خطا مستقل از زبان.

---

## ۱۴. نسخه‌بندی و سازگاری

- `kgl 0.1` تا `0.9`: هیچ تضمین سازگاری بایتی؛ اما هر تغییر شکستنی باید
  `--migrate` یا diagnostic با مسیر مهاجرت داشته باشد.
- `.kgbc` نسخهٔ فرمت دارد؛ VM نسخهٔ قدیمی‌تر را رد می‌کند (نه اجرای حدسی).
- `KIMIA_GAME 1` (manifest امروز) برای همیشه خوانده می‌شود و به v2 ترجمه
  می‌شود. حذف آن نیازمند اعلام قبلی و ابزار مهاجرت است.

---

## ۱۵. خارج از دامنهٔ v0.1 (آگاهانه)

- سیستم ماکروی متنی/تولید کد در سطح AST (خطر خوانایی و دیباگ).
- eval در runtime، بارگذاری کتابخانهٔ بومی، FFI عمومی.
- threads/actor در زبان.
- JIT و حافظهٔ اجراپذیر.
- وراثت کلاسی چندگانه و سلسله‌مراتب عمیق.
- GC tracing.
- وابستگی به پکیج اینترنتی بدون lock و hash.

---

## ۱۶. پرسش‌های باز (باید پیش از فاز ۲ بسته شوند)

1. آیا `struct` مقداری باید heap-escape را ممنوع کند یا کپی؟ (پیشنهاد: ممنوع،
   خطای استاتیک)
2. آیا `system` ها ترتیب صریح دارند یا ترتیب فایل؟ (پیشنهاد: ترتیب اعلام در
   فایل، و آزمون ترتیب)
3. generics monomorphized یا erased؟ (پیشنهاد: monomorphized با سقف)
4. آیا `class` لازم است یا `struct` + handle کافی است؟ (پیشنهاد: `class` فقط
   برای گراف صحنه/رفتار با هویت)
5. نحوهٔ نگاشت `Entity` به id پایدار برای save/replay.

---

## ۱۷. تست انطباق (Conformance Suite)

هر ادعای این سند باید یک تست اجرایی داشته باشد:

| دسته | تست |
| --- | --- |
| واژگانی/گرامر | فایل‌های معتبر/نامعتبر با پیام خطای دقیق |
| نوع | نمونه‌های مثبت/منفی با کد خطا `E####` |
| قطعیت | همان برنامه، دو اجرا، hash یکسان؛ و مقایسه با مقدار طلایی |
| fuel | حلقهٔ بی‌پایان → fault با trace، نه توقف |
| حافظه | بدون تخصیص در tick پایدار (شمارنده) |
| API میزبان | هر تابع: خروجی، phase، خطا |
| bytecode | round-trip `.kgbc`: کامپایل → خواندن → همان اجرا |
| سازگاری | `KIMIA_GAME 1` و `.kg` نسخهٔ قبل هنوز کار کنند |

هیچ سطح انطباق بدون اجرای کامل این suite اعلام نمی‌شود.
