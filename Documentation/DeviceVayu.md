# پروندۀ دستگاه کاربر — Xiaomi POCO X3 Pro (`vayu`)

> **هشدار ویرایش:** این سند «اطلاعات دستگاه کاربر» است که در تاریخ **2026-10-14** از جست‌وجوی وب و
> صفحۀ رسمی postmarketOS استخراج و توسط خود کاربر تأیید شده است. **به هیچ وجه بدون درخواست صریح کاربر
> تغییر نکید، خلاصه نکنید، و با سند دیگری ادغامش نکنید.** اگر داده‌ای جدید روی دستگاه اندازه‌گیری شد،
> به‌عنوان بخش تازه به انتهای فایل اضافه شود، نه جایگزین متن موجود.
>
> این فایل صرفاً مرجع سخت‌افزار است؛ دستورالعمل ساخت/اجرای موتور در `Documentation/Termux.md` و
> اعدادِ هزینۀ فریم در `Documentation/Perf.md` است.

## ۱) هویت و مشخصات

`vayu` نام رمز (codename) دستگاه است — واژه‌ای سانسکریت به معنی «باد/هوا» که شیائومی در نام‌گذاری
دستگاه‌هایش استفاده می‌کند. جست‌وجوی تکیِ «vayu» عمدتاً به نتایجِ نامرتبط (خدای هندو، توربین بادی VAYU،
یک شرکت فین‌تک) می‌رسد؛ برای اطلاعات فنی باید `xiaomi-vayu` یا `poco x3 pro` جست‌وجو شود.

| | |
| --- | --- |
| نام / کدنام | POCO X3 Pro — `vayu` (نسخۀ هند: `bhima`) |
| مدل‌ها | M2102J20G / J20SG / J20SY (جهانی)، M2102J20I (هند) |
| SoC | Qualcomm **SM8150-AC Snapdragon 860**، ۷ نانومتری |
| CPU | Kryo 485: ۱×۲٫۹۶ + ۳×۲٫۴۲ + ۴×۱٫۷۸ گیگاهرتز |
| GPU | **Adreno 640** (نسل ۶، `a640`) |
| RAM / Storage | ۶ یا ۸ گیگ LPDDR4X / ۱۲۸ یا ۲۵۶ گیگ **UFS 3.1**، microSD تا ۵۱۲ |
| نمایشگر | ۶٫۶۷″ IPS LCD، 1080×2400 (~395 ppi)، **۱۲۰Hz**، تاچ ۲۴۰Hz، ۴۵۰ nits، HDR10، Gorilla Glass 6 |
| باتری | ۵۱۶۰ mAh، شارژ ۳۳W |
| دوربین | ۴۸MP f/1.8 اصلی + ۸MP اولتراواید ۱۱۹° + ۲MP ماکرو + ۲MP عمق؛ جلو ۱۳MP (بعضی بازارها ۲۰MP) |
| ارتباط | Wi-Fi ac دو باند، BT 5.0 (A2DP/aptX)، NFC (بسته به بازار)، IR blaster، جک ۳٫۵، USB-C 2.0، GPS چند‌مداری + NavIC |
| حسگر | اثرانگشت کنار دستگاه، شتاب‌سنج، ژیروسکوپ، مجاورت، قطب‌نما |
| سیستم‌عامل | Android 11 / MIUI 12 با انتشار؛ آخرین رسمی **Android 13 / MIUI 14** |
| کرنل | Linux **4.19.x** (کرنل downstream کوالکام، نه mainline) |
| سیستم‌عامل فعلی کاربر | **Droidian** (دبیان/Wayland روی کرنل اندروید) |

## ۲) عیب مشهور این دستگاه: «deadboot»

تحلیل انجمن‌ها: **SD860 روی مادربرد بازیافتیِ X3 NFC لحیم شده، و آن برد برای حرارت ۸۶۰ طراحی نشده**؛
گرمای مکرر ← ترک‌خوردن لحیم‌های زیر SoC ← قطع ارتباط CPU/RAM/UFS. هر سه می‌توانند هدف باشند و `vayu` و
`bhima` هر دو مصیبت‌دیده‌اند.

