"""3DMicroFlight Thor (Android): 1 m height grids from USGS 3DEP lidar, for building heights.

Source: USGS 3D Elevation Program lidar point clouds (public domain), read as Entwine
Point Tiles from the AWS open data bucket usgs-lidar-public (only the nodes inside the
region, down to --depth). Las Vegas: NV_ClarkCo_2_B22 (Clark County, 2022); Tucson: AZ_PimaCo_2_2021 (Pima County,
2021); Duluth: MN_LakeSuperior_1_2021 (Lake Superior, 2021).

Output $CF_DATA/lidar/<region>.npz (a chunked region: <region>_<row>_<col>.npz),
grids in the game frame (x east, y north, cells of res m from the south-west corner e0, n0;
row 0 = south):
  top  int16 dm  highest non-noise return (0: no points)
  bld  int16 dm  highest building return (class 6; 0: none)
  gnd  int16 dm  ground (class 2), holes filled from the nearest ground
Heights above ground: (top - gnd) / 10. tools/build_thor_objects.py reads these.

    python -P outputs/CanyonFlight/tools/build_thor_lidar.py las_vegas|las_vegas_valley [--depth N] [--probe]
"""
from pathlib import Path
import argparse, concurrent.futures, io, json, math, os, sys, time, urllib.request
import numpy as np
DATA = Path(os.environ.get('CF_DATA', 'CirrusFlightData'))  # local data root (photos, caches, builds)

os.environ.pop('SSLKEYLOGFILE', None)
BUCKET = 'https://s3-us-west-2.amazonaws.com/usgs-lidar-public'
OUT = (DATA / 'lidar')
LAT0 = 34.848598480225; LON0 = -111.78800201416
M = 6371000 * math.pi / 180; MX = M * math.cos(math.radians(LAT0)); R = 6378137.0
# region: (south, north, west, east, EPT set, cell m, EPT depth, chunk degrees or 0)
# las_vegas (the Strip and downtown, 1 m) is used first where it overlaps the valley grids.
REGIONS = {
    'las_vegas': (36.075, 36.180, -115.200, -115.130, 'NV_ClarkCo_2_B22', 1.0, 10, 0),
    'las_vegas_valley': (35.950, 36.350, -115.400, -114.950, 'NV_ClarkCo_2_B22', 2.0, 9, 0.1),
    'tucson': (32.121, 32.319, -111.067, -110.833, 'AZ_PimaCo_2_2021', 2.0, 0, 0.1),      # Pima County 2021
    'duluth': (46.689, 46.851, -92.238, -92.002, 'MN_LakeSuperior_1_2021', 2.0, 0, 0.1),  # Lake Superior 2021
}


def local(lon, lat): return (lon - LON0) * MX, (lat - LAT0) * M
def merc(lon, lat): return np.radians(lon) * R, R * np.log(np.tan(np.pi / 4 + np.radians(lat) / 2))
def unmerc(x, y): return np.degrees(x / R), np.degrees(np.arctan(np.sinh(y / R)))


def get(url, tries=6):
    for i in range(tries):
        try: return urllib.request.urlopen(urllib.request.Request(url, headers={'User-Agent': '3DMicroFlight-scenery-tools/1.0'}), timeout=120).read()
        except Exception as e:
            if i == tries - 1: raise
            time.sleep(3 + 5 * i)


