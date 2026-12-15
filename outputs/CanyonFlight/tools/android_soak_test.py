"""Long multi-scenario test of the Android build on a phone or tablet over adb.

Pushes a scenario script (default tests/android_soak.txt) as the game's
autotest.txt, starts it with autotest.go, and watches the device every
minute: thermal status, battery level and temperature, the game's process and
its graphics quality changes. If the game dies before the run ends, the cases
already finished are kept and the rest are started again (up to --restarts
times). At the end the results are pulled and a report.md is written:

    python -P outputs/CanyonFlight/tools/android_soak_test.py [--script FILE]
        [--parts ABCDEFG] [--out DIR] [--serial ID] [--restarts 3] [--min-battery 10]

Per case the game writes <name>_NN.bmp shots, _profile.csv (frame times),
_scene.csv, _dyn.csv and a summary block in done.txt (FPS, p95, worst frame,
scenery load time, graphics level). The part is a case name's first letter.
Only one device may be connected unless --serial is given.
"""
import argparse, datetime, os, re, subprocess, sys, time
from pathlib import Path
DATA = Path(os.environ.get('CF_DATA', 'CirrusFlightData'))  # local data root (photos, caches, builds)

PACKAGE = 'com.threedmicroflight.app'
FILES = f'/sdcard/Android/data/{PACKAGE}/files'
ADB = Path(os.environ.get('ANDROID_SDK') or os.environ.get('ANDROID_HOME') or os.environ.get('ANDROID_SDK_ROOT') or 'android-sdk') / 'platform-tools' / 'adb.exe'
HERE = Path(__file__).resolve().parent
SERIAL = []


def adb(*args, check=True, timeout=120):
    r = subprocess.run([str(ADB), *SERIAL, *args], capture_output=True, text=True, timeout=timeout,
                       encoding='utf-8', errors='replace')
    if r.returncode and check:
        sys.exit(f"adb {' '.join(args)} failed:\n{r.stdout}{r.stderr}")
    return r.stdout if not r.returncode else None


def sh(cmd):
    return adb('shell', cmd, check=False) or ''


def cases_of(lines):
    return [l.split()[0] for l in lines if l.split() and not l.lstrip().startswith('#')]


def device_state():
    """(thermal status, battery %, battery C, charging, hottest sensor C, pid)."""
    thermal = sh('dumpsys thermalservice')
    m = re.search(r'Thermal Status:\s*(\d+)', thermal)
    status = int(m.group(1)) if m else -1
    temps = [float(t) for t in re.findall(r'mValue=([\d.]+)', thermal.split('Cached temperatures')[-1])]
    hot = max([t for t in temps if t < 150] or [-1])
    batt = sh('dumpsys battery')
    level = int((re.search(r'level:\s*(\d+)', batt) or [0, -1])[1])
    btemp = int((re.search(r'temperature:\s*(\d+)', batt) or [0, -10])[1]) / 10
    charging = bool(re.search(r'(AC|USB|Wireless) powered:\s*true', batt))
    pid = sh(f'pidof {PACKAGE}').strip()
    return status, level, btemp, charging, hot, pid


def finished_cases():
    listing = sh(f'ls {FILES}/autotest 2>/dev/null')
    return {f[:-12] for f in listing.split() if f.endswith('_profile.csv')}


def launch():
    sh('input keyevent KEYCODE_WAKEUP')
    sh('wm dismiss-keyguard')
    adb('shell', 'monkey', '-p', PACKAGE, '-c', 'android.intent.category.LAUNCHER', '1', check=False)