علائم مستند: بوت‌لوپ، صفحهٔ سیاه با فقط ~۱۵۰mA کشیدن روی شارژر، **بوت‌شدن اگر با انگشت روی ناحیۀ پردازنده
فشار داده شود**، مرگ ناگهانی بدون داغیِ محسوس. مرّمش معمولاً **reball** (حدود ۵۰ دلار) است ولی بسیاری
گزارش کرده‌اند چند هفته/ماه دوام می‌آورد، نه همیشه. در صفحۀ postmarketOS، از ۱۸ دارندۀ ثبت‌شده چندتایشان
همین را نوشته‌اند: «x3 with CPU DIED»، «Need reboll SoC»، «secondary device 6/128 … mobo is dying».

**پیامد عملی برای کار روی این دستگاه:** کامپایل/CMake روی گوشی و رندر llvmpipe دقیقاً بارِ حرارتیِ
همه‌هسته‌ای‌اند — همان چیزی که این دستگاه تحملش کم است. `cmake --build build -j2` (نه `$(nproc)`)،
پشتِ فلزی/خنک، و **پشتیبان‌گیری از `/home`** پیش از هر آزمایش سنگین. اگر علائم بالا دیده شد، اول داده
نجات داده شود، بعد reball.

## ۳) وضعیت لینوکس روی همین دستگاه

صفحۀ رسمی postmarketOS: `Xiaomi POCO X3 Pro (xiaomi-vayu)` — رده `testing`،
**«(Close to) Mainline: yes»**، پکیج `device-xiaomi-vayu` + کرنل `linux-postmarketos-qcom-sm8150` +
`firmware-xiaomi-vayu`.

- **کار می‌کند:** نمایشگر، تاچ، **3D Acceleration**، باتری/شارژ، Wi-Fi، Bluetooth، فلش دوربین (LED)،
  USB networking، فلش با `pmbootstrap flasher`، FDE با `unl0kr`، USB OTG.
- **ناتمام:** صدا (Partial). **خراب:** اثرانگشت (Broken).
- **تست‌نشده:** دوربین اصلی، GPS، NFC، حسگرها، مودم/تماس/SMS/دیتا، حافظۀ داخلی، SD.
- حکم صریح صفحۀ نصب: «فعلاً برای استفاده به‌عنوان **سرور** مناسب است» — و توصیه کرده اگر دستگاه همیشه به
  شارژر است، ولتاژ/سقف شارژ پایین آورده شود.
- یک نسخۀ جامعۀ `pmaports` برای `xiaomi-vayu` می‌گوید صریحاً: **experimental، مودم کار نمی‌کند**.

**دو واریانت پنل دارد و این مهم است:**

| پنل | کدنام DT |
| --- | --- |
| Huaxing/CSOT | `dsi_j20s_42_02_0b_video_display` |
| Tianma | `dsi_j20s_36_02_0a_video_display` |

تشخیص از `cat /proc/cmdline` با خواندن مقدار `msm_drm.dsi_display0=`. کرنل/DTB اشتباه = صفحهٔ سیاه.
در postmarketOS برای هر پنل پکیج جدا هست: `device-xiaomi-vayu-kernel-huaxing` و `-kernel-tianma`.

سرنوشت Droidian روی این دستگاه: در همان صفحۀ wiki، کاربر «David» یادداشت «Testing with Droidian» و کاربر
«Tiarei111» یادداشت «main device 8/256 **runs droidian as daily driver**» دارد — یعنی کاربر تنها نیست و
۸/۲۵۶ بهترین چیدمان برای Droidian روی vayu است. (همچنین کسی Gentoo روی Halium می‌اندازد، و LineageOS
22.2 با بوت‌لودر آنلاک.)

## ۴) جزئیات فلش و پارتیشن

`vayu` **A-only** است (سوپر‌پارتیشن با `system/vendor/odm/product/system_ext` روی `dm-*`) — نه A/B، پس
فلش Droidian یعنی نوشتن داخل `super` + یک `boot`، و اسلات دوم برای rollback وجود ندارد. گره‌های کلیدی:
`boot -> sde49`، `recovery -> sda28`، `dtbo -> sde45`، `vbmeta -> sde10`، `userdata -> sda32`،
`super -> sda23`، `persist -> sdf7`، و `androidboot.bootdevice=1d84000.ufshc` (تأیید UFS).
`androidboot.verifiedbootstate=orange` یعنی بوت‌لودر آنلاک.

ورود به حالت فلش: VolUp+Power = recovery، VolDown+Power = fastboot. اگر دستگاه کاملاً مرده/خاموش شد،
مسیر نجات **EDL** است نه fastboot.

## ۵) هرچه از این اطلاعات به GPU و موتور مربوط است

