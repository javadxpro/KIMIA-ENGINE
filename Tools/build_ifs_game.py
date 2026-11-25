#!/usr/bin/env python3
"""Assemble the full pinned IFS source pack and a playable native project.

No source asset is omitted or overwritten. Derived geometry is separate.
The output is a development game project, not a claim of device certification.
"""
from __future__ import annotations
import argparse
import hashlib
import json
import math
import os
import shlex
from pathlib import Path
import shutil
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def verify(source: Path, manifest: dict) -> list[dict]:
    files = manifest['files']
    for entry in files:
        path = source / entry['path']
        if path.is_symlink() or not path.is_file() or path.stat().st_size != entry['size']:
            raise ValueError(f"Missing or wrong-size IFS asset: {entry['path']}")
        digest = hashlib.sha1(f"blob {entry['size']}\0".encode())
        with path.open('rb') as stream:
            for chunk in iter(lambda: stream.read(1024 * 1024), b''):
                digest.update(chunk)
        if digest.hexdigest() != entry['git_blob_sha1']:
            raise ValueError(f"Changed IFS asset: {entry['path']}")
    return files


def normalize_obj(source: Path, destination: Path, width: float, texture: str | None = None) -> None:
    lines = source.read_text(encoding='utf-8-sig').splitlines()
    points = [list(map(float, line.split()[1:4])) for line in lines if line.startswith('v ')]
    if not points or any(not math.isfinite(v) for point in points for v in point):
        raise ValueError(f'Invalid geometry: {source}')
    low = [min(p[i] for p in points) for i in range(3)]
    high = [max(p[i] for p in points) for i in range(3)]
    if high[0] <= low[0]:
        raise ValueError(f'Zero-width geometry: {source}')
    scale = width / (high[0] - low[0])
    center = [(low[0] + high[0]) / 2, low[1], (low[2] + high[2]) / 2]
    out = ['# Derived from the unchanged IFS original; uniform scale, bottom centered.']
    if texture:
        out += [f'mtllib {destination.stem}.mtl', 'usemtl IFS']
        destination.with_suffix('.mtl').write_text(f'newmtl IFS\nKd 1 1 1\nmap_Kd {texture}\n')
    for line in lines:
        if line.startswith('v '):
            point = list(map(float, line.split()[1:4]))
            out.append('v ' + ' '.join(format((point[i] - center[i]) * scale, '.17g') for i in range(3)))
        elif not line.startswith(('mtllib ', 'usemtl ')):
            out.append(line)
    destination.write_text('\n'.join(out) + '\n')


def quote(value: str) -> str:
    return '"' + value.replace('\\', '\\\\').replace('"', '\\"') + '"'


