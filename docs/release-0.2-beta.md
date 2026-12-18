# 3DMicroFlight for Android 0.2 beta

The second beta: a crash fix for Mali GPUs, a better layout on phones, an app icon, and a stress test on a
mid-range phone. Install it over 0.1 beta: the copied scenery stays (same signing key).

## What's new

- **Crash fix on Mali GPUs:** on the Galaxy A16 5G (Mali-G68) the game crashed every few minutes inside the GPU
  driver while reading GPU timing. GPU timing is now off on Mali GPUs; the graphics-level benchmark uses the
  frame time there instead.
- **Phone layout:** tall phones get the view at the left with a slim throttle and two columns of soft keys
  (AP, VIEW, AIRPORT, MENU, WEATHER, FLAPS) beside it, and GEAR, FLAPS and VIEW under the view. Keys are sized
  from the screen's density so they stay about 5 mm or bigger.
- **App icon:** the title screen's plane over the canyon, as an adaptive launcher icon (with a themed-icon version).
- **Title screen:** shows "ANDROID v0.2-beta" on every Android device in place of the AYN Thor name.

## Tested on

- **Samsung Galaxy A16 5G** (Exynos 1330, Mali-G68, Android 16): a 31-case full test and a stress test of
  17 heavy cases at each graphics level, 3.5 hours with no crashes and no heat problem
  ([report](https://github.com/zedlavld/3DMicroFlight-Android/blob/main/docs/tests/phone_a16_test_20261217.md)):

  | Level | FPS (median) | FPS range |
  |---|---|---|
  | Very low | 73 | 66-77 |
  | Low | 51 | 36-61 |
  | Medium | 27 | 18-33 |
  | High | 16.5 | 8-22 |

- **AYN Thor** (dual screen, Adreno): High at 48-60 FPS; this build's install and flight check.
- **ECOPAD A30Pro 7 in tablet** (Mali-G57, Android 16): the 0.1 beta long test
  ([report](https://github.com/zedlavld/3DMicroFlight-Android/blob/main/docs/tests/tablet_long_test_20261214.md)).

## Installing

See **[INSTALL.md](https://github.com/zedlavld/3DMicroFlight-Android/blob/main/INSTALL.md)**. In short: install the APK, then copy the 3DS v1.0 scenery and the v1.1 data
zip into the app's `files/scenery` folder from a PC. Upgrading from 0.1 beta needs only the new APK.

## Known issues

- The high-detail Thor scenery (0.5 m photos, 8 m terrain, trees and buildings) is not in the downloads yet.
- On touch screens, the outside view still shows the gamepad help line (X:gear, R1:view, ...).
- The top of the view shows test status lines (the flight's test name and tile loading counts).
- The APK is signed with a test key. A later release signed with a different key would have to be installed
  after uninstalling this one, which deletes the copied scenery.
- Low-end GPUs (such as the Mali-G57 tablet): the outside view runs at about 20 FPS on Very low.
- The new phone layout was checked on the Galaxy A16; the tablet layout is unchanged but was not re-checked.

## Files

| File | Size |
|---|---|
| `3DMicroFlight-Android-0.2-beta.apk` | 37 MB (arm64-v8a and x86_64) |
| `SHA256SUMS.txt` | checksum of the APK |

## Licence and credits

Code MIT, original models and art CC BY 4.0. Map data from OpenStreetMap (© OpenStreetMap contributors) and the
Microsoft US Building Footprints is under the ODbL 1.0. Photos and elevation are from USDA NAIP and USGS 3DEP
(public domain), and the weather is from NOAA's Aviation Weather Center. See [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md) and
`outputs/CanyonFlight/THOR_ANDROID.md`.

3DMicroFlight is an unofficial fan project, not affiliated with any aircraft manufacturer, and not for real-world
navigation or flight training.
