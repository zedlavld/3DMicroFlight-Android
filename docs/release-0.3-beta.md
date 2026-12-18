# 3DMicroFlight for Android 0.3 beta

The third beta: **scenery region packs**. Instead of 25 GB of scenery for the whole US, download a
0.8 GB core pack and only the regions where you want to fly. Install it over 0.2 or 0.1 beta: the copied
scenery stays (same signing key).

## What's new

- **Region packs:** the US scenery now comes as a core pack plus 15 region packs of 0.7-2.2 GB each, on the
  [scenery packs release](https://github.com/zedlavld/3DMicroFlight-Android/releases/tag/scenery-v1).
  [INSTALL.md](https://github.com/zedlavld/3DMicroFlight-Android/blob/main/INSTALL.md#step-2-copy-the-scenery-optional-recommended)
  has the map of regions and the steps. Regions can be added later.
- **Flying outside your packs:** where a region isn't installed, the game flies over the real terrain shape
  with plain ground colours, and the status line says `NO SCENERY PACK HERE / PLAIN GROUND`.
  Earlier builds kept retrying the missing tiles there and showed TILE ERROR.
- **Recommended specs** in INSTALL.md, from the tablet, Galaxy A16 and AYN Thor tests.

Everything from 0.2 beta is in it: the Mali crash fix, the phone layout, the app icon.

## Tested on

- **AYN Thor:** a flight at Sedona with the Arizona and New Mexico pack removed (plain ground, the new status
  line, no errors) and with it back; install over 0.2 beta.
- The region packs: every scenery file of the 3DS v1.0 and v1.1 downloads is in exactly one pack, CRCs checked.
- Earlier 0.2 beta tests: [Galaxy A16](https://github.com/zedlavld/3DMicroFlight-Android/blob/main/docs/tests/phone_a16_test_20261217.md),
  [ECOPAD A30Pro tablet](https://github.com/zedlavld/3DMicroFlight-Android/blob/main/docs/tests/tablet_long_test_20261214.md).

## Known issues

- The high-detail Thor scenery (0.5 m photos, 8 m terrain, trees and buildings) is not in the downloads yet.
- On touch screens, the outside view still shows the gamepad help line (X:gear, R1:view, ...).
- The top of the view shows test status lines (the flight's test name and tile loading counts).
- The APK is signed with a test key. A later release signed with a different key would have to be installed
  after uninstalling this one, which deletes the copied scenery.
- Low-end GPUs (such as the Mali-G57 tablet): the outside view runs at about 20 FPS on Very low.

## Files

| File | Size |
|---|---|
| `3DMicroFlight-Android-0.3-beta.apk` | 37 MB (arm64-v8a and x86_64) |
| `SHA256SUMS.txt` | checksum of the APK |

## Licence and credits

Code MIT, original models and art CC BY 4.0. Map data from OpenStreetMap (© OpenStreetMap contributors) and the
Microsoft US Building Footprints is under the ODbL 1.0. Photos and elevation are from USDA NAIP and USGS 3DEP
(public domain), and the weather is from NOAA's Aviation Weather Center. See [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md) and
`outputs/CanyonFlight/THOR_ANDROID.md`.

3DMicroFlight is an unofficial fan project, not affiliated with any aircraft manufacturer, and not for real-world
navigation or flight training.