def push_run(lines, tmp):
    tmp.write_text('\n'.join(lines) + '\n', encoding='utf-8')
    adb('push', str(tmp), f'{FILES}/autotest.txt')
    go = tmp.with_name('autotest.go'); go.write_text('go\n')
    adb('push', str(go), f'{FILES}/autotest.go')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--script', default=str(HERE.parent / 'tests' / 'android_soak.txt'))
    ap.add_argument('--parts', default='', help='only these parts (first letters of case names), e.g. ACG')
    ap.add_argument('--out', default=str(DATA / 'android_tests'))
    ap.add_argument('--serial')
    ap.add_argument('--restarts', type=int, default=3)
    ap.add_argument('--quality', choices=['verylow', 'low', 'medium', 'high'],
                    help='pin this graphics level for the run (files/quality_override.txt; removed at the end).\n'
                         'The game keeps the saved level during an autotest otherwise.')
    ap.add_argument('--min-battery', type=int, default=10, help='stop when not charging and below this %%')
    a = ap.parse_args()
    if a.serial: SERIAL[:] = ['-s', a.serial]
    devices = [l.split()[0] for l in (adb('devices') or '').splitlines()[1:] if l.strip().endswith('device')]
    if not a.serial and len(devices) != 1:
        sys.exit(f'expected one adb device, found {devices}; use --serial')
    if not sh(f'pm path {PACKAGE}').strip():
        sys.exit('the game is not installed')
    lines = [l.rstrip() for l in Path(a.script).read_text(encoding='utf-8').splitlines()]
    lines = [l for l in lines if l.split() and not l.lstrip().startswith('#')]
    if a.parts:
        lines = [l for l in lines if l.split()[0][0].upper() in a.parts.upper()]
    names = cases_of(lines)
    model = sh('getprop ro.product.model').strip() or 'device'
    out = Path(a.out) / f"{model}_{datetime.datetime.now():%Y%m%d_%H%M}"
    out.mkdir(parents=True, exist_ok=True)
    print(f'{len(names)} cases, results in {out}', flush=True)

    # Device facts for the report.
    facts = {k: sh(f'getprop {k}').strip() for k in ('ro.product.manufacturer', 'ro.product.model',
             'ro.build.version.release', 'ro.product.cpu.abilist', 'ro.board.platform')}
    facts['screen'] = sh('wm size').strip().replace('\n', ', ') + ', ' + sh('wm density').strip().replace('\n', ', ')
    facts['gles'] = next((l.strip() for l in sh('dumpsys SurfaceFlinger').splitlines() if 'GLES:' in l), '')
    facts['quality.txt before'] = sh(f'cat {FILES}/quality.txt 2>/dev/null').strip().replace('\n', ' | ')

    sh('setprop log.tag.3DMicroFlight V')   # some devices log only errors by default
    sh('logcat -c')
    logf = open(out / 'logcat.txt', 'w', encoding='utf-8', errors='replace')
    logcat = subprocess.Popen([str(ADB), *SERIAL, 'logcat', '-v', 'time', '3DMicroFlight:V', 'AndroidRuntime:E',
                               'DEBUG:F', 'libc:F', 'ActivityManager:I', '*:S'], stdout=logf, stderr=subprocess.STDOUT)
    tele = open(out / 'telemetry.csv', 'w', encoding='utf-8')
    tele.write('time,minute,attempt,cases_done,thermal_status,battery_pct,battery_c,charging,hottest_c,pid\n')

    sh(f'am force-stop {PACKAGE}')
    if a.quality:
        q = out / 'quality_override.txt'; q.write_text(f"level {['verylow', 'low', 'medium', 'high'].index(a.quality)}\n")
        adb('push', str(q), f'{FILES}/quality_override.txt'); facts['pinned level'] = a.quality
    remaining, attempt, start, stop_reason = list(lines), 0, time.time(), ''
    done_all = set()
    while remaining:
        attempt += 1
        print(f'attempt {attempt}: {len(remaining)} cases', flush=True)
        # Results of an earlier run would read as finished cases (and done.txt as the end): move them
        # aside as the game itself does (it renames an existing autotest folder when a run starts).
        sh(f'if [ -d {FILES}/autotest ]; then mv {FILES}/autotest {FILES}/autotest_old_$(date +%Y%m%d_%H%M%S); fi')
        push_run(remaining, out / 'autotest_pushed.txt')
        launch()
        time.sleep(15)
        seen_pid, dead_checks = '', 0
        while True:
            status, level, btemp, charging, hot, pid = device_state()
            done_now = finished_cases()
            mins = (time.time() - start) / 60
            tele.write(f'{datetime.datetime.now():%H:%M:%S},{mins:.1f},{attempt},{len(done_all | done_now)},{status},'
                       f'{level},{btemp},{int(charging)},{hot},{pid}\n'); tele.flush()
            print(f'{mins:5.1f} min  cases {len(done_all | done_now)}/{len(names)}  thermal {status}  '
                  f'battery {level}% {btemp:.1f}C{" charging" if charging else ""}  hottest {hot}C', flush=True)
            if sh(f'ls {FILES}/autotest/done.txt 2>/dev/null').strip():
                break
            if pid: seen_pid, dead_checks = pid, 0
            else:
                dead_checks += 1
                if dead_checks >= 2: break      # gone for a minute: crashed or killed
            if not charging and 0 <= level < a.min_battery:
                stop_reason = f'battery {level}%'; break
            time.sleep(60)
        part = out / f'attempt{attempt}'
        adb('pull', f'{FILES}/autotest', str(part), check=False, timeout=1800)
        done_all |= finished_cases()
        if stop_reason:
            sh(f'am force-stop {PACKAGE}'); break
        if (part / 'done.txt').exists():
            remaining = []; break
        remaining = [l for l in remaining if l.split()[0] not in done_all]
        print(f'game stopped before the end ({len(remaining)} cases left)', flush=True)
        if attempt > a.restarts:
            stop_reason = 'too many restarts'; break
    sh(f'rm -f {FILES}/autotest.go {FILES}/quality_override.txt')
    time.sleep(3); logcat.terminate(); logf.close(); tele.close()
    facts['quality.txt after'] = sh(f'cat {FILES}/quality.txt 2>/dev/null').strip().replace('\n', ' | ')
    write_report(out, names, facts, attempt, stop_reason, time.time() - start)
    print(f'report: {out / "report.md"}', flush=True)


