# بازتولید شواهد ممیزی

مبنا: commit `833bdff0a5af6e9973c95f0300522852ac867b31`، Linux x64، GCC 12.2.
فرمان‌ها از ریشهٔ مخزن اجرا شوند. خروجی‌ها فقط زیر `build/` نوشته می‌شوند.
این probeها مشاهدات را چاپ می‌کنند؛ **runner تست استاندارد یا آزمون PASS/FAIL خودکار نیستند**.
پس از اصلاح موتور باید نتیجهٔ مورد انتظار و regression assertion مستقل تعریف شود.

## ۱. ساخت و تست عادی

```sh
cmake --build build -j2
build/bin/KTests run Tests/engine.kgltest --root "$PWD" --build-dir "$PWD/build"
```

KTests بستهٔ `build/kng-smoke.kng` را می‌سازد؛ probe اول به همان نیاز دارد.
برای محیط بدون build موجود، `bash Tools/run_tests.sh` مسیر configure/build/test است.
در این ممیزی build موجود به‌روز شد؛ clean build بومی از صفر ادعا نشده است.

## ۲. Core/Scene/Runtime/Net/KNG

```sh
mkdir -p build/audit-2026-11-15
g++ -std=c++17 \
  -IEngine/Core/include -IEngine/Math/include -IEngine/Scene/include \
  -IEngine/Runtime/include -IEngine/Net/include -IEngine/KNG/include \
  Documentation/Audits/2026-11-15/repro.cpp \
  Engine/Scene/src/Scene.cpp Engine/Core/src/Time.cpp \
  Engine/Runtime/src/RuntimeLoop.cpp Engine/Net/src/NetSession.cpp \
  Engine/KNG/src/KngRuntime.cpp Engine/KNG/src/KngFormat.cpp \
  -o build/audit-2026-11-15/repro
build/audit-2026-11-15/repro
```

این برنامه یک بایت از نسخهٔ **آزمایشی استخراج‌شده در پوشهٔ audit** را عوض می‌کند،
نه بستهٔ مبنا یا فایل‌های پروژه. `run` تنها با `dryRun=true` فراخوانی می‌شود؛
فایل تغییریافته اجرا نمی‌شود.

## ۳. اتصال World/Input/Logic

```sh
g++ -std=c++17 $(find Engine -type d -name include -printf '-I%p ') \
  Documentation/Audits/2026-11-15/world-repro.cpp \
  -Wl,--start-group build/libkimia*.a -Wl,--end-group -lpthread -ldl \
  -o build/audit-2026-11-15/world-repro
build/audit-2026-11-15/world-repro
```

این فرمان مخصوص Linux/GNU linker و build استاتیک فعلی است. World اصلی روی دیسک
ذخیره/بازنویسی نمی‌شود؛ فقط state نمونهٔ درون حافظه تغییر می‌کند.

## ۴. بستهٔ checksum-valid ولی غیر‌بومی

این آزمایش نشان‌دهندهٔ شکستن امضای امنیتی نیست؛ FNV امضای امنیتی نیست و فرمت
آن را چنین معرفی نکرده است. نقص، صدا نزدن native-image validator در CLI/runtime است.

```sh
python3 - <<'PY'
from pathlib import Path
import struct
b = bytearray(Path('build/kng-smoke.kng').read_bytes())
n = struct.unpack_from('<Q', b, 16)[0]
off = struct.unpack_from('<Q', b, 24)[0]
lines = b[52:52+n].decode().splitlines()
def fnv(data):
    value = 14695981039346656037
    for byte in data:
        value = ((value ^ byte) * 1099511628211) & ((1 << 64) - 1)
    return value
for i, line in enumerate(lines):
    fields = line.split('\t')
    if fields[0] == 'file' and fields[2] == 'payload':
        size = int(fields[3])
        pos = off + int(fields[5])
        data = b'#!/bin/sh\nexit 0\n'.ljust(size, b' ')
        assert len(data) == size
        b[pos:pos+size] = data
        fields[4] = f'0x{fnv(data):016x}'
        lines[i] = '\t'.join(fields)
index = ('\n'.join(lines) + '\n').encode()
assert len(index) == n
b[52:52+n] = index
struct.pack_into('<Q', b, 40, fnv(index))
out = Path('build/audit-2026-11-15/non-native.kng')
out.parent.mkdir(parents=True, exist_ok=True)
out.write_bytes(b)
PY
build/bin/kimia_kng verify build/audit-2026-11-15/non-native.kng
build/bin/kimia_kng run build/audit-2026-11-15/non-native.kng \
  --dir build/audit-2026-11-15/non-native-run --fresh --dry-run
```

خروجی مشاهده‌شده پیش از اصلاح:

```text
 ok  build/audit-2026-11-15/non-native.kng — 2 entries, 18.4 KiB stored, payload is a native image for linux-x64
would run build/audit-2026-11-15/non-native-run/kng-smoke in build/audit-2026-11-15/non-native-run
```

**بستهٔ دست‌کاری‌شده را اجرا نکنید؛ در این ممیزی نیز اجرا نشده است.**

## ۵. مرورگر و sanitizer

دستورهای آماده‌سازی ابزار وب در `Documentation/WebGL.md` و نتیجهٔ این نوبت در
`ENGINE_REVIEW_FA.md` است. برای browser test باید سرور static خروجی WebGL فعال باشد:

```sh
node Tools/check_web_engine_browser.cjs build/wasm-browser \
  http://127.0.0.1:18087/kimia_webgl.html build/audit-2026-11-15/webgl.png
```

فرمان sanitizer اجراشده در این نوبت:

```sh
cmake --build build-san -j2
ASAN_OPTIONS=detect_leaks=1 build-san/bin/KTests run Tests/engine.kgltest \
  --root "$PWD" --build-dir "$PWD/build-san"
```

cache موجود `KIMIA_SANITIZE=ADDRESS_UNDEFINED`، `Release` و `WERROR=ON` داشت.
برای راه‌اندازی تازه می‌توان از `bash Tools/run_tests.sh --sanitize` استفاده کرد.
این تست، GLهای skip‌شده را اجراشده نمی‌کند و به‌تنهایی یافتهٔ ایستای A03 را رد نمی‌کند.
