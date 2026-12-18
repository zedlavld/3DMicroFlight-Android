# 3DMicroFlight for Android

The Android port of [3DMicroFlight](https://github.com/zedlavld/3DMicroFlight), first built for the
AYN Thor (dual-screen handheld) and now being extended to Android phones and tablets.

- Code: `outputs/CanyonFlight` (the shared game in `source/`, the Android front end in `android/`).
- Runs on Android 11+ with OpenGL ES 3.0; smooth on Mali-G68 / Adreno 6xx class phones and newer (Galaxy A16: 66-77 FPS on Very low).
  Full table: [recommended specs](INSTALL.md#recommended-specs).
- Install: [INSTALL.md](INSTALL.md); release notes: [docs/release-0.3-beta.md](docs/release-0.3-beta.md).
- Build: `python outputs/CanyonFlight/tools/build_android.py` (see `outputs/CanyonFlight/THOR_ANDROID.md`).
- Tool paths come from environment variables: `ANDROID_SDK` (or `ANDROID_HOME`) for the SDK, NDK and a `jdk-17*` folder next to it, `CF_ANDROID_KEYSTORE` for the signing key, and `CF_DATA` for the data root (photo caches, scenery builds, test results; default `./CirrusFlightData`).
- A second screen (the Thor's lower panel, HDMI, casting) is found automatically and shows the 3DS
  lower screen; with one screen the game uses a single-screen layout with touch flight controls.
- Scenery comes as a core pack plus 15 region packs ([map and sizes](INSTALL.md#step-2-copy-the-scenery-optional-recommended)); download only where you fly.
  The packs are built with `outputs/CanyonFlight/tools/make_region_packs.py`.

Started from CirrusFlight branch `thor-android` at fd2608b (history kept in CirrusFlight).
Asset sources and licences: `THIRD_PARTY_NOTICES.md` and `outputs/CanyonFlight/THOR_ANDROID.md`.

## Screenshots

Two screens (AYN Thor layout): the 3D view on the top screen, the 3DS lower screen (PFD and soft keys) on the second screen.

![Dual-screen layout](docs/screenshots/dual_screen.png)

One screen (7 in tablet, 1280 x 800): the view with a touch stick and look crosshair, the lower screen at the top right, soft keys and throttle on the right, gear, flaps and view under the view.

![Tablet layout, cockpit](docs/screenshots/tablet_cockpit.png)

![Tablet layout, outside view](docs/screenshots/tablet_outside.png)

The dual-screen shot was taken on the tablet with the app's test-only virtual second display (1240 x 1080, the Thor's lower-screen size).