def write_report(out, names, facts, attempts, stop_reason, seconds):
    blocks = {}
    for done in sorted(out.glob('attempt*/done.txt')) + sorted(out.glob('attempt*/partial.txt')):
        for line in done.read_text(encoding='utf-8', errors='replace').splitlines():
            m = re.match(r'(\w+): (.*)', line)
            if m and m.group(1) in names: blocks.setdefault(m.group(1), []).append(m.group(2))
    rows = []
    for n in names:
        b = blocks.get(n, [])
        perf = next((x for x in b if ' FPS,' in x), '')
        fps = re.search(r'([\d.]+) FPS', perf); p95 = re.search(r'p95 ([\d.]+)', perf)
        worst = re.search(r'worst ([\d.]+)', perf); load = re.search(r'load ([\d.]+) s', perf)
        gfx = next((re.search(r'graphics (\w+)', x).group(1) for x in b if x.startswith('graphics ')), '')
        crashed = 'crashed' if '(crashed)' in perf else ''
        rows.append(f"| {n[0].upper()} | {n} | {fps.group(1) if fps else 'not run'} | {p95.group(1) if p95 else ''} | "
                    f"{worst.group(1) if worst else ''} | {load.group(1) if load else ''} | {gfx} | {crashed} |")
    tele = (out / 'telemetry.csv').read_text().splitlines()[1:]
    cols = [l.split(',') for l in tele]
    maxstat = max((int(c[4]) for c in cols), default=-1)
    maxbt = max((float(c[6]) for c in cols), default=-1)
    maxhot = max((float(c[8]) for c in cols), default=-1)
    batt = f"{cols[0][5]}% -> {cols[-1][5]}%" if cols else ''
    log = (out / 'logcat.txt').read_text(encoding='utf-8', errors='replace').splitlines()
    quality = [l for l in log if 'Graphics' in l or 'quality:' in l]
    fatal = [l for l in log if 'FATAL' in l or 'Fatal signal' in l or ('ANR' in l and PACKAGE in l)]
    r = [f'# 3DMicroFlight Android long test: {facts["ro.product.manufacturer"]} {facts["ro.product.model"]}', '',
         f'{datetime.datetime.now():%Y-%m-%d %H:%M}, {seconds / 60:.0f} min, {attempts} launch(es)'
         + (f', stopped: {stop_reason}' if stop_reason else ''), '']
    for done in sorted(out.glob('attempt*/done.txt')) + sorted(out.glob('attempt*/partial.txt')):
        head = done.read_text(encoding='utf-8', errors='replace').splitlines()[:1]
        if head: facts[f'game header ({done.parent.name})'] = head[0]   # cases loaded, lines rejected
    r += [f'- {k}: {v}' for k, v in facts.items()]
    r += ['', f'Thermal status max {maxstat} (0 none .. 6 shutdown), battery {batt}, battery max {maxbt} C, hottest sensor {maxhot} C', '',
          '| Part | Case | FPS | p95 ms | worst ms | load s | graphics | |', '|---|---|---|---|---|---|---|---|'] + rows
    r += ['', '## Graphics quality changes', ''] + [f'    {l}' for l in quality[:60]]
    r += ['', '## Crashes and ANRs', ''] + ([f'    {l}' for l in fatal[:40]] or ['none'])
    (out / 'report.md').write_text('\n'.join(r) + '\n', encoding='utf-8')


if __name__ == '__main__':
    main()
