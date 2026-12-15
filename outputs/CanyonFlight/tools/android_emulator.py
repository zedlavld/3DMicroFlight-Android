"""x86_64 Android emulator for testing the APK without a phone (GLES 3.0 path).

    python -P outputs/CanyonFlight/tools/android_emulator.py setup
        installs the emulator and system-images;android-33;google_apis;x86_64 with
        sdkmanager (accepts the Android SDK License) and creates the AVD cf_x86_64
    python -P outputs/CanyonFlight/tools/android_emulator.py run [--apk A] [--autotest FILE] [--out DIR] [--keep]
        boots the AVD (WHPX, host GPU), installs the APK, then either runs the
        autotest script (results pulled to --out) or takes a screenshot of the title
        screen; the emulator is shut down afterwards unless --keep is given.

Everything lives next to the SDK (ANDROID_SDK): AVD in <sdk>/../avd, emulator user
files in <sdk>/../user, temp in <sdk>/../tmp. Java uses the Windows
certificate store, so sdkmanager works behind HTTPS-scanning antivirus.
The emulator's GL translator offers GLES 3.0/3.1 only, so the app takes its 3.0
path (no night-light geometry shader). Frame rates there are not representative.
No streamed scenery is pushed: the app shows the embedded base terrain.
Take build.lock (see the android-phones-locks note) while the emulator runs.
"""
import argparse, glob, os, subprocess, sys, time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SDK = Path(os.environ.get('ANDROID_SDK') or os.environ.get('ANDROID_HOME') or os.environ.get('ANDROID_SDK_ROOT') or 'android-sdk')
AVD = 'cf_x86_64'
IMAGE = 'system-images;android-33;google_apis;x86_64'
PORT = 5580
SERIAL = f'emulator-{PORT}'
PKG = 'com.threedmicroflight.app'
FILES = f'/sdcard/Android/data/{PKG}/files'
JAVA_HOME = next(iter(sorted(glob.glob(str(SDK.parent / 'jdk-17*')))), os.environ.get('JAVA_HOME', ''))
ENV = dict(os.environ, JAVA_HOME=JAVA_HOME, ANDROID_SDK_ROOT=str(SDK), ANDROID_USER_HOME=str(SDK.parent / 'user'),
           ANDROID_AVD_HOME=str(SDK.parent / 'avd'), TEMP=str(SDK.parent / 'tmp'), TMP=str(SDK.parent / 'tmp'),
           SDKMANAGER_OPTS='-Djavax.net.ssl.trustStoreType=Windows-ROOT')


def adb(*args, check=True, **kw):
    r = subprocess.run([str(SDK / 'platform-tools' / 'adb.exe'), '-s', SERIAL, *args], capture_output=True, **kw)
    if check and r.returncode:
        sys.exit(f'adb {" ".join(args)} failed: {r.stderr.decode(errors="replace")}')
    return r.stdout


def setup():
    for d in (SDK.parent / 'avd', SDK.parent / 'user', SDK.parent / 'tmp'):
        os.makedirs(d, exist_ok=True)
    subprocess.run([str(SDK / 'cmdline-tools' / 'latest' / 'bin' / 'sdkmanager.bat'), f'--sdk_root={SDK}', 'emulator', IMAGE],
                   input=b'y\n' * 20, env=ENV, check=True)
    subprocess.run([str(SDK / 'cmdline-tools' / 'latest' / 'bin' / 'avdmanager.bat'), 'create', 'avd', '-n', AVD, '-k', IMAGE, '-d', 'pixel_6', '--force'],
                   input=b'no\n', env=ENV, check=True)
    cfg = (SDK.parent / 'avd') / f'{AVD}.avd' / 'config.ini'
    lines = [l for l in cfg.read_text().splitlines() if not l.startswith(('disk.dataPartition.', 'hw.ramSize', 'hw.gpu.'))]
    lines += ['disk.dataPartition.size=8G', 'hw.ramSize=4096', 'hw.gpu.enabled=yes', 'hw.gpu.mode=host']
    cfg.write_text('\n'.join(lines) + '\n')
    print(subprocess.run([str(SDK / 'emulator' / 'emulator.exe'), '-accel-check'], capture_output=True, text=True, env=ENV).stdout)


def run(apk, autotest, out, keep):
    emu = subprocess.Popen([str(SDK / 'emulator' / 'emulator.exe'), '-avd', AVD, '-gpu', 'host', '-no-snapshot', '-no-boot-anim', '-no-audio',
                            '-port', str(PORT)], env=ENV, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        adb('wait-for-device', 'shell', 'while [ -z "$(getprop sys.boot_completed)" ]; do sleep 1; done', timeout=600)
        print('booted:', adb('shell', 'getprop ro.product.cpu.abi').decode().strip())
        print(adb('install', '-r', apk).decode().strip().splitlines()[-1])
        out.mkdir(parents=True, exist_ok=True)
        adb('logcat', '-c')
        if autotest:
            adb('push', autotest, f'{FILES}/autotest.txt')
            adb('shell', f'rm -f {FILES}/autotest/done.txt; echo go > {FILES}/autotest.go')
        adb('shell', 'am', 'start', '-n', f'{PKG}/.MainActivity')
        if autotest:
            deadline = time.time() + 1800
            while b'yes' not in adb('shell', f'test -f {FILES}/autotest/done.txt && echo yes', check=False):
                if time.time() > deadline:
                    sys.exit('autotest did not finish in 30 min')
                time.sleep(5)
            time.sleep(3)
            adb('pull', f'{FILES}/autotest/.', str(out))
            print((out / 'done.txt').read_text())
        else:
            time.sleep(20)
            (out / 'emulator_title.png').write_bytes(adb('exec-out', 'screencap', '-p'))
        log = [l for l in adb('logcat', '-d').decode(errors='replace').splitlines() if '3DMicroFlight' in l or 'FATAL' in l]
        (out / 'logcat.txt').write_text('\n'.join(log) + '\n')
        print('\n'.join(l for l in log if 'GL' in l or 'FATAL' in l or 'fail' in l)[:3000])
    finally:
        if not keep:
            adb('emu', 'kill', check=False)
            emu.wait(timeout=60)


if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('command', choices=['setup', 'run'])
    ap.add_argument('--apk', default=str(ROOT / 'build' / 'android' / '3DMicroFlight-thor.apk'))
    ap.add_argument('--autotest', help='autotest.txt to run (see include/autotest.h)')
    ap.add_argument('--out', type=Path, default=ROOT / 'build' / 'android' / 'emulator')
    ap.add_argument('--keep', action='store_true', help='leave the emulator running')
    a = ap.parse_args()
    setup() if a.command == 'setup' else run(a.apk, a.autotest, a.out, a.keep)
