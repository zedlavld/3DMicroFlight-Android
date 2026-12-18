# Installing 3DMicroFlight for Android (0.2 beta)

3DMicroFlight is a free flight simulator with aerial-photo scenery of the 48 contiguous US states.
This is the second beta of the Android version. It runs on phones, tablets and dual-screen
handhelds such as the AYN Thor. If 0.1 beta is installed, install this APK over it: the copied
scenery stays.

## What you need

- **Android 11 or newer** with OpenGL ES 3.0 (almost every device from the last several years).
- **An arm64 device** (nearly all phones and tablets) or an **x86_64** Chromebook / emulator.
- **About 40 MB** for the app alone. The full US scenery needs **about 25 GB** more.
- **A PC with a USB cable** to copy the scenery (optional, but the ground is plain colour without it).

## Recommended specs

The graphics chip matters most. The game picks a graphics level (Very low, Low, Medium or High) on the
first flight and steps down if the frame rate stays low or the device gets hot; you can change it in the menu.
The numbers below were measured on these devices with the full scenery.

| | Minimum | Recommended | High graphics |
|---|---|---|---|
| Graphics chip | OpenGL ES 3.0; entry level such as Mali-G57 | Mali-G68, Adreno 6xx or newer | Snapdragon 8 Gen 2 class (Adreno 740) |
| Memory | 3 GB | 4 GB | 8 GB or more |
| Tested on | ECOPAD A30Pro tablet (Unisoc T606) | Samsung Galaxy A16 5G (Exynos 1330, 3.5 GB) | AYN Thor (Snapdragon 8 Gen 2, 16 GB) |
| Frame rate | Very low: about 20 FPS outside, 48 in the cockpit; Low: 5-11 | Very low: 66-77 FPS; Low: 36-61; Medium: 18-33 | High: 48-60 FPS |
| Feels | Playable but slow | Smooth | Smooth with full detail |

- High graphics on a recommended-class phone runs at 8-22 FPS; leave it at Very low or Low there.
- The game uses about 550 MB of memory at Very low.
- Long flights warm the device: the Galaxy A16 stayed cool (thermal status at most 1) through 3.5 hours,
  the entry-level tablet reached moderate (status 2) but never throttled.
- Test reports: [Galaxy A16](docs/tests/phone_a16_test_20261217.md),
  [ECOPAD A30Pro tablet](docs/tests/tablet_long_test_20261214.md).

## Step 1: Install the app

1. Download `3DMicroFlight-Android-0.2-beta.apk` from the release page.
2. Open it on the device. If Android asks, allow your browser or file manager to
   **install unknown apps**, then tap **Install**.
3. Start **3DMicroFlight** once and go back to the home screen. This makes the app's data folder.

Updating from an earlier test build: install over it; settings and saves are kept.

## Step 2: Copy the scenery (optional, recommended)

The Android version reads the same scenery files as the 3DS version, so it uses the 3DS release downloads.

1. Download from the [3DMicroFlight releases](https://github.com/zedlavld/3DMicroFlight/releases):
   - all 13 `3DMicroFlight-scenery-NN-of-13.zip` from **v1.0** (photos, elevation, ground colours),
   - `3DMicroFlight-data-v1.1.zip` from **v1.1** (all US airports and night lights),
   - optionally `3DMicroFlight-buildings-v1.1.zip` from **v1.1** (city buildings).
2. Extract them all into one folder on the PC. Each holds `3ds\CanyonFlight\scenery\...`.
3. Connect the device with USB and choose **File transfer** on it.
4. Copy **the contents of** `3ds\CanyonFlight\scenery` (the folders `stream32`, `elevation36`, ... and the
   `.bin` files) into this folder on the device:

   ```
   Internal storage\Android\data\com.threedmicroflight.app\files\scenery
   ```

   Make the `scenery` folder if it isn't there. The result should look like:

   ```
   files
   └── scenery
       ├── stream32
       ├── elevation36
       ├── airports_fly.bin
       ├── airports_us.bin
       ├── ground_us4000.bin
       └── night_lights_us.bin
   ```

   Copying 25 GB over USB takes about an hour.

With adb instead: `adb push <folder>\3ds\CanyonFlight\scenery /sdcard/Android/data/com.threedmicroflight.app/files/`

Android's own Files app can't write into `Android/data`, so use a PC.

## Step 3: Fly

- **New flight** starts a flight; **Plan your flight** picks the aircraft, airport, time and weather.
- **One screen (phones, tablets):** the left thumb stick flies the aircraft. The crosshair at the lower
  right moves the view: press, hold and drag; tap it to centre the view again. The slider is the throttle.
  The keys on the right are the lower-screen soft keys: AP, AIRPORT, WEATHER, VIEW, MENU and FLAPS.
  GEAR, FLAPS and VIEW are under the view.
- **Two screens (AYN Thor, or a second display):** the view goes on the main screen and the
  instruments with their soft keys go on the second screen. A gamepad works as on the 3DS.
- **Graphics:** the game picks a level (Very low, Low, Medium or High) for your device and
  checks it in the first flight. You can change it in **Audio & controls > Graphics**.

## Files on the device

Everything is in `Android/data/com.threedmicroflight.app/files`: settings, saves, flight logs,
`quality.txt` (the graphics level) and `scenery`. Uninstalling the app deletes this folder.

## Troubleshooting

| Problem | Fix |
|---|---|
| The ground is plain colour | The scenery is missing or in the wrong folder. Check the layout in Step 2. |
| Only 24 airports, or dark cities at night | `3DMicroFlight-data-v1.1.zip` is missing. Copy its `.bin` files into `scenery`. |
| Low frame rate | Pick a lower level in **Audio & controls > Graphics**. |
| "App not installed" when updating | The installed copy was signed with a different key. Uninstall it first (this deletes the scenery and saves). |
