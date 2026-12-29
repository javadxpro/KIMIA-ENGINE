# Games/street_iran_full

> **خلاصه:** بسته‌بندی کامل بازی خیابان ایران؛ فعلاً شامل مدل‌های
> سیاست موقعیتی عصبی آموزش‌دیده (لاگ‌های آموزش و ارزیابی v1/v2 و
> فایل `.kpolicy`) است که runtime فوتبال عصبی از آن‌ها استفاده
> می‌کند.

Full-game packaging directory for Street Iran. Currently it holds the
trained neural position policies under `models/`:

- `ifs-neural-position-v1-*` / `ifs-neural-position-v2-*` — training and
  evaluation logs for the position-policy versions.
- `ifs-neural-v1-evaluation.log` — v1 evaluation record.
- `ifs-neural-position-v2.kpolicy` — the v2 policy artifact consumed
  by the runtime's neural football stack (trained with
  `kimia_train_football`; covered by `NeuralPolicyTests` /
  `FootballOutcomeTests`).

The declarative game manifest is `Games/street_iran.kgame` (validate
with `kimia_kgl`); see `Documentation/StreetIran.md`.
