# 3DMicroFlight scenery packs v1

The US scenery for 3DMicroFlight on Android, split into a **core pack** that every install needs and
**15 region packs**, so you download only where you want to fly.

![Scenery regions](https://raw.githubusercontent.com/zedlavld/3DMicroFlight-Android/main/docs/images/scenery-regions.jpg)

- **Core (0.8 GB):** elevation for all 48 states, ground colours, about 3,900 airports, night lights and city buildings.
- **Regions (0.7-2.2 GB each):** aerial photos (USDA NAIP) of one part of the country.
- All 16 together: about 23 GB to download, about 30 GB on the device.

Installing: see [INSTALL.md](https://github.com/zedlavld/3DMicroFlight-Android/blob/main/INSTALL.md#step-2-copy-the-scenery-optional-recommended).
Extract the packs into one folder and copy the contents of `3ds/CanyonFlight/scenery` into the app's
`files/scenery` folder. Regions can be added later the same way.

Where a region isn't installed, the game flies over the real terrain with plain ground colours and says
`NO SCENERY PACK HERE / PLAIN GROUND` (Android 0.3 beta and later; older builds show TILE ERROR there).

The packs hold the same files as the 3DS v1.0 scenery zips and the v1.1 data and buildings zips,
regrouped by region. They were made with `outputs/CanyonFlight/tools/make_region_packs.py`.
`SHA256SUMS.txt` has the checksums.

Photos: USDA NAIP; elevation: USGS 3DEP (public domain). Airports and buildings: OpenStreetMap
(© OpenStreetMap contributors) and Microsoft US Building Footprints, ODbL 1.0. See THIRD_PARTY_NOTICES.md.
