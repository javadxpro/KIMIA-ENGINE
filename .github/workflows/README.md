# GitHub Actions workflows — ARCHIVED, NOT RUNNING

> **خلاصه:** همهٔ فایل‌های این پوشه پسوند `.disabled` دارند و GitHub
> آن‌ها را نمی‌خواند؛ این تصمیم مالک پروژه از نسخهٔ ۰٫۳۰ است. گیت
> مرجع، اجرای محلی است:

Every file in this folder ends in `.disabled`, so GitHub does not read
any of them. That is the owner's decision (free-plan quota) and it has
stood since `0.30`: no push spends Actions minutes, and nothing in this
repository is gated by a green checkmark. **The reference gate is the
local run**:

```bash
bash Tools/run_tests.sh              # Release, -Werror, the whole KGL suite
bash Tools/run_tests.sh --sanitize   # ASan + UBSan
bash Tools/run_tests.sh --tsan       # ThreadSanitizer
```

See `Documentation/Platforms.md` and `Documentation/Testing.md`. The
archived jobs (`ci.yml.disabled`, `windows-exe.yml.disabled`,
`android-apk.yml.disabled`) document what *would* run if renamed back;
they are kept as reference, not as gates.
