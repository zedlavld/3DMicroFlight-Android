# 3DMicroFlight for Android

The Android port of [3DMicroFlight](https://github.com/zedlavld/3DMicroFlight), first built for the
AYN Thor (dual-screen handheld) and now being extended to Android phones and tablets.

- Code: `outputs/CanyonFlight` (the shared game in `source/`, the Android front end in `android/`).
- Build: `python outputs/CanyonFlight/tools/build_android.py` (see `outputs/CanyonFlight/THOR_ANDROID.md`).
- A second screen (the Thor's lower panel, HDMI, casting) is found automatically and shows the 3DS
  lower screen; with one screen the game uses a single-screen layout with touch flight controls.
- Scenery data (photo terrain, buildings, lidar) lives outside the repo and goes in the app's files folder.

Started from CirrusFlight branch `thor-android` at fd2608b (history kept in CirrusFlight).
Asset sources and licences: `THIRD_PARTY_NOTICES.md` and `outputs/CanyonFlight/THOR_ANDROID.md`.