1. **`3D Acceleration: Works`** در همان جدول یعنی a640 روی این دستگاه با Mesa کار می‌کند — ولی آنجا روی
   کرنل شبه‌mainline با rgsl/dma-heap است، نه کرنل ۴٫۱۹ِ KGSLِ اندروید که Droidian استفاده می‌کند.
2. `Adreno 640` در `src/freedreno/common/freedreno_devices.py` همان فورکِ Mesa برای اندروید
   (`lfdevs/mesa-for-android-container`) تعریف کامل دارد (`CHIP.A6XX`, `num_ccu = 2`)؛ جدولِ «tested» آن
   فورک از خانوادۀ 6xx فقط **Adreno 660** را ثبت کرده، پس ۶۴۰ = «احتمالاً پشتیبانی‌شده، گزارش‌نشده».
3. **مانع واقعی نسل ۶، تخصیص حافظه است نه رسترایز:** `src/freedreno/drm/kgsl/kgsl_bo.c` (شاخۀ
   `dev/adreno-main`) فقط `"/dev/dma_heap/system"` را باز می‌کند و در غیر این صورت به `/dev/ion` با ساختار
   **۲۰ بایتی** mainline می‌رود؛ کرنل ۴.۱۹ کوالکام فیلد `align` دارد، پس `ION_IOC_ALLOC` شمارهٔ جور
   نمی‌گیرد و خطای `kgsl_bo_new_dmabuf:255: Failed to allocate dma-buf (Inappropriate ioctl for device)` +
   segfault می‌دهد (همان چیزی که روی Adreno 630 گزارش شده). راهِ دورزدن: ساخت symlink به
   `"/dev/dma_heap/qcom,system"`، نه بازسازی Mesa.
4. **کرنل ۴.۱۹ = نسخه‌های جدید Mesa انتظار نداشته باش:** برای Adreno 6xx خود maintainer نسخۀ `25.x.x` را
   توصیه کرده، و نسخۀ `27.0.0-devel` روی Wayland افت کارایی چندبرابری گزارش دارد.
5. **۶ یا ۸ گیگ RAM و UFS 3.1:** `--width 640 --height 480` با انکد JPEG روی این دستگاه جا می‌شود؛ ولی
   حالت فعلی `posed characters 0` است، پس هزینۀ skinning در اعداد `Perf.md` نیست.
6. **۱۰۸۰×۲۴۰۰@۱۲۰Hz:** پرکردنِ کل صفحه روی llvmpipe ناممکن است؛ پس `480×360` برای حالت استریم سرور عددِ
   درستی است، نه تنبلی.

### چک‌لیست تشخیص روی همین دستگاه
```sh
cat /sys/class/kgsl/kgsl-3d0/gpu_model   # انتظار: Adreno (TM) 640
uname -r                                 # کرنل 4.19.x → مسیر ION
ls -l /dev/dma_heap/ /dev/ion 2>&1       # «system» هست یا فقط «qcom,system»؟
cat /etc/debian_version                  # 13/trixie لازم است؛ 12/bookworm با آن .debها جور نیست
cat /proc/cmdline | tr ' ' '\n' | grep dsi_display0   # واریانت پنل
glmark2-es2 2>&1 | tail -3               # خط پایه روی llvmpipe — برای مقایسۀ «بعد»
```

## ۶) منابع (همان‌ها که این داده از آن‌ها آمد)
- `https://wiki.postmarketos.org/wiki/Xiaomi_POCO_X3_Pro_(xiaomi-vayu)` — جدول سخت‌افزار/قابلیت‌ها،
  پنل‌ها، پارتیشن‌ها، یادداشت‌دارندگان دستگاه.
- `https://github.com/utsugi-pmos/utsugi-pmaports` — «vayu: experimental, the modem does not work».
- `https://repology.org/project/device-xiaomi-vayu/packages` — پکیج‌های tianma/huaxing.
- `https://github.com/TheXPerienceProject/android_device_xiaomi_vayu` و
  `https://github.com/RR-pixel/vayu` — SD860 + Adreno 640 (تأیید کنندۀ اینکه Adreno 620 برای vayu غلط است).
- `https://www.reddit.com/r/PocoPhones/comments/yn958y/`، `/18famej/`، `/1diff2k/`، `/1capb7b/` —
  مسئلۀ deadboot/حرارت و reball.
- `https://github.com/lfdevs/mesa-for-android-container` (README، issue #106، #83، #111) — سازگاری
  Adreno 6xx با KGSL و محدودیت ساختار ION.
