# 3DMicroFlight Android long test, ECOPAD A30Pro tablet (Dec 14)

Unisoc T606 (ums9230), Mali-G57 (1 core), Android 16, 1280 x 800, about 7 in: strip layout.
Graphics locked at **Low** (render scale 0.60) for all 31 cases; build v1.1p20 (thor-android).
Run in two parts: 15:26 (first 10 cases, stopped to install the new touch buttons) and 16:12 (the other 21).

- All 31 cases flown, 0 rejected (after copying airports_fly.bin), **no crashes, no ANRs**.
- FPS 5.2 to 10.8, median 9.4. The GPU takes 90-190 ms per frame:
  outside views settle at ~10 FPS (110 ms) everywhere; cockpit views are 5-6 FPS (~125 ms CPU to record the cockpit).
- Heat: thermal status at most 2 (moderate), never 3 (throttling); hottest sensor 82 C; battery 29-30 C.
  Battery 89% -> 71% over ~2.5 h while plugged in (the charger does not keep up).
- Scenery first load 0-16 s per case. One spike of 801 ms (Denver snow, cockpit) and 680 ms (737 route).
- f01 (Tucson -> Phoenix) ended 17 km out on approach: the case's 30 min of shots ran out before the landing.
- For comparison, part A at High: 2.9-6.2 FPS (GPU 160-320 ms).

| Part | Case | FPS | p95 ms | worst ms | GPU ms | CPU record ms | load s |
|---|---|---|---|---|---|---|---|
| A | a01_sez_sr22_climb_noon | 7.5 | 201.0 | 561.0 | 126.02 | 20.15 | 13.0 |
| A | a02_gcn_sr22_cruise_ckpt | 5.2 | 207.0 | 216.0 | 186.83 | 126.09 | 19.3 |
| A | a03_flg_sr22_takeoff_dawn | 6.7 | 186.0 | 267.0 | 143.89 | 12.78 | 14.1 |
| A | a04_pga_sf50_cruise_cloud | 9.6 | 113.0 | 163.0 | 99.28 | 19.36 | 10.4 |
| B | b01_phx_sf50_climb_day | 9.0 | 146.0 | 198.0 | 105.69 | 17.68 | 11.1 |
| B | b02_las_b737_takeoff_day | 9.1 | 128.0 | 150.0 | 104.90 | 15.43 | 12.1 |
| B | b03_lax_a321_approach_cloud | 9.5 | 112.0 | 129.0 | 100.53 | 16.52 | 6.0 |
| B | b04_sfo_sr22_cruise_ckpt | 6.0 | 181.0 | 186.0 | 162.29 | 127.46 | 10.9 |
| B | b05_ord_b737_climb_day | 8.1 | 182.0 | 239.0 | 116.84 | 13.05 | 10.0 |
| B | b06_lga_a321_approach_day | 9.9 | 110.0 | 123.0 | 96.55 | 13.16 | 7.9 |
| C | c01_las_sf50_climb_night | 8.4 | 163.0 | 187.0 | 113.69 | 19.72 | 0.0 |
| C | c02_phx_sr22_cruise_night | 5.8 | 188.0 | 284.0 | 167.83 | 127.47 | 17.4 |
| C | c03_jfk_a321_approach_night | 10.3 | 110.0 | 113.0 | 91.63 | 13.73 | 1.5 |
| C | c04_ord_b737_takeoff_ncloud | 9.6 | 111.0 | 134.0 | 98.73 | 12.44 | 10.3 |
| C | c05_lax_sf50_cruise_late | 8.6 | 146.0 | 182.0 | 111.22 | 15.65 | 6.8 |
| C | c06_sea_sr22_approach_dusk | 10.0 | 110.0 | 115.0 | 95.22 | 17.35 | 10.3 |
| C | c07_den_sf50_climb_dawn | 10.3 | 110.0 | 111.0 | 91.23 | 15.30 | 10.0 |
| D | d01_dfw_b737_climb_storm | 9.8 | 110.0 | 113.0 | 97.26 | 17.36 | 10.0 |
| D | d02_msp_sr22_approach_snow | 9.4 | 126.0 | 129.0 | 101.09 | 18.52 | 8.1 |
| D | d03_den_sf50_cruise_snow_ck | 5.3 | 194.0 | 801.0 | 180.21 | 131.59 | 16.1 |
| D | d04_slc_sf50_climb_varied | 9.8 | 111.0 | 128.0 | 96.95 | 16.96 | 10.2 |
| D | d05_atl_a321_approach_var | 9.3 | 126.0 | 164.0 | 102.13 | 17.27 | 7.6 |
| D | d06_mia_b737_cruise_nstorm | 9.1 | 128.0 | 130.0 | 104.43 | 16.92 | 7.6 |
| D | d07_sfo_sr22_climb_live | 10.3 | 110.0 | 111.0 | 91.89 | 16.61 | 7.5 |
| E | e01_lsv_f16_pull | 10.6 | 111.0 | 148.0 | 95.00 | 13.15 | 7.4 |
| E | e02_lsv_f16_roll | 10.8 | 111.0 | 121.0 | 92.90 | 12.88 | 0.0 |
| E | e03_sez_sr22_stall | 9.3 | 139.0 | 150.0 | 110.94 | 17.93 | 10.4 |
| E | e04_phx_sf50_goaround | 8.7 | 165.0 | 187.0 | 119.91 | 17.29 | 9.1 |
| F | f01_tus_phx_sf50_land | 9.9 | 111.0 | 132.0 | 93.38 | 18.71 | 11.0 |
| F | f02_las_phx_b737_fl250 | 10.1 | 110.0 | 680.0 | 90.28 | 15.88 | 12.3 |
| G | g01_las_sf50_hold_night | 10.2 | 111.0 | 112.0 | 91.30 | 15.93 | 9.9 |

Parts: A light: desert, day, B cities by day, C night / dusk / dawn, D weather, E manoeuvres, F autopilot routes, G heat soak

Raw results: $CF_DATA/android_tests/A30Pro_A_20261214_1526 and _1612 (shots, profiles, logcat, telemetry).
