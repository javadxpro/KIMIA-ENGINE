---
name: kimia-engine-dev
description: Maintain and extend KIMIA-ENGINE safely: verified local native gate (1412 tests), explicitly unverified WebGL/device paths, and the Street Iran demo workflow. Documentation was rewritten in the stage-47 reset — start from Documentation/README.md.
---

# مهارت توسعهٔ KIMIA-ENGINE

## هدف و زمینه

این مهارت روال سریع و امن توسعهٔ موتور و دموهای «فوتبال خیابونی ایران» است.
نقطهٔ شروع هر کار: `Documentation/README.md` (فهرست اسناد) و بعد سند
زیرسیستم مربوط (`Documentation/Architecture.md`، `Physics.md`،
`Animation.md` و…). اسناد جدید دوزبانه‌اند: خلاصهٔ فارسی اول هر سند،
متن انگلیسی هم‌سبک کد.

وضعیت فعلی (مرحلهٔ ۴۷): سوئی تست native برابر **1412/1412 پاس** است؛
پشتهٔ انیمیشن (KCHAR/KANIM، gait کامل با Start/Turn/Backward، Foot
Lock، ‏Two-Bone IK با جهت کف پا، ‏Pelvis Tilt/Drop، ‏Stride/Motion
Warping، ‏Inertialization، ‏Motion Matching) روی معماری موجود کامل
است و مسیر FBX دست‌نخورده مانده.

## شروع هر نشست

1. از ریشهٔ مخزن اجرا کنید و وضعیت را ببینید: `git status` و آخرین کامیت.
2. سند زیرسیستم مربوط را بخوانید؛ به‌ویژه محدودیت‌های صریح داخلش
   (مثلاً riser در `Documentation/Physics.md`).
3. قبل از هر تغییر رفتاری: baseline ثبت کنید
   (`build/bench*/baseline_<commit>.txt` از اجرای بنچ روی HEAD فعلی).

## گیت مرجع (محلی — Actions غیرفعال است)

```sh
bash Tools/run_tests.sh               # گیت کامل: Release، ‏-Werror
bash Tools/run_tests.sh --sanitize    # ASan + UBSan
./build/bin/kimia_tests <substring>   # اجرای فیلتری سریع، مثلاً foot_lock
```

- **exit status بیلد را همیشه چک کنید.** پایپ‌کردن خروجی بیلد به `grep`
  می‌تواند خطای کامپایل را پنهان کند و باینری قدیمی «پاس» کاذب بدهد.
- بعد از افزودن فایل تست جدید، CMake را دوباره configure کنید وگرنه
  فایل جدید ساخته نمی‌شود.
- فریم‌ورک تست `Tests/include/kimia_test.h` است (`KIMIA_TEST(...)`).
- مسیر WebGL/دستگاه با گیت native تأیید **نمی‌شود**؛ آن را verified
  اعلام نکنید.

## KGL و KTests

- فرانت‌اند KGL بومی C++ در `Engine/KGL/` است؛ مانیفست `.kgame` فعلاً
  به target وب و Street Iran محدود است.
- اعتبارسنجی: `build/bin/kimia_kgl validate Games/street_iran.kgame --root .`
- اجرای سوئی KGL: `build/bin/KTests run Tests/engine.kgltest --root . --build-dir build`
  (تارگت CMake به نام `check` همین را صدا می‌زند؛ CTest استفاده نمی‌شود).
- `.kgltest` فرمان‌های trusted developer اجرا می‌کند؛ sandbox بازی نیست.
  target/world جدید را بدون engine support و تست واقعی «پشتیبانی‌شده»
  اعلام نکنید.

## قواعد کاری (درس‌های آموخته‌شده)

- قابلیت موجود را از صفر بازنسازی نکنید؛ اول کد و معماری فعلی را بخوانید.
- فقط API/Stub نسازید — پیاده‌سازی واقعی + تست واقعیِ اجراشده.
- معیارهای کیفیتی با mean/p95 روی پنجرهٔ settled سنجیده می‌شوند؛
  `max` لحظه‌ای (teleport، ورود به tread) معیار معتبر نیست.
- روی یک فایل، ویرایش موازی انجام ندهید؛ بعد از هر ویرایش با grep
  راستی‌آزمایی کنید.
- محدودیت فنی هست؟ صریح بنویسید و گزارش دهید؛ ادعای تکمیلِ ناقص ممنوع.
- دنیای تست را با اسکریپت سازنده‌اش بازتولید کنید
  (مثلاً `Tools/build_anim46_test_world.py`)، نه ویرایش دستی.
- در تست‌های انیمیشن: پروتکل descending برای پله‌ها (صعود riser در
  فیزیک گیر می‌کند)، توپ را در بازی نگه دارید (پارک بیرون زمین =
  kickoff reset وسط درایو)، نمونه‌گیری phase را داخل پنجرهٔ gait درست
  انجام دهید، و پروب سرعت فنر Inertialization را با پنجرهٔ حدود ۱ms بگیرید.
- **Physics Engine و مسیر FBX را بدون درخواست صریح کاربر تغییر ندهید.**
