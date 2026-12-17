"""Copy the scenery to the AYN Thor over adb.

The APK carries the code, aircraft, airports, night-light data, the scenery
catalog and the embedded base terrain (500 m Arizona/Nevada, 2 km West, 4 km
lower 48). The streamed tiles go into the app's data folder:
    /sdcard/Android/data/com.threedmicroflight.app/files/scenery/
      stream32/<t><bx>_<by>/<t>_<x>_<y>.cft   photo tiles in 16 x 16 subfolders (v35.07)
      elevation36/e_<i>_<j>.bin               100 m elevation tiles (v35.10 lower-48 grid)
      elevfine/h_<x>_<y>.bin                  Thor 8 m elevation
      objects/o_<x>_<y>.bin                   Thor trees and buildings
      ground_us4000.bin                       v35.14 photo ground colour beyond the tiles
      airports_fly.bin, airports_us.bin       v1.1p20 flyable runways and map airports

    python -P outputs/CanyonFlight/tools/push_android_data.py [scenery dir]
        [--only stream32|elevation36|elevfine|objects] [--install apk] [--clean-old]

The scenery dir is the 3DS v35 converter output (tools/build_west_v35.py,
$CF_DATA/build35), the whole US as far as it has been converted.
The Thor's own 4096 px fine tiles (tools/build_thor_fine_tiles.py) replace the
3DS fine tiles of the same name: both are hard-linked into one merged tree on
the PC (no copies), and that tree is pushed with --sync, so a re-run only sends
new or changed tiles. --clean-old removes the pre-v35 flat stream32 files and
elevation32 from the Thor.
"""
import argparse, os, shutil, subprocess, sys, time
from pathlib import Path
DATA = Path(os.environ.get('CF_DATA', 'CirrusFlightData'))  # local data root (photos, caches, builds)

PACKAGE = 'com.threedmicroflight.app'
REMOTE = f'/sdcard/Android/data/{PACKAGE}/files/scenery'
DEFAULT = (DATA / 'build35')
MERGED = (DATA / 'thor_stream32')
# Arizona + Nevada (v32 keys, flat folder): build_west_v35.py writes only the new West keys.
AZNV = Path(__file__).resolve().parents[1] / 'sdmc/3ds/CanyonFlight/scenery' / 'stream32'
ADB = Path(os.environ.get('ANDROID_SDK') or os.environ.get('ANDROID_HOME') or os.environ.get('ANDROID_SDK_ROOT') or 'android-sdk') / 'platform-tools' / 'adb.exe'


def adb(*args, check=True):
    """stdout of the adb command; None if it failed and check is False."""
    r = subprocess.run([str(ADB), *args], capture_output=True, text=True)
    if r.returncode and not check:
        return None
    if r.returncode:
        sys.exit(f"adb {' '.join(args)} failed:\n{r.stdout}{r.stderr}")
    return r.stdout


def push(*args, part=None):
    """adb push --sync with retries. Android 13 now and then refuses adb making a
    folder under Android/data (secure_mkdirs) while the new folder's permissions
    are set up, so the folder is made first and a failed push is retried
    (--sync skips files already copied)."""
    if part:
        adb('shell', 'mkdir', '-p', f'{REMOTE}/{part}')
        time.sleep(1)
    for attempt in range(4):
        if adb('push', '--sync', *args, check=attempt == 3) is not None:
            return
        time.sleep(2)


def subfolder(tier, x, y):
    """The game's v35.07 subfolder: 16 x 16 keys, floor division for negative keys."""
    return f'{tier}{x // 16}_{y // 16}'


def link(source, target):
    """Hard link (same drive) or copy (Arizona/Nevada set on C:); 0 when already there."""
    if target.exists():
        if os.path.samefile(target, source): return 0
        st, ss = target.stat(), source.stat()
        if st.st_size == ss.st_size and st.st_mtime >= ss.st_mtime: return 0
        target.unlink()
    try: os.link(source, target)
    except OSError: shutil.copy2(source, target)
    return 1


