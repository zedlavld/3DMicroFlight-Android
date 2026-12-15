# 3DMicroFlight on the AYN Thor (Android)

The Thor build (branch `thor-android`) runs the shared game code on Android
through a small libctru/citro3d/citro2d layer (`android/shim`). Build with
`python -P tools/build_android.py`; copy data with `tools/push_android_data.py`.

## Data sources and credits (Thor-only data)

| Data | Source | Licence / terms | Tool |
|---|---|---|---|
| 0.5 m photo tiles | USDA NAIP via Microsoft Planetary Computer (`naip`) | US public domain | `tools/build_thor_fine_tiles.py` |
| 8 m elevation | USGS 3DEP 1/3 arc-second via Planetary Computer (`3dep-seamless`) | US public domain | `tools/build_thor_elevation.py` |
| Taxiways, hold-short positions, windsocks, airport buildings | OpenStreetMap via the Overpass API | © OpenStreetMap contributors, ODbL 1.0 | `tools/build_thor_airports.py` |
| City and town buildings (footprints) | Microsoft US Building Footprints 2022 via Planetary Computer (`ms-buildings`) | ODbL 1.0 | `tools/build_thor_objects.py` |
| Tall-building heights (height, building:levels) | OpenStreetMap via the Overpass API | © OpenStreetMap contributors, ODbL 1.0 | `tools/build_thor_objects.py --cities` |
| Building heights and roof tiers (Las Vegas valley) | USGS 3DEP lidar point cloud NV_ClarkCo_2_B22 (2022), AWS open data `usgs-lidar-public` | US public domain | `tools/build_thor_lidar.py`, `tools/build_thor_objects.py` |
| Building heights and roof tiers (Tucson) | USGS 3DEP lidar point cloud AZ_PimaCo_2_2021 (2021), AWS open data `usgs-lidar-public` | US public domain | `tools/build_thor_lidar.py`, `tools/build_thor_objects.py` |
| Building heights and roof tiers (Duluth) | USGS 3DEP lidar point cloud MN_LakeSuperior_1_2021 (2021), AWS open data `usgs-lidar-public` | US public domain | `tools/build_thor_lidar.py`, `tools/build_thor_objects.py` |
| Trees | detected in the NAIP 0.5 m photos above | (derived) | `tools/build_thor_objects.py` |
| Landmark positions, outlines, headings | OpenStreetMap | © OpenStreetMap contributors, ODbL 1.0 | `source/thor_landmarks.c` (models are original, from published dimensions) |
| Real-time weather (METARs, fetched in the app when "Real-time (METAR)" weather is chosen; not stored in the APK) | NOAA Aviation Weather Center, aviationweather.gov Data API | US public domain | `android/java/.../LiveWeather.java`, `source/live_weather.c` |

### Map data licence (ODbL)

