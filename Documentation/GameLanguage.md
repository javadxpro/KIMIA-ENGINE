# زبان بازی KIMIA — KGL

KGL (**KIMIA Game Language**) یک زبان دامنه‌ای برای تعریف و ساخت پروژهٔ بازی در موتور KIMIA است. نسخهٔ ۱ عمداً کوچک و declarative است: مشخصات پروژه، world موجود و target تحویل را تعریف می‌کند؛ هنوز زبان عمومی برای نوشتن منطق دلخواه یا ساخت صحنه از صفر نیست. کامپایلر فعلی manifest را parse/validate می‌کند و خط ساخت/بسته‌بندی Web Street Iran را اجرا می‌کند. منطق بازی همچنان در موتور C++ و world/profileهای موجود قرار دارد.

## نمونهٔ پروژه

فایل `Games/street_iran.kgame`:

```text
KIMIA_GAME 1

game street-iran
title "فوتبال خیابونی ایران"
world "Worlds/street_iran.kimia"
target web
```

## دستورها

اعتبارسنجی grammar و فایل‌های asset ارجاع‌شده، بدون build:

```sh
python3 Tools/kimiac.py validate Games/street_iran.kgame
```

ساخت Release، بررسی artifacts و ساخت بستهٔ قابل‌تحویل Android/Windows:

```sh
source /root/emsdk/emsdk_env.sh  # مسیر SDK خودت را استفاده کن
python3 Tools/kimiac.py build Games/street_iran.kgame --jobs 2
```

خروجی فعلی همان پوشهٔ وب و `.tar.gz` ساخته‌شده توسط `Tools/package_street_web_release.sh` است؛ APK/EXE ساخته نمی‌شود. کاربر نهایی فقط مرورگر WebGL2 و HTTP(S)/localhost لازم دارد.

## Grammar نسخهٔ ۱

- خط اول مؤثر باید `KIMIA_GAME 1` باشد.
- پس از آن هر دستور در یک خط و به شکل `<field> <value>` می‌آید؛ مقدار quoted می‌تواند فاصله و متن فارسی داشته باشد.
- فیلدهای الزامی، هرکدام دقیقاً یک‌بار: `game`, `title`, `world`, `target`.
- comment با `#` پشتیبانی می‌شود.
- شناسهٔ game فقط حروف کوچک لاتین، رقم و خط تیره دارد و باید با حرف شروع شود.
- target نسخهٔ اول فقط `web` است و world پشتیبانی‌شده فعلاً `Worlds/street_iran.kimia` است؛ تلاش برای target/world دیگر با خطای توضیح‌دار رد می‌شود.
- pathها از ریشهٔ repo resolve می‌شوند و world باید زیر ریشه بماند. Checker ارجاعات `assets/` را بررسی می‌کند.

## مرزهای فعلی و مسیر رشد

KGL نسخهٔ ۱ فعلاً بیشتر **زبان تعریف/ساخت پروژه** است تا زبان اسکریپت‌نویسی gameplay. برای پشتیبانی واقعی از بازی‌های تازه، گام‌های بعدی عبارت‌اند از:

1. تعمیم schema به چند world و profile، نام‌گذاری asset bundle و گزینه‌های خروجی.
2. ساخت compiler diagnostics با span دقیق، validation انواع و schema versioning.
3. افزودن ساخت صحنه از declarationهای امن (entity, transform, model, material) به‌جای C++.
4. افزودن rule/event scripting محدود و deterministic (trigger/action)، همراه sandbox و test runner.
5. هر target جدید فقط با build/test واقعی همان پلتفرم پذیرفته شود؛ manifest نمی‌تواند ادعای Windows/Android execution را جایگزین آن کند.

برای نمونهٔ جاری، تست parser در CTest (`kimia_game_language`) فقط grammar/validation را می‌آزماید. اجرای کامل `kimiac build` به Emscripten فعال و آزمون واقعی مرورگر نیاز دارد؛ این مرحله هنوز تأیید نشده است.