def merge_tree(src, thor_fine, aznv=None, MERGED=MERGED):
    """Hard-link the Arizona/Nevada tiles, the 3DS West tree and the Thor fine tiles into
    MERGED (later ones win: Thor over West over Arizona/Nevada)."""
    MERGED.mkdir(parents=True, exist_ok=True)
    linked = replaced = 0
    thor = {f.name: f for f in thor_fine.glob('f_*.cft')} if thor_fine and thor_fine.is_dir() else {}
    based = 0
    if aznv and aznv.is_dir():
        for f in aznv.glob('*.cft'):
            if f.name in thor: continue
            t = f.name[0]; x, y = map(int, f.stem[2:].split('_')); out = MERGED / subfolder(t, x, y); out.mkdir(exist_ok=True)
            if not (src / subfolder(t, x, y) / f.name).exists(): based += link(f, out / f.name)
    for folder in sorted(p for p in src.iterdir() if p.is_dir()):
        out = MERGED / folder.name; out.mkdir(exist_ok=True)
        for f in folder.glob('*.cft'):
            target = out / f.name; source = thor.get(f.name, f)
            if target.exists():
                if os.path.samefile(target, source): continue
                target.unlink()
            os.link(source, target); linked += 1
    # Top-level files (manifest.json: the game streams photos only when it says version 17, complete).
    for f in src.iterdir():
        if f.is_file():
            target = MERGED / f.name
            if target.exists():
                if os.path.samefile(target, f): continue
                target.unlink()
            os.link(f, target)
    for name, f in thor.items():
        x, y = map(int, f.stem[2:].split('_'))
        out = MERGED / subfolder('f', x, y); out.mkdir(exist_ok=True); target = out / name
        if target.exists():
            if os.path.samefile(target, f): continue
            target.unlink()
        os.link(f, target); replaced += 1
    print(f'merged tree {MERGED}: {based} Arizona/Nevada links, {linked} from the West set, {replaced} Thor fine tiles', flush=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('scenery', nargs='?', default=str(DEFAULT))
    ap.add_argument('--only', choices=['stream32', 'elevation36', 'elevfine', 'objects', 'ground', 'airports'])
    ap.add_argument('--install', help='also install this APK first')
    ap.add_argument('--clean-old', action='store_true', help='remove the pre-v35 flat stream32 files and elevation32 on the Thor')
    ap.add_argument('--thor-fine', default=str(DATA / 'stream_thor'),
                    help='4096 px fine tiles (tools/build_thor_fine_tiles.py), used over the 1024 px ones; "" to skip')
    ap.add_argument('--thor-elev', default=str(DATA / 'elev_thor'),
                    help='8 m elevation tiles (tools/build_thor_elevation.py) for scenery/elevfine; "" to skip')
    ap.add_argument('--thor-objects', default=str(DATA / 'objects_thor'),
                    help='trees and buildings (tools/build_thor_objects.py) for scenery/objects; "" to skip')
    ap.add_argument('--airports', default=str(DATA / 'airports_us'),
                    help='folder with airports_fly.bin and airports_us.bin (tools/build_us_runways.py)')
    ap.add_argument('--merged', default=str(MERGED),
                    help='merged tree of hard links to push (one per sharp-tile set: the Thor 4096 px set uses the default;\n'
                         'a device given --thor-fine $CF_DATA/stream_thor2048 needs its own, e.g. $CF_DATA/tablet_stream32)')
    a = ap.parse_args()
    devices = [l.split()[0] for l in adb('devices').splitlines()[1:] if l.strip().endswith('device')]
    if os.environ.get('ANDROID_SERIAL'):   # adb sends every command to this device
        devices = [d for d in devices if d == os.environ['ANDROID_SERIAL']]
    if len(devices) != 1:
        sys.exit(f'expected one adb device, found {len(devices)}: connect one device with USB debugging on, or set ANDROID_SERIAL')
    if a.install:
        print(adb('install', '-r', a.install).strip())
    adb('shell', 'mkdir', '-p', REMOTE)
    if a.clean_old:
        print('removing the pre-v35 flat tiles and elevation32 ...', flush=True)
        adb('shell', f'find {REMOTE}/stream32 -maxdepth 1 -type f -name "*.cft" -delete; rm -rf {REMOTE}/elevation32')
    src = Path(a.scenery)
    ground = Path(__file__).resolve().parent.parent / 'sdcard' / 'ground_us4000.bin'
    # v1.1p20 airport lists: every flyable runway (picker, autotest, saves) and the map's airports.
    # Without airports_fly.bin only the compiled Arizona/Nevada airports exist.
    airports = [Path(a.airports) / n for n in ('airports_fly.bin', 'airports_us.bin')]
    if a.only in (None, 'airports') and all(f.is_file() for f in airports):
        print('pushing airports_fly.bin and airports_us.bin ...', flush=True)
        push(*map(str, airports), REMOTE + '/')
    if a.only in (None, 'ground') and ground.is_file():
        print('pushing ground_us4000.bin ...', flush=True)
        push(str(ground), REMOTE + '/')
    if a.only in (None, 'elevation36'):
        part = src / 'elevation36'
        if not part.is_dir(): sys.exit(f'missing {part}')
        print(f'pushing elevation36 ({sum(1 for _ in part.iterdir())} files) ...', flush=True)
        push(str(part), REMOTE + '/', part='elevation36')
    if a.only in (None, 'stream32'):
        part = src / 'stream32'
        if not part.is_dir(): sys.exit(f'missing {part}')
        MERGED_DIR = Path(a.merged)
        merge_tree(part, Path(a.thor_fine) if a.thor_fine else None, AZNV, MERGED_DIR)
        folders = sorted(p for p in MERGED_DIR.iterdir() if p.is_dir())
        print(f'pushing stream32 ({len(folders)} folders) ...', flush=True)
        adb('shell', 'mkdir', '-p', f'{REMOTE}/stream32'); time.sleep(1)
        for f in sorted(p for p in MERGED_DIR.iterdir() if p.is_file()):
            push(str(f), REMOTE + '/stream32/')
        for i, folder in enumerate(folders):
            push(str(folder), REMOTE + '/stream32/')
            if i % 50 == 0:
                print(f'  {i + 1}/{len(folders)}', flush=True)
    hd_elev = Path(a.thor_elev) if a.thor_elev else None
    if hd_elev and hd_elev.is_dir() and a.only in (None, 'elevfine'):
        files = sorted(hd_elev.glob('h_*.bin'))
        print(f'pushing {len(files)} 8 m elevation tiles to elevfine ...', flush=True)
        adb('shell', 'mkdir', '-p', f'{REMOTE}/elevfine'); time.sleep(1)
        for i in range(0, len(files), 200):
            push(*[str(f) for f in files[i:i + 200]], REMOTE + '/elevfine/')
    objs = Path(a.thor_objects) if a.thor_objects else None
    if objs and objs.is_dir() and a.only in (None, 'objects'):
        files = sorted(objs.glob('o_*.bin'))
        print(f'pushing {len(files)} object tiles to objects ...', flush=True)
        adb('shell', 'mkdir', '-p', f'{REMOTE}/objects'); time.sleep(1)
        for i in range(0, len(files), 200):
            push(*[str(f) for f in files[i:i + 200]], REMOTE + '/objects/')
    # adb makes the folders as the shell user (2770): Android 16 keeps the app out of them
    # (the Thor's Android 13 did not), so the game saw no tiles. Open them for reading.
    adb('shell', f'find {REMOTE} -type d -exec chmod 2775 {{}} +')
    print(adb('shell', 'du', '-sh', REMOTE).strip())


if __name__ == '__main__':
    main()
