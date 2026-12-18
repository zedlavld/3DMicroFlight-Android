# Installing 3DMicroFlight for Android (0.3 beta)

3DMicroFlight is a free flight simulator with aerial-photo scenery of the 48 contiguous US states.
This is the third beta of the Android version. It runs on phones, tablets and dual-screen
handhelds such as the AYN Thor. If an earlier beta is installed, install this APK over it: the copied
scenery stays.

## What you need

- **Android 11 or newer** with OpenGL ES 3.0 (almost every device from the last several years).
- **An arm64 device** (nearly all phones and tablets) or an **x86_64** Chromebook / emulator.
- **About 40 MB** for the app alone. Scenery on the device: **about 2 GB** for the core pack plus **1-3 GB** per region; all of the US is about 30 GB.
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

1. Download `3DMicroFlight-Android-0.3-beta.apk` from the release page.
2. Open it on the device. If Android asks, allow your browser or file manager to
   **install unknown apps**, then tap **Install**.
3. Start **3DMicroFlight** once and go back to the home screen. This makes the app's data folder.

Updating from an earlier test build: install over it; settings and saves are kept.

## Step 2: Copy the scenery (optional, recommended)

The scenery comes in **packs**: one core pack that every install needs, plus one pack per region.
Download only the regions where you want to fly. Without a region's pack the game still flies there,
over the real terrain shape with plain ground colours, and the status line says
`NO SCENERY PACK HERE / PLAIN GROUND`.

![Scenery regions](docs/images/scenery-regions.jpg)

| # | Pack | Covers | Download | File |
|---|---|---|---|---|
|  | **Core (needed once)** | Elevation for all 48 states, ground colours, airports, night lights, city buildings | 0.8 GB | `3DMicroFlight-scenery-core.zip` |
| 1 | **Pacific Northwest** | Washington, Oregon, north-west Idaho | 1.7 GB | `3DMicroFlight-scenery-pacific-northwest.zip` |
| 2 | **California and Nevada** | California, Nevada | 1.8 GB | `3DMicroFlight-scenery-california-nevada.zip` |
| 3 | **Idaho and western Montana** | Idaho, western Montana | 0.7 GB | `3DMicroFlight-scenery-idaho-montana-west.zip` |
| 4 | **Arizona and New Mexico** | Arizona, New Mexico, far west Texas | 1.9 GB | `3DMicroFlight-scenery-arizona-new-mexico.zip` |
| 5 | **Utah and Colorado** | Utah, Colorado | 1.1 GB | `3DMicroFlight-scenery-utah-colorado.zip` |
| 6 | **Wyoming and eastern Montana** | Wyoming, eastern Montana, northern Utah and Colorado | 1.6 GB | `3DMicroFlight-scenery-wyoming-montana-east.zip` |
| 7 | **Northern Plains** | North and South Dakota, Nebraska, western Minnesota and Iowa | 1.9 GB | `3DMicroFlight-scenery-northern-plains.zip` |
| 8 | **Kansas and Oklahoma** | Kansas, Oklahoma, Texas Panhandle | 1.2 GB | `3DMicroFlight-scenery-kansas-oklahoma.zip` |
| 9 | **Texas** | Texas | 1.4 GB | `3DMicroFlight-scenery-texas.zip` |
| 10 | **Great Lakes** | Minnesota, Wisconsin, Michigan, northern Iowa, Illinois, Indiana and Ohio | 1.9 GB | `3DMicroFlight-scenery-great-lakes.zip` |
| 11 | **Ohio Valley** | Missouri, southern Illinois, Indiana and Ohio, Kentucky | 1.3 GB | `3DMicroFlight-scenery-ohio-valley.zip` |
| 12 | **South Central** | Arkansas, Louisiana, Mississippi, western Tennessee | 1.4 GB | `3DMicroFlight-scenery-south-central.zip` |
| 13 | **Southeast** | Alabama, Georgia, Florida, the Carolinas, eastern Tennessee | 2.2 GB | `3DMicroFlight-scenery-southeast-part1.zip` + `3DMicroFlight-scenery-southeast-part2.zip` |
| 14 | **Mid-Atlantic** | Virginia, West Virginia, Maryland, Delaware, southern New Jersey | 0.8 GB | `3DMicroFlight-scenery-mid-atlantic.zip` |
| 15 | **Northeast** | Pennsylvania, New York, New Jersey, New England | 1.5 GB | `3DMicroFlight-scenery-northeast.zip` |

All packs together are about 23 GB to download (about 30 GB on the device).
The packs are on the **[scenery packs release](https://github.com/zedlavld/3DMicroFlight-Android/releases/tag/scenery-v1)**,
with `SHA256SUMS.txt` to check the downloads.

1. Download the core pack and the region packs you want. If you fly near a region border, get the neighbouring pack too,
   so the photos don't stop at the edge.
2. Extract them all into one folder on the PC. Each holds `3ds\CanyonFlight\scenery\...`, and the
   packs merge into one `scenery` folder. (Southeast comes in two parts: extract both.)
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
       ├── stream32          (one folder per tile block; more with each region)
       ├── elevation36
       ├── buildings
       ├── airports_fly.bin
       ├── airports_us.bin
       ├── ground_us4000.bin
       └── night_lights_us.bin
   ```

   USB copies run at about 400 MB a minute: a few minutes for the core pack and one region,
   about an hour for everything.

**Adding a region later:** extract its pack and copy its `stream32` folder into `scenery` the same way
(say yes to merging folders). The game finds it the next time it starts.

With adb instead: `adb push <folder>\3ds\CanyonFlight\scenery /sdcard/Android/data/com.threedmicroflight.app/files/`

Android's own Files app can't write into `Android/data`, so use a PC.

**3DS players:** the packs hold the same files as the 3DS v1.0 scenery zips plus the v1.1 data, so the
full set also works on a 3DS (extract to the SD card root). The 3DS version expects every region,
though: with some missing it shows TILE ERROR there.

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
| The ground is plain colour | Everywhere: the scenery is missing or in the wrong folder (check the layout in Step 2). In one area with `NO SCENERY PACK HERE`: that region's pack isn't installed. |
| Only 24 airports, or dark cities at night | The core pack is missing. Copy its `.bin` files into `scenery`. |
| Low frame rate | Pick a lower level in **Audio & controls > Graphics**. |
| "App not installed" when updating | The installed copy was signed with a different key. Uninstall it first (this deletes the scenery and saves). |