def world_text() -> str:
    # Keep the existing tested scoring/collision court, replace decorative proxies.
    lines = ['# KIMIA scene v5', '# world name IFS-Full', '# profile ai-seed 752', '# profile contact on', '# ball type fantasy', '# env asphalt']
    keep = ('Ground', 'Court', 'Line', 'Circle', 'Spot', 'GoalS', 'GoalN')
    for line in (ROOT / 'Worlds/kooche_abuzar.kimia').read_text().splitlines():
        if line.startswith('# profile '):
            if not line.startswith(('# profile team ', '# profile ai-seed ', '# profile contact ')):
                lines.append(line)
        elif line.startswith('e '):
            name = line.split('"')[1]
            if name.startswith(keep):
                line = line.replace('assets/ifs/abuzar_asphalt_albedo.png', 'IFS-source/assets/models/maps/textures/abuzar_asphalt_albedo.png')
                lines.append(line)
    lines += ['# profile team 6',
              'e "AbuzarMap" mesh cube meshfile "derived/abuzar.obj" pos 0 -0.42 0 scale 1 1 1 rot 0 0.7071067811865475 0 0.7071067811865476 rough 0.9',
              'e "NetSouth" mesh cube meshfile "derived/goal.obj" pos 0 0 -11 scale 1 1 1 rough 0.5',
              'e "NetNorth" mesh cube meshfile "derived/goal.obj" pos 0 0 11 scale 1 1 1 rot 0 1 0 0 rough 0.5',
              'e "Ball" mesh sphere pos 0 0.15 0 scale 0.3 0.3 0.3 texture "IFS-source/assets/models/maps/textures/football_ball_albedo_equirectangular.png" rough 0.3']
    bindings = [('goalkeeper/Goalkeeper Idle', 'idle', 'loop'), ('pleyer move/walk', 'walk', 'loop'),
                ('pleyer move/Jog Forward', 'run', 'loop'), ('pleyer move/Jog Forward', 'sprint', 'loop'),
                ('actions/Soccer Penalty Kick', 'shoot', 'once'), ('actions/Soccer Pass', 'pass', 'once'),
                ('actions/Soccer Tackle', 'tackle', 'once'), ('goalkeeper/Goalkeeper Diving Save', 'save', 'once'),
                ('reactions/Victory', 'victory', 'once'), ('reactions/Defeated', 'defeat', 'once')]
    teams = [['Adam', 'Alex', 'Bryce', 'David', 'Dummy', 'James'],
             ['Lewis', 'Ninja', 'Pete', 'Shannon', 'Swat', 'remy']]
    for team, members in enumerate(teams, 1):
        for slot, name in enumerate(members):
            role = 'Player' if team == 1 and slot == 5 else f'Team{team}Slot{slot}'
            model = f'IFS-source/assets/models/characters/team-{chr(64 + team)}/{name}.fbx'
            scale = 0.5 if name == 'remy' else 1.0
            line = f'e {quote(role)} mesh cube pos 0 0.5 7.2 scale {scale} {scale} {scale} meshfile {quote(model)} rough 0.6'
            for clip, trigger, loop in bindings:
                line += f' anim {quote(clip.split("/")[-1])} {quote(trigger)} {loop} 1 {quote("IFS-source/assets/models/animations/" + clip + ".fbx")}'
            lines.append(line)
    sounds = [('Kick_01.wav', 'kick'), ('Kick_03.wav', 'pass'), ('GoalHorn.wav', 'goal'),
              ('Whistle_Start.wav', 'whistle'), ('Slide_01.wav', 'tackle'), ('NetSwish.wav', 'save')]
    line = 'e "IFSAudio" mesh cube pos 0 -100 0 scale 0.001 0.001 0.001'
    for file, trigger in sounds:
        line += f' sound {quote("IFS-source/assets/SoundEffects/" + file)} {quote(trigger)} 1'
    lines.append(line)
    return '\n'.join(lines) + '\n'


def launcher_text(binary_name: str) -> str:
    executable = shlex.quote('./bin/' + binary_name)
    return ('#!/usr/bin/env bash\nset -euo pipefail\ncd "$(dirname "$0")"\nexec ' + executable +
            ' --play Worlds/ifs_full.kimia --assets . --music-dir IFS-source/assets/musics'
            ' --ai-model models/ifs-neural-v1.kpolicy --ai-alt-model models/ifs-neural-position-v2.kpolicy --no-intro "$@"\n')