def nodes(ept_set, info, box, depth):
    """EPT nodes (d, x, y, z) whose xy bounds meet box (mercator x0, y0, x1, y1), to depth."""
    b = info['bounds']; size = b[3] - b[0]; out = []
    def meets(d, x, y):
        s = size / 2 ** d; nx, ny = b[0] + x * s, b[1] + y * s
        return nx < box[2] and nx + s > box[0] and ny < box[3] and ny + s > box[1]
    pages = ['0-0-0-0']
    while pages:
        h = json.loads(get(f'{BUCKET}/{ept_set}/ept-hierarchy/{pages.pop()}.json'))
        for k, n in h.items():
            d, x, y, z = map(int, k.split('-'))
            if d > depth or not meets(d, x, y): continue
            if n == -1:
                if d < depth: pages.append(k)
                else: out.append((d, x, y, z, None))     # count unknown, fetch anyway
            elif n > 0: out.append((d, x, y, z, n))
    # a page's root node is listed in its parent page with -1 and again inside the page
    seen = {}
    for d, x, y, z, n in out:
        if (d, x, y, z) not in seen or seen[(d, x, y, z)] is None: seen[(d, x, y, z)] = n
    return [(k, n) for k, n in seen.items()]


def read_node(ept_set, key):
    import laspy
    cache = OUT / 'ept_cache' / ept_set / ('%d-%d-%d-%d.laz' % key)
    if cache.exists(): raw = cache.read_bytes()
    else:
        raw = get(f'{BUCKET}/{ept_set}/ept-data/%d-%d-%d-%d.laz' % key)
        cache.parent.mkdir(parents=True, exist_ok=True); tmp = cache.with_suffix('.part'); tmp.write_bytes(raw); tmp.replace(cache)
    las = laspy.read(io.BytesIO(raw))
    return np.asarray(las.x), np.asarray(las.y), np.asarray(las.z, np.float32), np.asarray(las.classification, np.uint8)


def grid(name, s, n, w, e, todo, res, ept_set, workers):
    """Build one region's grids from the EPT nodes that meet it (res m cells)."""
    mx0, my0 = merc(w, s); mx1, my1 = merc(e, n)
    todo = [(k, c) for k, c in todo if meets_box(k, (mx0, my0, mx1, my1))]
    e0, n0 = local(w, s); e1, n1 = local(e, n); e0, n0 = math.floor(e0), math.floor(n0)
    W, H = int(math.ceil((e1 - e0) / res)), int(math.ceil((n1 - n0) / res)); print(f'{name}: grid {W} x {H} cells of {res:g} m, {len(todo)} nodes', flush=True)
    top = np.full(W * H, -1e9, np.float32); bld = np.full(W * H, -1e9, np.float32); gnd = np.full(W * H, 1e9, np.float32)
    t0 = time.time(); done = pts = 0
    with concurrent.futures.ThreadPoolExecutor(workers) as pool:
        futs = [pool.submit(read_node, ept_set, k) for k, _ in todo]
        for f in concurrent.futures.as_completed(futs):
            x, y, z, c = f.result(); done += 1
            lon, lat = unmerc(x, y); le, ln = local(lon, lat)
            i = ((le - e0) / res).astype(np.int64); j = ((ln - n0) / res).astype(np.int64)
            ok = (i >= 0) & (i < W) & (j >= 0) & (j < H) & (c != 7)   # 18 (high noise) holds the tops of the towers here
            i, j, z, c = i[ok], j[ok], z[ok], c[ok]; cell = j * W + i; pts += len(z)
            np.maximum.at(top, cell, z)
            b = c == 6; np.maximum.at(bld, cell[b], z[b])
            g = c == 2; np.minimum.at(gnd, cell[g], z[g])
            if done % 500 == 0 or done == len(futs): print(f'LIDAR {name} {done}/{len(futs)} nodes, {pts / 1e6:.0f} M points, {time.time() - t0:.0f} s', flush=True)
    from scipy import ndimage
    gnd = gnd.reshape(H, W); hole = gnd > 1e8
    if hole.all(): print(f'{name}: no ground points, skipped', flush=True); return
    idx = ndimage.distance_transform_edt(hole, return_distances=False, return_indices=True)
    gnd = gnd[idx[0], idx[1]]
    # stray returns (birds, wires, the 'high noise' class): never above the median of the 3 x 3 cells that have points
    t = top.reshape(H, W); t[t < -1e8] = np.nan; pad = np.pad(t, 1, constant_values=np.nan); out = np.empty_like(t)
    for r in range(0, H, 512):
        st = np.stack([pad[r + dj:r + dj + min(512, H - r), di:di + W] for dj in range(3) for di in range(3)])
        with np.errstate(all='ignore'), __import__('warnings').catch_warnings():
            __import__('warnings').simplefilter('ignore'); out[r:r + 512] = np.minimum(t[r:r + 512], np.nanmedian(st, axis=0))
    top = np.where(np.isfinite(out), out, -1e9).ravel()
    def dm(a, empty): a = a.reshape(H, W); return np.where(a < -1e8 if empty else False, 0, np.round(a * 10)).astype(np.int16)
    OUT.mkdir(parents=True, exist_ok=True)
    np.savez_compressed(OUT / f'{name}.npz', e0=e0, n0=n0, res=float(res), top=dm(top, True), bld=dm(bld, True),
                        gnd=np.round(gnd * 10).astype(np.int16), source=ept_set)
    print(f'DONE {name}: {pts / 1e6:.0f} M points, cells with points {np.mean(dm(top, True) != 0) * 100:.0f}%, {time.time() - t0:.0f} s', flush=True)


