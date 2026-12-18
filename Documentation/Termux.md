# اجرای موتور کیمیا روی Termux (اندروید)

این راهنما موتور را **بومی روی گوشی** با Termux می‌سازد؛ نه APK، نه شبیه‌ساز، نه
نسخهٔ وب. موتور از قبل `__ANDROID__` را می‌شناسد (بارگذاری GL با dlopen، مسیر EGL
اندروید) و برای ساخت به هیچ بازی یا دارایی بیرونی نیاز ندارد.

> **صداقت:** نویسندهٔ این راهنما به دستگاه اندروید دسترسی نداشته و مسیر زیر تا
> اجرای واقعی روی دستگاه **آزموده‌نشده** است. آنچه آزموده شده: خودِ اسکریپت
> `Tools/build_termux.sh` روی لینوکس aarch64/x86-64 عمومی، با موفقیت کامل
> (ساخت + suite ‏۱۳۲۲/۱۳۲۲). هر شکست روی گوشی را با لاگ کامل گزارش دهید.

## ۱. پیش‌نیازها

Termux را از **F-Droid یا GitHub** بگیرید (نسخهٔ Play Store قدیمی و خراب است).

```sh
pkg update
pkg install x11-repo          # میزبان libglvnd و sdl2
pkg install clang cmake make python git pkg-config libglvnd
pkg install sdl2              # فقط برای اجرای پنجره‌ای؛ اختیاری
```

- `libglvnd` هدر `<GLES3/gl3.h>` را می‌دهد که تنها وابستگی build-time بخش
  رندر در اندروید است.
- برای پنجرهٔ گرافیکی، اپ **Termux:X11** را هم نصب کنید و `pkg install termux-x11` .

## ۲. دریافت سورس و ساخت

```sh
git clone <repo-url> KIMIA-ENGINE   # یا انتقال پوشه به گوشی
cd KIMIA-ENGINE
bash Tools/build_termux.sh --deps --no-werror
```

- `--deps` بسته‌های بالا را نصب می‌کند؛ بدون آن فقط می‌سازد.
- `--no-werror` برای اولین ساخت روی aarch64: اگر هشدار جدیدی از clang آمد، build
  متوقف نمی‌شود (هشدارها دیده می‌شوند). بعد از اولین اجرای موفق، بدون این پرچم
  هم امتحان کنید و هشدارها را گزارش دهید.
- `--parallel=2` اگر گوشی کم‌حافظه است (پیش‌فرض: حداکثر ۴).
- همه‌چیز در `.local/termux-build` ساخته می‌شود (خارج از git).

## ۳. اثبات اجرا (بدون صفحهٔ گرافیکی)

```sh
./.local/termux-build/bin/kimia_tests        # suite کامل موتور
./.local/termux-build/bin/kimia_raytrace_cli # رندر CPU موتور
```

suite باید «۱۳۲۲/۱۳۲۲ tests passed» بدهد (یک skip مربوط به پوشهٔ بازی IFS طبیعی است).

## ۴. اجرای پنجره‌ای (اختیاری)

```sh
pkg install termux-x11 sdl2
# اپ Termux:X11 را باز کنید، سپس در Termux:
export DISPLAY=:0
./.local/termux-build/bin/kimia_world_app    # ویرایشگر جهان / صحنه‌ها
./.local/termux-build/bin/kimia_first3d      # نمونهٔ سه‌بعدی
```

اگر SDL2 پیدا نشد، اسکریپت را با `--with-window` دوباره اجرا کنید.

## ۵. عیب‌یابی

| مشکل | راه‌حل |
|---|--- |
| `GLES3/gl3.h: No such file` | `pkg install x11-repo && pkg install libglvnd` |
| خطای warning در build | `--no-werror`؛ لاگ هشدار را بفرستید |
| Killed / کمبود حافظه هنگام ساخت | `--parallel=1` یا `=2`؛ برنامه‌های دیگر را ببندید |
| `pkg` پیدا نمی‌شود | در Termux نیستید؛ یا PATH را بررسی کنید |
| پنجره باز نمی‌شود | اپ Termux:X11 باز باشد و `DISPLAY=:0` تنظیم شده باشد |
| می‌خواهید فقط بسازید و تست نکنید | `--no-smoke` |

## ۶. محدودیت‌های شناخته‌شده

- **بدون GPU test:** مسیر GL با dlopen بارگذاری می‌شود؛ روی گوشی به درایور
  GLES (از طریق Termux:X11/ANGLE یا virgl) نیاز است. مسیرهای CPU (تست‌ها،
  raytracer، رندر نرم‌افزاری) بدون هیچ درایوری کار می‌کنند.
- **عملکرد:** شماره‌های benchmark موتور روی x86-64 به‌دست آمده‌اند؛ عدد گوشی
  معیار عمومی نیست و باید جدا گزارش شود.
- **نسخهٔ وب:** جایگزین بدون نصب، مرورگر گوشی است (build با Emscripten — در
  `Games/street_iran_full/README.md`). تفاوت مسیر native و وب از قبل مستند است.
