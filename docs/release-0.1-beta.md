# 3DMicroFlight for Android 0.1 beta

The first beta of 3DMicroFlight on Android: the 3DS flight simulator's game, aircraft and
US scenery, on phones, tablets and dual-screen handhelds.

## What's in it

- **The full 3DMicroFlight v1.1 game:** five aircraft (Cirrus SR22 and SF50, Boeing 737, Airbus A321, F-16), about 3,900 US
  airports to start from, the moving map, autopilot route flying, day and night, and weather.
- **Two screens or one:**
  - With a second display (the AYN Thor's lower screen, HDMI or casting), the view fills the main screen and the
    instruments go on the second, as on the 3DS. Plugging the second display in or out mid-flight is handled.
  - With one screen, the layout follows the screen size. Tablets get the view with the instruments and big soft
    keys beside it; phones get a heads-up layout.
- **Touch controls:** a flight stick, a look crosshair (hold and drag to look around, tap to centre), a throttle slider, and GEAR, FLAPS and VIEW buttons.
  Gamepads work as on the 3DS.
- **More detail than the 3DS:** a full-resolution view with multisampling, G1000-style glass PFD and MFD in the
  cockpit, real airport layouts (taxiway paint, hold-short bars, buildings, windsocks) from OpenStreetMap, per-pixel
  aircraft lighting, and real-time METAR weather.
- **Graphics levels:** Very low, Low, Medium and High. The game guesses from the GPU and checks the guess
  with a short benchmark in the first flight. It steps down if the frame rate stays low or the device gets hot.
  On a 7 in Mali-G57 tablet, Very low gives about 20 FPS outside and 48 FPS in the cockpit.

## Installing

See **[INSTALL.md](../INSTALL.md)**. In short: install the APK, then copy the 3DS v1.0 scenery and the v1.1 data
zip into the app's `files/scenery` folder from a PC.

## Tested on

- **AYN Thor** (dual screen, Adreno): High at 48–60 FPS.
- **ECOPAD A30Pro 7 in tablet** (Mali-G57, Android 16): a 31-case long test with no crashes
  ([report](tests/tablet_long_test_20261214.md)), plus this build's install and flight check.
- **Android 13 x86_64 emulator** with GLES 3.0 (earlier build).

## Known issues

- The high-detail Thor scenery (0.5 m photos, 8 m terrain, 11 million trees and 754,000 buildings) is not in the
  downloads yet. With the 3DS scenery the ground looks as on the 3DS, with the Android extras above.
- On touch screens, the outside view still shows the gamepad help line (X:gear, R1:view, ...).
- The top of the view shows test status lines (the flight's test name and tile loading counts).
- The APK is signed with a test key. A later release signed with a different key would have to be installed
  after uninstalling this one, which deletes the copied scenery.
- Low-end GPUs: the outside view runs at about 20 FPS on Very low.

## Files

| File | Size |
|---|---|
| `3DMicroFlight-Android-0.1-beta.apk` | 37 MB (arm64-v8a and x86_64) |
| `SHA256SUMS.txt` | checksum of the APK |

## Licence and credits

Code MIT, original models and art CC BY 4.0. Map data from OpenStreetMap (© OpenStreetMap contributors) and the
Microsoft US Building Footprints is under the ODbL 1.0. Photos and elevation are from USDA NAIP and USGS 3DEP
(public domain), and the weather is from NOAA's Aviation Weather Center. See [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md) and
`outputs/CanyonFlight/THOR_ANDROID.md`.

3DMicroFlight is an unofficial fan project, not affiliated with any aircraft manufacturer, and not for real-world
navigation or flight training.
