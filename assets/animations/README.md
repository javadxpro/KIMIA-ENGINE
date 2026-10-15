# کلیپ‌های حرکت

ده کلیپ اسکلتی (FBX بدون مش، سبک Mixamo) که موتور واقعاً به کار می‌برد — هر
کدام به یکی از تریگرهای کاراکتر بسته می‌شود. تریگرها همان نام‌هایی‌اند که
`WorldEditor` خودش می‌زند: حالت‌های گیت (`idle` / `walk` / `run` / `sprint`)
و کنش‌های یک‌باره (`shoot` / `pass` / `tackle` / `save` / `victory` / `defeat`).
بستن کلیپ به تریگر در فایل دنیا انجام می‌شود (`anim "<کلیپ>" "<تریگر>" …`)؛
`Worlds/street_iran.kimia` نمونهٔ کامل است.

| فایل | تریگر | کِی پخش می‌شود |
| --- | --- | --- |
| `goalkeeper/Goalkeeper Idle.fbx` | `idle` | بازیکن ایستاده |
| `pleyer move/walk.fbx` | `walk` | راه رفتن |
| `pleyer move/Jog Forward.fbx` | `run`, `sprint` | دویدن (برای `sprint` با سرعت ۱٫۱۵) |
| `actions/Soccer Penalty Kick.fbx` | `shoot` | شوت |
| `actions/Soccer Pass.fbx` | `pass` | پاس |
| `actions/Soccer Tackle.fbx` | `tackle` | تکل |
| `goalkeeper/Goalkeeper Diving Save.fbx` | `save` | شیرجهٔ دروازه‌بان |
| `reactions/Victory.fbx` | `victory` | تیمِ گل‌زده |
| `reactions/Defeated.fbx` | `defeat` | تیمِ گل‌خورده |
| `actions/Dribble.fbx` | — | دموی `Worlds/anim_demo.kimia` و تست بارگذاری ریگ خام |

`walk.fbx` ریگ مرجع هم هست: `Tools/make_street_character.py` اسکلت
`assets/characters/kid_simple.fbx` را از روی همین فایل می‌سازد.

بقیهٔ پک (رقص‌ها، ۱۴ کلیپ دیگر دروازه‌بان، استرِیف و عقب‌رفتن، افتادن و بلند
شدن، هد و اسپین، …) در نسخهٔ 0.31.6 حذف شد: هیچ تریگری در موتور به آن‌ها
نمی‌رسید و هیچ دنیا یا تستی صدایشان نمی‌زد. تنها تریگر بی‌کلیپ موتور
`stopping` (ایستادن بعد از دویدن) است که فعلاً به `walk` برمی‌گردد؛ اگر
کلیپی برایش یا برای کنش تازه‌ای خواستی، همین‌جا بگذار و در فایل دنیا به
تریگرش ببند.
