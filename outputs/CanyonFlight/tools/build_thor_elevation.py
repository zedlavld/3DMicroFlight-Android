"""3DMicroFlight Thor (Android): 8 m elevation tiles from USGS 3DEP 1/3" (~10 m).

The 3DS game streams 100 m elevation (scenery/elevation32) and embeds finer
grids for Sedona (30 m) and Flagstaff (60 m). On the Thor the terrain mesh goes
down to 8 m cells near the aircraft, fed by these tiles:

  - one tile per 2048 m fine photo tile (same x, y keys), 257 x 257 samples at
    8 m, row 0 = south, edges shared with neighbours (bilinear lookups stay
    inside one tile)
  - coverage: the photo corridor (data/corridor_index.bin tier 0) plus RINGS
    rings of neighbours
  - source: Microsoft Planetary Computer collection 3dep-seamless, gsd 10
    (1 x 1 degree COGs), bilinear onto the tile grid in EPSG:4326 like the
    photo tiles (tools/build_thor_fine_tiles.py)

File h_x_y.bin (133,130 bytes):
  0  'CFELEV08'
  8  int32 x, int32 y, int32 samples (257), int32 spacing mm (8000),
     int32 units per metre (4), uint32 CRC-32 of the payload
  32 int16 heights[257][257], metres * 4
Index h_index.bin: 'CFEIDX01', uint32 count, then int32 x, y per tile (sorted).

Every tile is compared with the game's 100 m tiles; build_report.json lists
the mean and RMS difference (a datum or alignment error shows up there).

    python -P outputs/CanyonFlight/tools/build_thor_elevation.py [--rings 3] [--workers 6] [--limit N]
Output: $CF_DATA/elev_thor (~480 MB for 3 rings)
"""
from pathlib import Path
import argparse, concurrent.futures, json, math, os, struct, sys, time, urllib.request, zlib
import numpy as np
DATA = Path(os.environ.get('CF_DATA', 'CirrusFlightData'))  # local data root (photos, caches, builds)

os.environ.pop('SSLKEYLOGFILE', None)
ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'tools'))
OUT = Path(os.environ.get('CF_ELEV_THOR', str(DATA / 'elev_thor')))
ELEV100 = Path(__file__).resolve().parents[1] / 'sdmc/3ds/CanyonFlight/scenery' / 'elevation32'
LAT0 = 34.848598480225; LON0 = -111.78800201416
M = 6371000 * math.pi / 180; MX = M * math.cos(math.radians(LAT0))
SPAN = 2048.0; SAMPLES = 257; SPACING = SPAN / (SAMPLES - 1); UNITS = 4
STAC = 'https://planetarycomputer.microsoft.com/api/stac/v1/search'
SAS = 'https://planetarycomputer.microsoft.com/api/sas/v1/token/3dep-seamless'
E0, N0, ETILE, ESAMP = -793600.0, -409600.0, 25600.0, 257   # include/terrain_stream.h


def tile_keys(rings):
    from build_thor_fine_tiles import fine_keys
    k = set(fine_keys())
    return sorted({(x + dx, y + dy) for x, y in k for dx in range(-rings, rings + 1) for dy in range(-rings, rings + 1)})


def lonlat(e, n): return LON0 + e / MX, LAT0 + n / M
def path(x, y): return OUT / f'h_{x}_{y}.bin'


def stac_items(bbox):
    """All 10 m 3DEP items over bbox (lon/lat), paged."""
    body = {'collections': ['3dep-seamless'], 'bbox': bbox, 'limit': 500, 'query': {'gsd': {'eq': 10}}}
    items = []
    req = urllib.request.Request(STAC, data=json.dumps(body).encode(), headers={'Content-Type': 'application/json'})
    while req:
        page = json.load(urllib.request.urlopen(req, timeout=120))
        items += page['features']; req = None
        for link in page.get('links', []):
            if link.get('rel') == 'next':
                req = urllib.request.Request(link['href'], data=json.dumps(link.get('body', {})).encode() if link.get('method') == 'POST' else None,
                                             headers={'Content-Type': 'application/json'}, method=link.get('method', 'GET'))
    return [(it['bbox'], it['assets']['data']['href']) for it in items]


_token = {'value': None, 'time': 0.0}
def sas_token():
    if not _token['value'] or time.time() - _token['time'] > 1800:
        _token['value'] = json.load(urllib.request.urlopen(SAS, timeout=60))['token']; _token['time'] = time.time()
    return _token['value']


