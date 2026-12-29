# assets/ifs

> **خلاصه:** پک دارایی IFS بازی خیابانی: بافت‌های زمین و توپ،
> کاراکترها، انیمیشن‌ها، موسیقی و جلوه‌های صوتی و UI. نسخهٔ موبایل
> بافت‌ها در `mobile/` جدا نگه داشته می‌شود.

IFS asset pack for the street-iran game content:

| Path | Contents |
|---|---|
| `*.png` (root) | Ground/ball albedo textures (asphalt, sidewalk, ball equirect) |
| `mobile/` | Mobile-sized variants of the root textures |
| `characters/`, `animations/` | Character and animation content |
| `musics/`, `SoundEffects/` | Music and sound effects |
| `UI/` | UI assets, including the vendored Vazirmatn font (`UI/font/vazirmatn/` — third-party, its own README/changelog kept as-is) |

Consumed by the web/mobile builds; see `Documentation/Platforms.md`
for the (unverified-by-native-gate) status of those paths.