def assemble(source: Path, destination: Path, binary: Path) -> dict:
    manifest = json.loads((ROOT / 'Tools/ifs_source_manifest.json').read_text())
    files = verify(source, manifest)
    if destination.exists():
        raise ValueError('Output exists; choose a new directory (never overwrite a game)')
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='.ifs-game-', dir=destination.parent) as temporary:
        stage = Path(temporary) / 'game'
        for entry in files:
            target = stage / 'IFS-source' / entry['path']
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(source / entry['path'], target)
        (stage / 'derived').mkdir()
        normalize_obj(source / 'assets/models/maps/map1H.obj', stage / 'derived/abuzar.obj', 24,
                      '../IFS-source/assets/models/maps/textures/pam1H.jpg')
        normalize_obj(source / 'assets/models/ground objects/football goal.obj', stage / 'derived/goal.obj', 4.4)
        (stage / 'Worlds').mkdir()
        (stage / 'Worlds/ifs_full.kimia').write_text(world_text())
        (stage / 'bin').mkdir()
        shutil.copy2(binary, stage / 'bin' / binary.name)
        (stage / 'models').mkdir()
        shutil.copy2(ROOT / 'Games/street_iran_full/models/ifs-neural-v1.kpolicy',
                     stage / 'models/ifs-neural-v1.kpolicy')
        shutil.copy2(ROOT / 'Games/street_iran_full/models/ifs-neural-v1-training.log',
                     stage / 'models/ifs-neural-v1-training.log')
        shutil.copy2(ROOT / 'Games/street_iran_full/models/ifs-neural-v1-evaluation.log',
                     stage / 'models/ifs-neural-v1-evaluation.log')
        for name in ('ifs-neural-position-v2.kpolicy', 'ifs-neural-position-v2-training.log',
                     'ifs-neural-position-v2-evaluation.log', 'ifs-neural-position-v1-comparison.log',
                     'ifs-neural-v1-pass-proximity.log', 'ifs-neural-v2-pass-proximity.log'):
            shutil.copy2(ROOT / 'Games/street_iran_full/models' / name, stage / 'models' / name)
        catalog = {'source': manifest['repository'], 'commit': manifest['commit'], 'files': files,
                   'total_bytes': sum(e['size'] for e in files),
                   'music': [e['path'] for e in files if e['path'].startswith('assets/musics/') and e['path'].endswith('.mp3')],
                   'status': 'full-source-pack; native development integration; device validation pending'}
        (stage / 'asset-catalog.json').write_text(json.dumps(catalog, ensure_ascii=False, indent=2) + '\n')
        launcher = stage / 'play.sh'
        launcher.write_text(launcher_text(binary.name))
        launcher.chmod(0o755)
        (stage / 'README.md').write_text('''# فوتبال خیابونی ایران — پروژهٔ کامل IFS

تمام ۴۳۸ فایل منبع، بدون حذف یا کاهش کیفیت، در IFS-source قرار دارند.
asset-catalog.json فهرست کامل، موسیقی‌ها و hash منبع را نگه می‌دارد.

اجرا: `bash play.sh --port 8080`؛ سپس صفحهٔ سرویس را باز کنید.
برای پنجرهٔ مستقل باید binary با SDL2 ساخته شود: `bash play.sh --desktop`.
هر دو مدل آزمایشی با راه‌انداز بارگذاری می‌شوند؛ حالت پیش‌فرض کد و مدل
پیش‌فرض «پایه» است. از صفحه می‌توان حالت شبکه و مدل «دوم (آزمایشی)» را
انتخاب کرد. مدل پایه فقط شوت/پاس/حمل قانونی را انتخاب می‌کند؛ مدل دوم
جاگیری عرضی پشتیبان را نیز انتخاب می‌کند. نقش، عمق و گیرنده همچنان
قانون‌محورند. در ارزیابی محدود برتری مدل دوم ثابت نشد، پس پیش‌فرض پایه است.
برای پنجرهٔ مستقل یا انتخاب در شروع، همچنان می‌توان اجرا کرد:
`bash play.sh --ai-model models/ifs-neural-position-v2.kpolicy --ai neural`.
آموزش آفلاین است، نه یادگیری زنده؛ کیفیت رقابتی ثابت نشده و در بازی شبکه‌ای
lockstep غیرفعال است. انتخاب پس از بستن بازی ذخیره نمی‌شود.

این یک مونتاژ توسعه است، نه نسخهٔ نهایی تأییدشده روی گوشی یا Windows/WASM.
دارایی‌های نقشهٔ اول، دروازه، تکسچر توپ، ۱۲ کاراکتر و انیمیشن‌ها/صداهای رویداد
به صحنه وصل‌اند. متریال سطوح در مدل‌های متحرک حفظ می‌شود؛ این مسیر draw و کپی
بیشتری دارد و عملکرد گوشی و تأیید دیداری هنوز انجام نشده است.
نقشه‌های جایگزین، مدل توپ FBX، داور و همهٔ موسیقی‌ها نیز
در پک و کاتالوگ حاضرند؛ انتخاب و پخش حلقه‌ای موسیقی در صفحهٔ مرورگر انجام می‌شود.
پخش با لمس/کلیک آغاز می‌شود؛ حالت خودکار دستهٔ منو، نیمهٔ ساعت و گل طلایی
را انتخاب می‌کند و انتخاب دستی نیز باقی است. تقسیم ساعت مکانیک نیمه نیست؛
تورنمنت حالت خودکار مجزا ندارد و دستی انتخاب می‌شود؛ دستهٔ خالی به همهٔ قطعات fallback دارد.
صدا در پنجرهٔ مستقل --desktop با این مسیر تأیید نشده و پخش از مرورگر است.
هیچ فایلِ حاضر در کاتالوگ را به‌معنی بارگذاری همزمان همهٔ دارایی‌ها نگیرید.
''')
        # Recheck the actual copied bytes, not merely the downloaded source.
        verify(stage / 'IFS-source', manifest)
        os.rename(stage, destination)
    return catalog


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--binary', type=Path, default=ROOT / 'build/bin/kimia_world')
    args = parser.parse_args()
    try:
        if not args.binary.is_file():
            raise ValueError('Build kimia_world first')
        catalog = assemble(args.source.resolve(), args.out.absolute(), args.binary.resolve())
        print(f"Full pack: {len(catalog['files'])} verified files, {catalog['total_bytes']} source bytes -> {args.out}")
    except (OSError, ValueError, KeyError) as error:
        parser.exit(1, f'IFS game assembly failed: {error}\n')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
