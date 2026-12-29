# assets/animations

> **خلاصه:** کتابخانهٔ کلیپ‌های انیمیشن خام/منبع در چهار گروه:
> اکشن‌ها، حرکت دروازه‌بان، حرکت بازیکن و واکنش‌ها. کلیپ نهایی
> شیپ‌شدهٔ runtime در `assets/characters/` است (فرمت KANIM).

Source animation clips, grouped by purpose:

| Folder | Contents |
|---|---|
| `actions/` | Action clips (strikes and similar event animations) |
| `goalkeeper/` | Goalkeeper movement/action clips |
| `pleyer move/` | Player locomotion source clips (folder name as shipped) |
| `reactions/` | Reaction clips |

These are authoring sources. The runtime consumes converted KANIM
clips under `assets/characters/` (see `Documentation/Assets.md`);
convert/regenerate there rather than referencing these files directly
from worlds.