_e100 = {}
def elev100(e, n):
    """Game's 100 m elevation (bilinear) at arrays e, n; NaN where no tile."""
    fx = (e - E0) / 100.0; fy = (n - N0) / 100.0; out = np.full(e.shape, np.nan)
    ti = (fx // 256).astype(int); tj = (fy // 256).astype(int)
    for i, j in set(zip(ti.ravel(), tj.ravel())):
        if (i, j) not in _e100:
            p = ELEV100 / f'e_{i}_{j}.bin'
            _e100[(i, j)] = np.frombuffer(p.read_bytes()[16:], '<i2').reshape(ESAMP, ESAMP).astype(float) if p.exists() else None
        g = _e100[(i, j)]
        if g is None: continue
        m = (ti == i) & (tj == j); x = fx[m] - i * 256; y = fy[m] - j * 256
        cx = np.minimum(x.astype(int), 255); cy = np.minimum(y.astype(int), 255); ax = x - cx; ay = y - cy
        out[m] = (g[cy, cx] * (1 - ax) + g[cy, cx + 1] * ax) * (1 - ay) + (g[cy + 1, cx] * (1 - ax) + g[cy + 1, cx + 1] * ax) * ay
    return out


_open = {}
def dataset(href):
    import rasterio
    from httprange import BlockCache, opener_for
    if href not in _open:
        if len(_open) >= 4:
            old = next(iter(_open)); _open.pop(old).close()
        _open[href] = rasterio.open(href + '?' + sas_token(), opener=opener_for(BlockCache(160)))
    return _open[href]


def build(key, items):
    """Returns (key, status, mean diff vs 100 m, rms diff)."""
    import rasterio
    from rasterio.transform import from_origin
    from rasterio.warp import Resampling, reproject
    x, y = key; dest = path(x, y)
    if dest.exists():
        return key, 'kept', None, None
    w, s = x * SPAN, y * SPAN
    # Sample k sits at w + k*8 m: a pixel-is-area grid half a sample wider.
    lon_w, lat_n = lonlat(w - SPACING / 2, s + SPAN + SPACING / 2)
    transform = from_origin(lon_w, lat_n, SPACING / MX, SPACING / M)
    lon_e, lat_s = lonlat(w + SPAN + SPACING / 2, s - SPACING / 2)
    out = np.full((SAMPLES, SAMPLES), np.nan, np.float32)
    for bbox, href in items:
        if bbox[0] > lon_e or bbox[2] < lon_w or bbox[1] > lat_n or bbox[3] < lat_s: continue
        tmp = np.full((SAMPLES, SAMPLES), np.nan, np.float32)
        for attempt in range(4):
            try:
                src = dataset(href)
                reproject(source=rasterio.band(src, 1), destination=tmp, src_nodata=src.nodata, dst_nodata=np.nan,
                          dst_transform=transform, dst_crs='EPSG:4326', resampling=Resampling.bilinear)
                break
            except Exception:
                _open.pop(href, None); _token['time'] = 0
                if attempt == 3: raise
                time.sleep(5 * (attempt + 1))
        fill = np.isnan(out) & ~np.isnan(tmp); out[fill] = tmp[fill]
    if np.isnan(out).any() or (out < -400).any():
        return key, 'gap', None, None
    heights = out[::-1]                                  # row 0 = south
    q = np.clip(np.round(heights * UNITS), -32768, 32767).astype('<i2')
    payload = q.tobytes()
    header = b'CFELEV08' + struct.pack('<5iI', x, y, SAMPLES, int(SPACING * 1000), UNITS, zlib.crc32(payload))
    part = dest.with_suffix('.part'); part.write_bytes(header + payload); part.replace(dest)
    ee, nn = np.meshgrid(w + np.arange(0, SAMPLES, 16) * SPACING, s + np.arange(0, SAMPLES, 16) * SPACING)
    ref = elev100(ee, nn); d = heights[::16, ::16] - ref; d = d[~np.isnan(d)]
    return key, 'built', float(d.mean()) if d.size else None, float(np.sqrt((d ** 2).mean())) if d.size else None


def work(args):
    keys, items = args
    return [build(k, items) for k in keys]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--rings', type=int, default=3)
    ap.add_argument('--workers', type=int, default=6)
    ap.add_argument('--limit', type=int, default=0, help='only the first N tiles (testing)')
    a = ap.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    keys = tile_keys(a.rings)
    if a.limit: keys = keys[:a.limit]
    xs = [k[0] for k in keys]; ys = [k[1] for k in keys]
    lo = lonlat(min(xs) * SPAN - 50, min(ys) * SPAN - 50); hi = lonlat((max(xs) + 1) * SPAN + 50, (max(ys) + 1) * SPAN + 50)
    items = stac_items([lo[0], lo[1], hi[0], hi[1]])
    print(f'{len(keys)} tiles, {len(items)} 3DEP 10 m source files', flush=True)
    # Group by 1-degree source cell so a worker reuses the same COG blocks.
    groups = {}
    for k in keys:
        lon, lat = lonlat((k[0] + .5) * SPAN, (k[1] + .5) * SPAN)
        groups.setdefault((math.floor(lon), math.floor(lat)), []).append(k)
    jobs = []
    for g in groups.values():
        g.sort(key=lambda k: (k[1], k[0]))
        for i in range(0, len(g), 40): jobs.append((g[i:i + 40], items))
    report = {}; done = 0; t0 = time.time()
    with concurrent.futures.ProcessPoolExecutor(a.workers) as pool:
        for results in pool.map(work, jobs):
            for key, status, mean, rms in results:
                report[f'{key[0]}_{key[1]}'] = {'status': status, 'mean_diff_vs_100m': mean, 'rms_diff_vs_100m': rms}
            done += len(results)
            print(f'ELEV {done}/{len(keys)} {time.time() - t0:.0f} s', flush=True)
    present = sorted((x, y) for x, y in keys if path(x, y).exists())
    (OUT / 'h_index.bin').write_bytes(b'CFEIDX01' + struct.pack('<I', len(present)) + b''.join(struct.pack('<2i', *k) for k in present))
    (OUT / 'build_report.json').write_text(json.dumps(report, indent=1))
    built = [v for v in report.values() if v['rms_diff_vs_100m'] is not None]
    gaps = sum(v['status'] == 'gap' for v in report.values())
    if built:
        print('vs 100 m: mean %.2f m, median RMS %.2f m, %d gaps' % (np.mean([v['mean_diff_vs_100m'] for v in built]),
              np.median([v['rms_diff_vs_100m'] for v in built]), gaps))
    print('DONE', len(present), 'tiles in index')


if __name__ == '__main__':
    main()
