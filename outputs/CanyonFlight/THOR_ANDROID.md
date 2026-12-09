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