The map data built from the ODbL sources above is shared under the Open Database Licence 1.0
(https://opendatacommons.org/licenses/odbl/1-0/):

- `thor_airports.bin`, the `objects/` building tiles and the landmark coordinates in `source/thor_landmarks.c`
- They carry the attribution "© OpenStreetMap contributors" (https://www.openstreetmap.org/copyright) and
  "Microsoft US Building Footprints" (https://github.com/microsoft/USBuildingFootprints).
- Anyone may use, share and adapt that derived data under the same licence.
- The tools that produce it are in `tools/` (see the table).

The game code (MIT) and the original models and art (CC BY 4.0) are not covered by ODbL.

**Rule for new Thor additions:**

- assets: CC BY, CC0 or public domain
- map data: also ODbL

The 3DS data (photos, 100 m elevation, runway records) is described in
`IMAGERY.md`, `ARIZONA_V31.md` and `AIRPORTS_V25.md`.

X-Plane for Android is used only as a visual benchmark; none of its data,
models, textures or airport layouts are used.

## Thor-only features (all behind `CF_ANDROID`)

- 1920x1080 top screen with 4x MSAA and 16x anisotropic filtering; lower screen
  on the second display
- 0.5 m photo tiles (CFSTRM17) and 8 m terrain with 10 LOD rings of 64 cells
- per-pixel aircraft lighting, lamp glows, landing light
- G1000-style PFD/MFD on the cockpit panel and the PFD on the lower screen
  (simulated data only; no invented radios, fuel or engine temperatures)
- real airport layouts (OpenStreetMap) with taxiway paint, hold-short bars,
  buildings, windsocks and taxiway edge lights; FAA touchdown-zone markings
- 11.2 million trees and 754,000 buildings over the 0.5 m photo area, drawn
  instanced (`android/shim/objects.c`), streamed per tile (`source/thor_objects.c`)
- 13 landmark models built from simple shapes (`source/thor_landmarks.c`): Golden Gate Bridge,
  Hoover Dam and its bypass bridge, Gateway Arch, Washington Monument, US Capitol, Lincoln Memorial,
  Empire State Building, Willis Tower, Luxor, The STRAT, Space Needle, Statue of Liberty
- vegetation by life zone (elevation, towns): spruce-fir and ponderosa pine up high,
  pinyon-juniper and scrub oak, chaparral, desert shrubs and mesquite, cottonwoods
  where the photo is lush, shade trees, pines and (below 800 m) palms in towns

## Graphics quality levels (Android)

`android/shim/quality.c` (all Android-only): Very low / Low / Medium / High, High = the Thor look.

| Setting | High | Medium | Low | Very low |
|---|---|---|---|---|
| Top image scale / MSAA | 1.0 / 4x | 0.8 / 4x | 0.6 / 2x | 0.5 / none |
| Anisotropic filtering cap | 16x | 8x | 4x | 2x |
| 4096 px photo tiles | full | full | 2048 px (top mip skipped) | 2048 px |
| Trees: all / none beyond | 600 / 2500 m | 400 / 1600 m | 250 / 900 m | none |
| Buildings and lidar prisms | 7500 m | 5000 m | 3000 m | 500 m |
| Landmark range / near city-light rings | 1.0 / 1.0 | 0.75 / 0.8 | 0.5 / 0.6 | 0.35 / 0.4 |
| Cockpit glass PFD/MFD: pixel scale / MSAA / redraws | 2 / 4x / every frame | 1.5 / 4x / every frame | 1 / none / 15 per s | 0.75 / none / 10 per s |

- With one screen (phones, tablets) the view and panel images are no bigger than the boxes they are shown in.
- Entry GPUs (Mali-G31/G51/G52/G57) start at Very low, other Malis below G710 at Low.
- First start: guess from `GL_RENDERER`, then the first 10 s of flight benchmark it (frame time; steps
  down under 50 FPS, up at 58+ FPS, down to Very low) and save `files/quality.txt` (level, benchmarked, user-set, GPU name;
  a different GPU starts over). Audio & controls has a Graphics row.
- In flight: ~15 s under 45 FPS steps down one level (saved); `AThermal` status SEVERE steps down (not saved).
- `files/quality_override.txt` (`level 1`, `scale 0.7`, `msaa 2`, `aniso 8`, `photo 1`, `trees 400 1600`,
  `buildings 5000`, `landmarks 0.5`, `lights 0.6`) pins the settings for measurements and turns off the automatic changes.
- Autotests add a `graphics ... GPU ... ms` line per case. Adreno timer queries read low (High: 4-8 ms
  GPU against 18-21 ms frames), so compare FPS, not GPU ms, across devices.
- Thor (Dec 9, SR22): High 55 / 54 / 48 FPS at Sedona takeoff / Las Vegas Strip / Las Vegas night (as before the
  levels: 58 / 55 / 47); Medium and Low 60 FPS everywhere. High sits just over the 16.7 ms budget: 2x MSAA,
  0.8 scale, no trees and buildings, or fewer lights each alone give 60 FPS.
