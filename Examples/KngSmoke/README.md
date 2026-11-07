# دو مثالِ KNG

- `kng-smoke.kngproj` — یک `main.cpp` و یک دارایی: کوچک‌ترین ورودی‌ای که همهٔ
  مراحل را رد می‌کند (frontend، کامپایل، لینک، بسته‌بندی، checksum، اجرا).
  این را سوئیت می‌زند و روی هر باکسی با یک کامپایلر C++ سبز است.
- `kng-kgl.kngproj` — همان خط تولید روی یک **بازی واقعی**: `Games/street_iran.kgame`
  با پارسر خودِ KGL راستی‌آزمایی می‌شود، مانیفست و world به‌صورت `program` و
  دارایی‌های `assets/{animations,characters,street}` به‌صورت `asset` در بسته
  می‌نشینند، و `host_kgl.cpp` (که `libkimia_kgl.a` و دوستانش را با `link =`
  لینک می‌کند) از **داخل بسته** دوباره validate می‌کند.

```sh
cmake --build build --target kimia_cli -j 8
./build/bin/kimia build --format kng --project Examples/KngSmoke/kng-smoke.kngproj --out build/kng-smoke.kng --run
./build/bin/kimia build --format kng --project Examples/KngSmoke/kng-kgl.kngproj  --out build/kng-street-host.kng --run
```

دومی آرشیوهای بیلد درخت را می‌خواهد، پس `cmake --build build` باید قبلاً اجرا شده
باشد؛ `kng-kgl.kngproj` `root = ../..` دارد چون مسیرهایش را از ریشهٔ مخزن برمی‌دارد.
نکتهٔ ABI: `link =` که باشد، probe اول کامپایلر میزبان را امتحان می‌کند — آرشیوها با
کتابخانهٔ استاندارد همان ساخته شده‌اند و libc++ خودِ zig با آنها لینک نمی‌شود.
