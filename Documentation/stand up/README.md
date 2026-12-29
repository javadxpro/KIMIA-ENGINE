# Standup reports

> **خلاصه:** این پوشه برای گزارش‌ها و اسنپ‌شات‌های «مالِ الان» است —
> گزارش وضعیت روزانه/مرحله‌ای و Roadmap. برعکس اسناد مرجع دائمی در
> یک سطح بالاتر (`Documentation/`)، فایل‌های این پوشه تاریخ‌دارند و
> کهنه‌شدنشان طبیعی است؛ سند مرجع باید همیشه به‌روز نگه داشته شود.

This folder holds **time-bound** material: status snapshots, dated
reports, and the roadmap. Everything one level up in `Documentation/`
(Architecture, Physics, Animation, …) is the permanent reference set —
general, always-current, and meant to be updated in place whenever the
code changes.

## Rules

- Name dated reports `YYYY-MM-DD-<topic>.md` (e.g.
  `2026-11-15-status.md`).
- A report here is a snapshot: write what is true *now*, and let it age.
  Do not treat files here as API reference.
- When a report's content becomes permanent knowledge, promote it into
  the parent folder's reference documents and leave a pointer here.

## Current contents

| File | What it is |
|---|---|
| [Roadmap.md](Roadmap.md) | Status snapshot, consolidated limitations, next-step candidates |
| [2026-11-15-status.md](2026-11-15-status.md) | Status report at the stage-47 + documentation-reset point |