_info = {}
def meets_box(k, box):
    b = _info['bounds']; d, x, y, z = k; sz = (b[3] - b[0]) / 2 ** d; nx, ny = b[0] + x * sz, b[1] + y * sz
    return nx < box[2] and nx + sz > box[0] and ny < box[3] and ny + sz > box[1]


def main():
    ap = argparse.ArgumentParser(); ap.add_argument('region'); ap.add_argument('--depth', type=int)
    ap.add_argument('--probe', action='store_true'); ap.add_argument('--workers', type=int, default=12); a = ap.parse_args()
    s, n, w, e, ept_set, res, depth, chunk = REGIONS[a.region]; depth = a.depth or depth
    info = json.loads(get(f'{BUCKET}/{ept_set}/ept.json')); _info.update(info)
    if not depth:   # depth 0: the shallowest whose point spacing is at most the cell size
        size = info['bounds'][3] - info['bounds'][0]; depth = 0
        while size / 2 ** depth / info['span'] * math.cos(math.radians((s + n) / 2)) > res: depth += 1
    mx0, my0 = merc(w, s); mx1, my1 = merc(e, n); box = (mx0, my0, mx1, my1)
    listing = OUT / 'ept_cache' / ept_set / f'nodes_{a.region}_{depth}.json'
    if listing.exists(): todo = [(tuple(k), c) for k, c in json.loads(listing.read_text())]
    else:
        todo = nodes(ept_set, info, box, depth)
        listing.parent.mkdir(parents=True, exist_ok=True); listing.write_text(json.dumps(todo))
    size = info['bounds'][3] - info['bounds'][0]
    by = {}
    for (d, *_), c in todo: by.setdefault(d, [0, 0]); by[d][0] += 1; by[d][1] += c or 0
    for d in sorted(by): print(f'depth {d}: {by[d][0]} nodes, {by[d][1]/1e6:.1f} M points, spacing {size / 2 ** d / info["span"] * math.cos(math.radians((s + n) / 2)):.2f} m', flush=True)
    if a.probe: return
    if not chunk: grid(a.region, s, n, w, e, todo, res, ept_set, a.workers); return
    rows, cols = int(math.ceil((n - s) / chunk - 1e-9)), int(math.ceil((e - w) / chunk - 1e-9))
    for r in range(rows):
        for c in range(cols):
            name = f'{a.region}_{r}_{c}'
            if (OUT / f'{name}.npz').exists(): print(f'{name}: kept', flush=True); continue
            grid(name, s + r * chunk, min(s + (r + 1) * chunk, n), w + c * chunk, min(w + (c + 1) * chunk, e), todo, res, ept_set, a.workers)


if __name__ == '__main__':
    main()
