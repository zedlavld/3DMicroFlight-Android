"""3DMicroFlight Thor (Android): trees and buildings per 2048 m fine tile.

Trees come from the 0.5 m photo tiles already on disk (tools/build_thor_fine_tiles.py
cache, $CF_DATA/naip_hd): a greenness index (2G - R - B) on dark pixels
marks crowns; crowns are local maxima on a 3 m grid, sized by the patch and coloured
from the photo, typed by life zone (see vegetation()).
At most TREE_CAP per tile, stored in shuffled order so a prefix is a uniform subset
(the game draws fewer far away).

Buildings come from the Microsoft US Building Footprints (2022, ODbL) on Microsoft
Planetary Computer (collection ms-buildings, quadkey-9 Parquet partitions, cached in
$CF_DATA/ms_buildings). Each footprint becomes an oriented box (minimum-area
rectangle); height from footprint area (the US release has no heights); roof colour
from the photo. Footprints on OpenStreetMap airport buildings are skipped (those are
drawn from tools/build_thor_airports.py data).

Ground heights from the 8 m tiles (tools/build_thor_elevation.py). Where a USGS lidar grid
covers a footprint (tools/build_thor_lidar.py), its height is measured from the lidar.

File o_x_y.bin:
  'CFOBJ001' or 'CFOBJ002', i32 x, i32 y, u32 trees, u32 buildings
  trees:     f32 e, n, z (tile-relative e/n, absolute z), u8 r, g, b, kind, u16 radius cm, u16 height cm   (20 B)
  buildings: f32 e, n, z, yaw (rad, of the length axis from east), u16 length dm, width dm, height dm,
             u8 roof r, g, b, wall r, g, b                                                     (28 B)
  CFOBJ002 then: u32 count, buildings of real outline (lidar areas; see prism_bytes()):
             f32 e, n (centroid), z; u8 roof r, g, b, wall r, g, b, parts, 0; per part: u16 top dm,
             rings, triangles, ring lengths; i16 x, y (dm from the tile's south-west corner,
             outer ring anticlockwise, holes clockwise); u16 roof triangles (indices into the rings)
plus o_index.bin ('CFOIDX01', u32 count, i32 x, y ...).

    python -P outputs/CanyonFlight/tools/build_thor_objects.py [--workers 4] [--limit N]
Output: $CF_DATA/objects_thor
"""
from pathlib import Path
import argparse, concurrent.futures, io, json, math, os, re, struct, sys, time, urllib.parse, urllib.request
import numpy as np
DATA = Path(os.environ.get('CF_DATA', 'CirrusFlightData'))  # local data root (photos, caches, builds)

os.environ.pop('SSLKEYLOGFILE', None)
ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'tools'))
PHOTOS = (DATA / 'naip_hd')
ELEV = (DATA / 'elev_thor')
CACHE = (DATA / 'ms_buildings')
OUT = Path(os.environ.get('CF_OBJECTS_THOR', str(DATA / 'objects_thor')))
LAT0 = 34.848598480225; LON0 = -111.78800201416
M = 6371000 * math.pi / 180; MX = M * math.cos(math.radians(LAT0))
FORCE = os.environ.get('CF_OBJECTS_FORCE') == '1'
SPAN = 2048.0; STEP_OLD = SPAN / 1022; TREE_CAP = 12000; CELL = 3.0
PREFIX = 'global/2022-07-06/ml-buildings.parquet/RegionName=United States/quadkey='
BLOB = 'https://bingmlbuildings.blob.core.windows.net/footprints'


def lonlat(e, n): return LON0 + e / MX, LAT0 + n / M
def local(lon, lat): return (lon - LON0) * MX, (lat - LAT0) * M


def quadkey(lat, lon, z=9):
    x = (lon + 180) / 360; s = math.sin(math.radians(lat)); y = .5 - math.log((1 + s) / (1 - s)) / (4 * math.pi)
    tx, ty = int(x * 2 ** z), int(y * 2 ** z); q = ''
    for i in range(z, 0, -1):
        m = 1 << (i - 1); q += str((1 if tx & m else 0) + (2 if ty & m else 0))
    return q


_token = {'v': None, 't': 0}
def token():
    if not _token['v'] or time.time() - _token['t'] > 1800:
        _token['v'] = json.load(urllib.request.urlopen('https://planetarycomputer.microsoft.com/api/sas/v1/token/bingmlbuildings/footprints', timeout=60))['token']
        _token['t'] = time.time()
    return _token['v']


def fetch(url, timeout, done_tag=None):
    """GET with retries and resume (Range) after a dropped connection. The blob
    listing sometimes ends without its final chunk; that XML is complete (ends with
    done_tag), so the partial body is used."""
    import http.client
    body, err = b'', None
    for attempt in range(8):
        try:
            req = urllib.request.Request(url, headers={'Range': f'bytes={len(body)}-'} if body else {})
            r = urllib.request.urlopen(req, timeout=timeout)
            if body and r.status != 206: body = b''
            return body + r.read()
        except http.client.IncompleteRead as e:
            if done_tag and e.partial.rstrip().endswith(done_tag): return e.partial
            if not done_tag: body += e.partial
            err = e
        except (OSError, http.client.HTTPException) as e:
            err = e
        time.sleep(2 + 3 * attempt)
    raise err


def partition(q):
    """Footprint polygons (lon/lat rings) of one quadkey-9 cell, cached as .npz."""
    path = CACHE / f'{q}.npz'
    if not path.exists():
        import pyarrow.parquet as pq
        listing = fetch(f'{BLOB}?restype=container&comp=list&prefix={urllib.parse.quote(PREFIX + q + "/")}&{token()}', 120, b'</EnumerationResults>').decode()
        rings, offsets = [], [0]
        for name in re.findall(r'<Name>(.*?\.parquet)</Name>', listing):
            raw = fetch(f'{BLOB}/{urllib.parse.quote(name)}?{token()}', 600)
            for wkb in pq.read_table(io.BytesIO(raw), columns=['geometry']).column('geometry').to_pylist():
                ring = wkb_ring(wkb)
                if ring is not None: rings.append(ring); offsets.append(offsets[-1] + len(ring))
        CACHE.mkdir(parents=True, exist_ok=True)
        np.savez_compressed(path, pts=np.concatenate(rings) if rings else np.zeros((0, 2)), off=np.array(offsets))
    d = np.load(path); pts, off = d['pts'], d['off']
    return [pts[off[i]:off[i + 1]] for i in range(len(off) - 1)]


def wkb_ring(b):
    """Outer ring of a WKB Polygon/MultiPolygon (first polygon) as an (n,2) lon/lat array."""
    if not b: return None
    le = b[0] == 1; fmt = '<' if le else '>'
    gtype = struct.unpack_from(fmt + 'I', b, 1)[0] & 0xff; o = 5
    if gtype == 6:                              # MultiPolygon: use the first polygon
        o += 4; le = b[o] == 1; fmt = '<' if le else '>'; o += 5
    elif gtype != 3: return None
    nrings = struct.unpack_from(fmt + 'I', b, o)[0]; o += 4
    if nrings < 1: return None
    n = struct.unpack_from(fmt + 'I', b, o)[0]; o += 4
    return np.frombuffer(b, dtype=fmt + 'f8', count=2 * n, offset=o).reshape(n, 2)


def min_rect(p):
    """Minimum-area rectangle of points p (n,2): centre, yaw, length, width."""
    from numpy.linalg import norm
    pts = np.unique(p.round(3), axis=0)
    if len(pts) < 3: return None
    # convex hull (monotone chain)
    pts = pts[np.lexsort((pts[:, 1], pts[:, 0]))]
    def half(seq):
        h = []
        for q in seq:
            while len(h) >= 2 and ((h[-1][0] - h[-2][0]) * (q[1] - h[-2][1]) - (h[-1][1] - h[-2][1]) * (q[0] - h[-2][0])) <= 0: h.pop()
            h.append(q)
        return h
    hull = np.array(half(pts)[:-1] + half(pts[::-1])[:-1])
    best = None
    for i in range(len(hull)):
        d = hull[(i + 1) % len(hull)] - hull[i]; l = norm(d)
        if l < 1e-6: continue
        u = d / l; v = np.array([-u[1], u[0]]); a = hull @ u; c = hull @ v
        area = (a.max() - a.min()) * (c.max() - c.min())
        if best is None or area < best[0]:
            ca, cc = (a.max() + a.min()) / 2, (c.max() + c.min()) / 2
            best = (area, u * ca + v * cc, math.atan2(u[1], u[0]), a.max() - a.min(), c.max() - c.min())
    if best is None: return None
    _, centre, yaw, length, width = best
    if width > length: yaw += math.pi / 2; length, width = width, length
    return centre, yaw, length, width


def load_elev(x, y):
    p = ELEV / f'h_{x}_{y}.bin'
    if not p.exists(): return None
    return np.frombuffer(p.read_bytes()[32:], '<i2').reshape(257, 257).astype(np.float32) / 4


def sample_elev(g, le, ln):
    fx = np.clip(le / 8, 0, 255.999); fy = np.clip(ln / 8, 0, 255.999); ix = fx.astype(int); iy = fy.astype(int); ax = fx - ix; ay = fy - iy
    return (g[iy, ix] * (1 - ax) + g[iy, ix + 1] * ax) * (1 - ay) + (g[iy + 1, ix] * (1 - ax) + g[iy + 1, ix + 1] * ax) * ay


def load_photo(x, y):
    from PIL import Image
    p = PHOTOS / f'f_{x}_{y}.png'
    if p.exists(): return np.asarray(Image.open(p).convert('RGB'))
    q = [[PHOTOS / f'f_{x}_{y}_q{qx}{qy}.png' for qx in range(2)] for qy in range(2)]
    if all(f.exists() for r in q for f in r):
        return np.vstack([np.hstack([np.asarray(Image.open(f).convert('RGB')) for f in r]) for r in q])
    return None


def airport_blocks():
    """Runway rectangles (+100 m) and OSM airport building polygons, game frame."""
    from build_thor_airports import parse
    rects = [(r['east'], r['north'], math.radians(r['heading']), r['length'] / 2 + 100, r['width'] / 2 + 100)
             for r in (json.load(open(ROOT / 'data/airports_v31.json')) + json.load(open(ROOT / 'data/airports_thor.json')))]
    polys = []
    for f in (DATA / 'osm_airports').glob('*.json'):
        for _, _, ring, _ in parse(json.loads(f.read_text()))[3]: polys.append(np.array(ring))
    return rects, polys


def in_rects(e, n, rects):
    for ce, cn, h, hl, hw in rects:
        de, dn = e - ce, n - cn
        if abs(de) > hl + hw or abs(dn) > hl + hw: continue
        if abs(de * math.sin(h) + dn * math.cos(h)) < hl and abs(de * math.cos(h) - dn * math.sin(h)) < hw: return True
    return False


def in_poly(e, n, poly):
    inside = False
    for i in range(len(poly)):
        (ax, ay), (bx, by) = poly[i], poly[i - 1]
        if (ay > n) != (by > n) and e < (bx - ax) * (n - ay) / (by - ay + 1e-12) + ax: inside = not inside
    return inside


# ---------------------------------------------------------------- lidar heights
# 1-2 m height grids from USGS 3DEP lidar (tools/build_thor_lidar.py); where one covers a
# footprint, its height is the 90th percentile of the returns inside it above the ground
# (building-class returns when the footprint has enough of them).
LIDAR = (DATA / 'lidar')
_lidar = []


def lidar_prepare():
    """Unpack each region's grids to .npy once, so the workers can memory-map them."""
    for f in LIDAR.glob('*.npz') if LIDAR.exists() else []:
        meta = f.with_suffix('.json')
        if meta.exists() and meta.stat().st_mtime >= f.stat().st_mtime: continue
        d = np.load(f)
        for k in ('top', 'bld', 'gnd'): np.save(f.with_name(f'{f.stem}_{k}.npy'), d[k])
        meta.write_text(json.dumps({'e0': float(d['e0']), 'n0': float(d['n0']), 'res': float(d['res'])}))


def lidar_grids():
    if not _lidar and LIDAR.exists():
        for meta in LIDAR.glob('*.json'):
            m = json.loads(meta.read_text())
            m.update({k: np.load(meta.with_name(f'{meta.stem}_{k}.npy'), mmap_mode='r') for k in ('top', 'bld', 'gnd')})
            _lidar.append(m)
        _lidar.sort(key=lambda m: m['res'])    # the finest grid first where they overlap
    return _lidar


def poly_mask(poly, ce, cn):
    """Cells (rows cn, columns ce) whose centre is inside the polygon (even-odd rule)."""
    m = np.zeros((len(cn), len(ce)), bool)
    for k in range(len(poly)):
        (ax, ay), (bx, by) = poly[k], poly[k - 1]
        rows = (ay > cn) != (by > cn)
        if rows.any(): m[rows] ^= ce[None, :] < ((bx - ax) * (cn[rows] - ay) / (by - ay) + ax)[:, None]
    return m


def lidar_window(pts):
    """(grid, i0, j0, inside mask) of the lidar grid holding the centroid of polygon pts (game
    frame; a footprint over a grid's edge is measured on the part inside), or None."""
    c = pts.mean(0)
    for g in lidar_grids():
        H, W = g['top'].shape; r = g['res']
        if not (0 <= (c[0] - g['e0']) / r < W and 0 <= (c[1] - g['n0']) / r < H): continue
        i0, j0 = max(int((pts[:, 0].min() - g['e0']) / r), 0), max(int((pts[:, 1].min() - g['n0']) / r), 0)
        i1, j1 = min(int((pts[:, 0].max() - g['e0']) / r) + 1, W), min(int((pts[:, 1].max() - g['n0']) / r) + 1, H)
        if (i1 - i0) * (j1 - j0) > 4e6 or i1 <= i0 or j1 <= j0: return None
        inside = poly_mask(pts, g['e0'] + (np.arange(i0, i1) + .5) * r, g['n0'] + (np.arange(j0, j1) + .5) * r)
        return g, i0, j0, inside
    return None


def lidar_height(pts):
    w = lidar_window(pts)
    if w is None: return None
    g, i0, j0, inside = w; h, wd = inside.shape
    top = np.asarray(g['top'][j0:j0 + h, i0:i0 + wd], np.float32); bld = np.asarray(g['bld'][j0:j0 + h, i0:i0 + wd], np.float32)
    gnd = np.asarray(g['gnd'][j0:j0 + h, i0:i0 + wd], np.float32)
    sel = inside & (top != 0)
    if sel.sum() < 4: return None
    b = inside & (bld != 0)
    v = (bld[b] - gnd[b]) / 10 if b.sum() >= .3 * sel.sum() else (top[sel] - gnd[sel]) / 10
    return float(np.percentile(v, 90))


PRISM_MIN_AREA = 400   # m2: smaller one-height footprints stay boxes


def lidar_shape(pts, rect_area):
    """Footprint pts (game frame) -> None (no lidar), ('box', height) or ('prism', [(polygon, top m)]):
    the footprint's real outline, split into height tiers where the lidar shows them (a tower on
    a podium, stepped wings). Every tier stands on the ground; the lower ones hide its foot."""
    from scipy import ndimage
    from shapely.geometry import Polygon, shape
    from shapely.geometry.polygon import orient
    import rasterio.features
    from rasterio.transform import Affine
    w = lidar_window(pts)
    if w is None: return None
    g, i0, j0, inside = w; h, wd = inside.shape
    sl = (slice(j0, j0 + h), slice(i0, i0 + wd))
    top = np.asarray(g['top'][sl], np.float32); bld = np.asarray(g['bld'][sl], np.float32); gnd = np.asarray(g['gnd'][sl], np.float32)
    hv = np.where(bld != 0, (bld - gnd) / 10, np.where(top != 0, (top - gnd) / 10, np.nan))
    if np.isfinite(hv[inside]).sum() < 6: return None
    if (~np.isfinite(hv)).any():
        idx = ndimage.distance_transform_edt(~np.isfinite(hv), return_distances=False, return_indices=True); hv = hv[idx[0], idx[1]]
    hv = np.maximum(ndimage.median_filter(hv, 3), 0)
    vals = hv[inside]
    if len(vals) < 6: return None
    # tiers: 2 m height bins covering enough of the roof (60 m2, 6 %), neighbours within 4 m merged
    cell = g['res'] ** 2
    bins = np.round(vals / 2) * 2; u, c = np.unique(bins, return_counts=True)
    clusters = []
    for v in u[c >= max(60 / cell, .06 * len(vals))]:
        if clusters and v - clusters[-1][-1] <= 4: clusters[-1].append(v)
        else: clusters.append([v])
    tiers = []
    for cl in clusters:
        sel = vals[(vals >= cl[0] - 1) & (vals < cl[-1] + 1)]
        tiers.append(float(np.percentile(sel, 85)) if len(sel) else float(cl[-1]))
    tiers = [t for t in tiers if t >= 2.5][-4:] or [max(float(np.percentile(vals, 90)), 3.0)]
    try:
        foot = Polygon(pts).buffer(0)
        if foot.geom_type != 'Polygon': foot = max(foot.geoms, key=lambda q: q.area)
    except Exception: return ('box', tiers[-1])
    # one height: a box when it nearly fills its rectangle, or is small (houses: the outline barely
    # shows from the air, and boxes are instanced; the Thor keeps its frame rate for the big ones)
    if len(tiers) == 1 and (foot.area >= .88 * rect_area or foot.area < PRISM_MIN_AREA): return ('box', tiers[0])
    parts = [(orient(foot.simplify(.4), 1.0), tiers[0])]
    r = g['res']; tr = Affine(r, 0, g['e0'] + i0 * r, 0, r, g['n0'] + j0 * r)
    for k in range(1, len(tiers)):
        m = ndimage.binary_opening(inside & (hv >= (tiers[k - 1] + tiers[k]) / 2))
        if m.sum() * cell < 40: continue
        for geo, v in rasterio.features.shapes(m.astype(np.uint8), mask=m, transform=tr):
            q = shape(geo).intersection(foot).simplify(.8, preserve_topology=True)
            for q in (q.geoms if hasattr(q, 'geoms') else [q]):
                if q.geom_type == 'Polygon' and q.area >= 40: parts.append((orient(q, 1.0), tiers[k]))
    if len(parts) == 1 and foot.area < PRISM_MIN_AREA: return ('box', max(t for _, t in parts))
    return ('prism', parts)


def prism_bytes(le, ln, z, roof, wall, parts, w0, s0):
    """One building of real outline: f32 e, n, z; u8 roof rgb, wall rgb, parts, 0; per part
    u16 top dm, rings, triangles, ring lengths; i16 x, y dm from the tile corner; u16 roof triangles."""
    import shapely
    from shapely.geometry.polygon import orient
    body = []
    for poly, top in parts:
        poly = shapely.set_precision(poly, .1)
        if poly.is_empty or poly.geom_type != 'Polygon': continue
        poly = orient(poly, 1.0)
        rings = [np.array(poly.exterior.coords)[:-1]] + [np.array(r.coords)[:-1] for r in poly.interiors]
        rings = [r for r in rings if len(r) >= 3]
        if not rings: continue
        verts = np.concatenate(rings); key = {(round(a, 1), round(b, 1)): i for i, (a, b) in enumerate(verts)}
        tris = []
        for t in shapely.constrained_delaunay_triangles(poly).geoms:
            try: tris.append([key[(round(a, 1), round(b, 1))] for a, b in np.array(t.exterior.coords)[:3]])
            except KeyError: pass
        if len(verts) > 4000 or not tris: continue
        q = np.round((verts - [w0, s0]) * 10)
        if np.abs(q).max() > 32000: continue
        body.append(struct.pack('<3H', int(min(top, 600) * 10), len(rings), len(tris)) + struct.pack(f'<{len(rings)}H', *[len(r) for r in rings])
                    + q.astype('<i2').tobytes() + np.array(tris, '<u2').tobytes())
    if not body: return None
    return struct.pack('<3f8B', le, ln, z, *[int(c) for c in roof], *[int(c) for c in wall], len(body), 0) + b''.join(body)


# Vegetation per area (US Southwest life zones by elevation, towns irrigated).
# kind: 0 broadleaf (round crown on a trunk), 1 conifer (cone), 2 palm, 3 shrub (dome, no trunk).
# Palette colours are before the game's lighting; the photo's own crown colour is
# blended in so local differences (dry vs irrigated, dark forest) survive.
PALETTE = {'spruce': (34, 50, 34), 'ponderosa': (48, 62, 36), 'juniper': (62, 70, 46), 'oak': (66, 78, 44),
           'shrub': (96, 98, 70), 'mesquite': (84, 96, 56), 'cottonwood': (64, 92, 36), 'shade': (56, 80, 36),
           'palm': (72, 90, 46), 'pine': (52, 68, 40)}


def vegetation(z, town, lush, roll, radius, photo, rng):
    n = len(z); kind = np.zeros(n, np.uint8); name = np.empty(n, object); h = np.zeros(n); r = radius.copy()
    u = rng.uniform(0, 1, n)
    for i in range(n):
        zi, t, w, q = z[i], town[i], lush[i], roll[i]
        if zi > 2650: k, nm, hh = 1, 'spruce', r[i] * (4.5 + 1.5 * u[i])
        elif zi > 2000: k, nm, hh = 1, 'ponderosa', r[i] * (3.2 + 1.4 * u[i])
        elif zi > 1450:
            if t and w: k, nm, hh = 0, 'shade', r[i] * (1.6 + .6 * u[i])
            elif w: k, nm, hh = 0, 'cottonwood', r[i] * (1.7 + .6 * u[i])
            elif q < .55: k, nm, hh = 0, 'juniper', r[i] * (1.2 + .6 * u[i]); r[i] *= .8
            elif q < .8: k, nm, hh = 1, 'juniper', r[i] * (1.8 + .8 * u[i]); r[i] *= .7     # pinyon
            else: k, nm, hh = 3, 'oak', r[i] * (.8 + .3 * u[i])                             # scrub oak / manzanita
        elif zi > 1150 and not t:                                                          # chaparral / Great Basin edge
            if w: k, nm, hh = 0, 'cottonwood', r[i] * (1.7 + .6 * u[i])
            elif q < .45: k, nm, hh = 0, 'juniper', r[i] * (1.2 + .6 * u[i]); r[i] *= .8
            elif q < .8: k, nm, hh = 3, 'oak', r[i] * (.8 + .3 * u[i])
            else: k, nm, hh = 0, 'mesquite', r[i] * (1.1 + .4 * u[i])
        elif t:
            if zi < 800 and q < .3: k, nm, hh = 2, 'palm', 7 + 9 * u[i]; r[i] = 2 + 1.2 * u[i]
            elif q < .45 and zi >= 800: k, nm, hh = 1, 'pine', r[i] * (2.6 + 1.0 * u[i])     # Aleppo / Afghan pine
            else: k, nm, hh = 0, 'shade', r[i] * (1.5 + .6 * u[i])
        elif w: k, nm, hh = 0, 'cottonwood', r[i] * (1.7 + .6 * u[i])
        elif q < .6: k, nm, hh = 3, 'shrub', r[i] * (.7 + .3 * u[i]); r[i] *= .6           # creosote, bursage
        else: k, nm, hh = 0, 'mesquite', r[i] * (1.1 + .4 * u[i])                           # mesquite, palo verde
        kind[i], name[i], h[i] = k, nm, hh
    pal = np.array([PALETTE[nm] for nm in name], np.float32).reshape(-1, 3)
    col = np.clip(pal * .6 + photo * .4, 0, 255)
    radius[:] = r
    return kind, col, h


def build(key, rects, polys, tall=None):
    x, y = key; dest = OUT / f'o_{x}_{y}.bin'
    if dest.exists() and not FORCE: return key, 'kept', 0, 0
    img = load_photo(x, y); g = load_elev(x, y)
    if img is None or g is None: return key, 'missing', 0, 0
    w0, s0 = x * SPAN, y * SPAN
    # photo pixel (row, col) -> metres in the tile: extent includes the 3DS apron
    px = (SPAN + 2 * STEP_OLD) / img.shape[1]
    def photo_rgb(le, ln, r=1.0):
        c = ((le + STEP_OLD) / px).astype(int); rr = ((SPAN + STEP_OLD - ln) / px).astype(int)
        c = np.clip(c, 0, img.shape[1] - 1); rr = np.clip(rr, 0, img.shape[0] - 1); return img[rr, c]
    # ---------------- buildings
    lon_w, lat_s = lonlat(w0, s0); lon_e, lat_n = lonlat(w0 + SPAN, s0 + SPAN)
    quads = {quadkey(la, lo) for la in (lat_s, lat_n) for lo in (lon_w, lon_e)}
    blds = []; prisms = []; footprint_mask = np.zeros((683, 683), bool)    # 3 m grid
    # In a city (Las Vegas, Phoenix, Tucson have 0.5 m photos): OSM tall buildings with their real heights
    tall = tall or {}
    spots = [local(lo, la) + (r,) for la, lo, r in LANDMARK_SPOTS]
    def tall_at(e, n):
        cx, cy = int(e // 256), int(n // 256)
        return any(in_poly(e, n, pts) for i in (-1, 0, 1) for j in (-1, 0, 1) for pts, h, c in tall.get((cx + i, cy + j), ()))
    for cell in [(cx, cy) for cx in range(int(w0 // 256) - 1, int((w0 + SPAN) // 256) + 1) for cy in range(int(s0 // 256) - 1, int((s0 + SPAN) // 256) + 1)] if tall else []:
        for pts, h, c in tall.get(cell, ()):
            if not (w0 <= c[0] < w0 + SPAN and s0 <= c[1] < s0 + SPAN): continue
            if any((c[0] - a) ** 2 + (c[1] - b) ** 2 < r * r for a, b, r in spots): continue
            r = min_rect(pts)
            if r is None: continue
            centre, yaw, length, width = r
            if length < 4 or length > 600: continue
            le, ln = centre[0] - w0, centre[1] - s0
            roof = np.array(photo_rgb(np.array([le]), np.array([ln]))[0], float)
            wall = np.array(FACADES[int(abs(c[0] * 7 + c[1] * 13)) % len(FACADES)], float)
            z = float(sample_elev(g, np.array([le]), np.array([ln]))[0])
            sh = lidar_shape(pts, length * width)
            if sh and sh[0] == 'prism':
                pb = prism_bytes(c[0] - w0, c[1] - s0, z, roof, wall, sh[1], w0, s0)
                if pb: prisms.append(pb); continue
                sh = ('box', max(t for _, t in sh[1]))
            if sh: h = max(sh[1], 3.0)
            blds.append((le, ln, z, yaw, length, width, min(h, 600), roof, wall))
    for q in quads:
        if not (CACHE / f'{q}.npz').exists(): continue    # footprints failed to download this run
        for ring in partition(q):
            cl, ca = ring[:, 0].mean(), ring[:, 1].mean()
            if not (lon_w <= cl < lon_e and lat_s <= ca < lat_n): continue
            pts = np.column_stack(local(ring[:, 0], ring[:, 1]))
            r = min_rect(pts)
            if r is None: continue
            centre, yaw, length, width = r
            if length < 3 or width < 2 or length > 400: continue
            if tall and tall_at(*centre): continue          # drawn above from OSM with its real height
            if in_rects(centre[0], centre[1], rects) or any(in_poly(centre[0], centre[1], p) for p in polys
                                                            if abs(p[0][0] - centre[0]) < 600 and abs(p[0][1] - centre[1]) < 600): continue
            area = length * width
            height = 4.5 if area < 150 else 6 if area < 600 else 8 if area < 3000 else 10 if area < 10000 else 13
            le, ln = centre[0] - w0, centre[1] - s0
            u = np.array([math.cos(yaw), math.sin(yaw)]); v = np.array([-u[1], u[0]])
            grid = np.array([[a, b] for a in np.linspace(-.35, .35, 4) for b in np.linspace(-.35, .35, 4)])
            sp = np.array([le, ln]) + grid[:, :1] * length * u + grid[:, 1:] * width * v
            roof = np.median(photo_rgb(sp[:, 0], sp[:, 1]), axis=0)
            wall = np.clip(roof * .45 + np.array([140, 132, 120]) * .55, 0, 255)
            z = float(sample_elev(g, np.array([le]), np.array([ln]))[0])
            sh = lidar_shape(pts, area); pb = None
            if sh and sh[0] == 'prism':
                top = max(t for _, t in sh[1])
                if top >= 20: wall = np.array(FACADES[int(abs(centre[0] * 7 + centre[1] * 13)) % len(FACADES)], float)
                cen = pts.mean(0); pb = prism_bytes(cen[0] - w0, cen[1] - s0, z, roof, wall, sh[1], w0, s0)
                if pb: prisms.append(pb)
                else: sh = ('box', top)
            if not pb:
                if sh: height = max(sh[1], 3.0)
                if height >= 20: wall = np.array(FACADES[int(abs(centre[0] * 7 + centre[1] * 13)) % len(FACADES)], float)
                blds.append((le, ln, z, yaw, length, width, height, roof, wall))
            gi = np.clip(((sp + 0) / CELL).astype(int), 0, 682); footprint_mask[gi[:, 1], gi[:, 0]] = True
    # ---------------- trees: 1 m analysis grid from the 0.5 m photo
    small = img.reshape(img.shape[0] // 2, 2, img.shape[1] // 2, 2, 3).mean((1, 3))
    R, G, B = small[..., 0], small[..., 1], small[..., 2]; L = (R + G + B) / 3
    # Green and darker than its surroundings; G above B rejects the bluish shadows of
    # desert towns that the plain 2G-R-B index took for crowns.
    tree = ((2 * G - R - B) > 8) & (G > B + 4) & (G >= R - 3) & (L < 110) & (L > 16)
    cells = int(SPAN // CELL); pxm = small.shape[0] / (SPAN + 2 * STEP_OLD)
    off = int(round(STEP_OLD * pxm)); n3 = int(round(CELL * pxm))
    crop = tree[off:off + cells * n3, off:off + cells * n3]
    dens = crop.reshape(cells, n3, cells, n3).mean((1, 3))[::-1]      # row 0 = south
    # mean colour of the vegetation pixels in each 3 m cell (not the one pixel at the centre)
    rgb = small[off:off + cells * n3, off:off + cells * n3] * crop[..., None]
    vsum = rgb.reshape(cells, n3, cells, n3, 3).sum((1, 3))[::-1]; vcnt = crop.reshape(cells, n3, cells, n3).sum((1, 3))[::-1]
    from numpy.lib.stride_tricks import sliding_window_view
    pad = np.pad(dens, 1); nb = sliding_window_view(pad, (3, 3)).max((2, 3))
    peaks = (dens >= .45) & (dens >= nb) & ~footprint_mask[:cells, :cells]
    ty, tx = np.nonzero(peaks)
    rng = np.random.default_rng((x + 100000) * 1000003 + (y + 100000))
    le = (tx + .5 + rng.uniform(-.3, .3, len(tx))) * CELL; ln = (ty + .5 + rng.uniform(-.3, .3, len(tx))) * CELL
    keep = np.array([not in_rects(w0 + a, s0 + b, rects) for a, b in zip(le, ln)], bool) if len(le) else np.zeros(0, bool)
    le, ln, tx, ty = le[keep], ln[keep], tx[keep], ty[keep]
    nsum = sliding_window_view(np.pad(dens, 1), (3, 3)).sum((2, 3))[ty, tx]
    radius = np.clip(1.2 + nsum * .45, 1.2, 4.5)
    z = sample_elev(g, le, ln)
    photo = vsum[ty, tx] / np.maximum(vcnt[ty, tx], 1)[:, None]
    photo[:, 2] = np.minimum(photo[:, 2], photo[:, 1] - 6)                # never bluer than green
    # Town: a building footprint within ~30 m (irrigated yards, street trees, palms).
    fm = footprint_mask[:cells, :cells].astype(np.int32)
    ii = np.pad(fm, ((11, 10), (11, 10))).cumsum(0).cumsum(1)
    near = ii[21:, 21:] - ii[:-21, 21:] - ii[21:, :-21] + ii[:-21, :-21]
    town = near[ty, tx] > 0 if len(tx) else np.zeros(0, bool)
    lush = (2 * photo[:, 1] - photo[:, 0] - photo[:, 2]) > 28             # irrigated or riparian green
    roll = rng.uniform(0, 1, len(le))
    kind, col, height = vegetation(z, town, lush, roll, radius, photo, rng)
    order = rng.permutation(len(le))[:TREE_CAP]
    # ---------------- write
    out = [b'CFOBJ002' if prisms else b'CFOBJ001', struct.pack('<2i2I', x, y, len(order), len(blds))]
    for i in order:
        out.append(struct.pack('<3f4B2H', le[i], ln[i], z[i], *[int(c) for c in col[i]], int(kind[i]),
                               int(radius[i] * 100), int(height[i] * 100)))
    for le_, ln_, z_, yaw, length, width, height, roof, wall in blds:
        out.append(struct.pack('<4f3H6B', le_, ln_, z_, yaw, int(length * 10), int(width * 10), int(height * 10),
                               *[int(c) for c in roof], *[int(c) for c in wall]))
    if prisms: out += [struct.pack('<I', len(prisms))] + prisms
    part = dest.with_suffix('.part'); part.write_bytes(b''.join(out)); part.replace(dest)
    return key, 'built', len(order), len(blds) + len(prisms)


# ---------------------------------------------------------------- cities (no 0.5 m photos there)
# Buildings only: Microsoft footprints, real heights from OpenStreetMap for the taller buildings
# (height >= 20 m or 6+ levels), roof colours from a palette, ground height left to the game
# (z = GROUND: the game puts the building on the terrain it draws).
CITIES = {  # name: (lat, lon, half size km)
    'new_york': (40.7400, -73.9700, 14), 'los_angeles': (34.0500, -118.2500, 14), 'chicago': (41.8800, -87.6400, 12),
    'san_francisco': (37.7800, -122.3600, 11), 'seattle': (47.6100, -122.3300, 9), 'washington': (38.9000, -77.0300, 10),
    'boston': (42.3550, -71.0600, 9), 'philadelphia': (39.9520, -75.1650, 9), 'atlanta': (33.7550, -84.3900, 10),
    'houston': (29.7600, -95.3700, 12), 'dallas': (32.7800, -96.8000, 11), 'denver': (39.7400, -104.9900, 10),
    'miami': (25.7750, -80.1950, 9), 'minneapolis': (44.9750, -93.2650, 9), 'san_diego': (32.7200, -117.1600, 9),
    'st_louis': (38.6270, -90.2000, 8), 'las_vegas': (36.1350, -115.1600, 10), 'phoenix': (33.4500, -112.0700, 12),
    'portland': (45.5200, -122.6750, 8), 'salt_lake_city': (40.7600, -111.8900, 8), 'detroit': (42.3310, -83.0460, 8),
    'new_orleans': (29.9510, -90.0710, 7), 'nashville': (36.1620, -86.7780, 7), 'charlotte': (35.2270, -80.8430, 7),
    'pittsburgh': (40.4410, -79.9950, 7), 'kansas_city': (39.0997, -94.5786, 7), 'austin': (30.2700, -97.7400, 8),
    'san_antonio': (29.4240, -98.4930, 7), 'orlando': (28.5400, -81.3790, 7), 'baltimore': (39.2900, -76.6120, 7),
    'duluth': (46.7700, -92.1200, 9), 'tucson': (32.2200, -110.9500, 11),
}
# Landmark models (source/thor_landmarks.c) replace the footprints under them: (lat, lon, radius m).
LANDMARK_SPOTS = [(40.748442, -73.985659, 70), (41.878735, -87.635962, 70), (38.889811, -77.008940, 130),
                  (38.889272, -77.050172, 45), (38.889475, -77.035242, 20), (36.095471, -115.175804, 130),
                  (36.147409, -115.155521, 45), (47.620506, -122.349303, 35), (40.689243, -74.044542, 60),
                  (38.624611, -90.184971, 120), (32.228857, -110.948779, 120), (32.107284, -111.007835, 50),
                  (46.776111, -92.124955, 15), (46.769412, -92.111727, 60), (46.767618, -92.107931, 170)]
OSM_HEIGHTS = (DATA / 'osm_heights')
# Public Overpass mirrors of the same OpenStreetMap data, tried in turn.
OVERPASS = ['https://overpass-api.de/api/interpreter', 'https://overpass.kumi.systems/api/interpreter',
            'https://maps.mail.ru/osm/tools/overpass/api/interpreter']
GROUND = -10000.0   # z: the game samples its own terrain
ROOFS = [(118, 118, 116), (96, 96, 98), (140, 138, 132), (158, 156, 148), (84, 82, 80), (126, 112, 100), (170, 170, 166), (108, 100, 92)]
FACADES = [(120, 130, 140), (150, 150, 146), (100, 108, 120), (168, 162, 150), (128, 118, 108), (86, 96, 108), (182, 178, 170)]


def city_keys(name):
    la, lo, h = CITIES[name]
    dla = h * 1000 / M; dlo = h * 1000 / (M * math.cos(math.radians(la)))
    e0, n0 = local(lo - dlo, la - dla); e1, n1 = local(lo + dlo, la + dla)
    return [(x, y) for x in range(math.floor(e0 / SPAN), math.floor(e1 / SPAN) + 1)
            for y in range(math.floor(n0 / SPAN), math.floor(n1 / SPAN) + 1)]


def parse_height(t):
    h = t.get('height', '')
    m = re.match(r'\s*([0-9]+(?:\.[0-9]+)?)\s*(m|ft|\'|feet)?\s*$', h)
    if m: return float(m.group(1)) * (.3048 if m.group(2) in ('ft', "'", 'feet') else 1)
    m = re.match(r'\s*([0-9]+)', t.get('building:levels', ''))
    if m: return int(m.group(1)) * 3.3 + 2
    return None


def osm_tall(name):
    """[(lon/lat ring (n,2), height m)] of the city's taller OSM buildings, cached as JSON."""
    path = OSM_HEIGHTS / f'{name}.json'; partial = OSM_HEIGHTS / f'{name}.partial.json'
    if not path.exists() and partial.exists() and os.environ.get('CF_HEIGHTS_RUN'):   # workers: this run's incomplete answer
        return [(np.array(f['pts']), f['h']) for f in json.loads(partial.read_text())]
    if not path.exists():
        la, lo, h = CITIES[name]; dla = h * 1000 / M; dlo = h * 1000 / (M * math.cos(math.radians(la)))
        tall = '["height"~"^([2-9][0-9]|[1-9][0-9][0-9]+)"]'; levels = '["building:levels"~"^([6-9]|[1-9][0-9]+)$"]'
        found = []; complete = True

        def fetch(s, w, n, e_, tag, tries):
            q = (f'[out:json][timeout:240];(way["building"]{tall}({s},{w},{n},{e_});way["building"]{levels}({s},{w},{n},{e_});'
                 f'relation["building"]{tall}({s},{w},{n},{e_});relation["building"]{levels}({s},{w},{n},{e_}););out geom;')
            for attempt in range(tries):
                try:
                    req = urllib.request.Request(OVERPASS[attempt % len(OVERPASS)], data=urllib.parse.urlencode({'data': q}).encode(),
                                                 headers={'User-Agent': '3DMicroFlight-scenery-tools/1.0'})
                    return json.loads(urllib.request.urlopen(req, timeout=300).read())['elements']
                except Exception as e:
                    print(f'  overpass {name} {tag} retry ({e!r})', flush=True); time.sleep(20 + 20 * attempt)
            return None

        for qy in range(2):
            for qx in range(2):
                s0, w0 = la - dla + qy * dla, lo - dlo + qx * dlo
                els = fetch(s0, w0, s0 + dla, w0 + dlo, f'{qx}{qy}', 6)
                if els is None:    # the same quarter keeps timing out: too big for one query, so ask in four parts
                    els = []
                    for sy in range(2):
                        for sx in range(2):
                            part = fetch(s0 + sy * dla / 2, w0 + sx * dlo / 2, s0 + (sy + 1) * dla / 2, w0 + (sx + 1) * dlo / 2, f'{qx}{qy}.{sx}{sy}', 4)
                            if part is None:   # every mirror failed: this part gets footprint-size heights this run
                                print(f'  overpass {name} {qx}{qy}.{sx}{sy} FAILED; estimated heights there, rerun later', flush=True); complete = False
                            else:
                                els += part
                for e in els:
                    hgt = parse_height(e.get('tags', {}))
                    if not hgt or hgt < 8: continue
                    pts = e.get('geometry') or [p for m in e.get('members', []) if m.get('role') == 'outer' for p in (m.get('geometry') or [])]
                    if len(pts) >= 3: found.append({'id': e['id'], 'h': round(hgt, 1), 'pts': [[p['lon'], p['lat']] for p in pts]})
                time.sleep(3)
        uniq = {f['id']: f for f in found}
        if not complete:   # kept for this run's workers only; the next run asks again
            OSM_HEIGHTS.mkdir(parents=True, exist_ok=True); partial.write_text(json.dumps(list(uniq.values())))
            return [(np.array(f['pts']), f['h']) for f in uniq.values()]
        OSM_HEIGHTS.mkdir(parents=True, exist_ok=True); path.write_text(json.dumps(list(uniq.values())))
    return [(np.array(f['pts']), f['h']) for f in json.loads(path.read_text())]


def tall_index(name):
    """Tall buildings in the game frame, bucketed by 256 m cell of their centroid."""
    idx = {}
    for ring, h in osm_tall(name):
        pts = np.column_stack(local(ring[:, 0], ring[:, 1])); c = pts.mean(0)
        idx.setdefault((int(c[0] // 256), int(c[1] // 256)), []).append((pts, h, c))
    return idx


def build_city(key, name, rects, polys, tall):
    x, y = key; dest = OUT / f'o_{x}_{y}.bin'
    if dest.exists() and not FORCE: return key, 'kept', 0, 0
    w0, s0 = x * SPAN, y * SPAN
    lon_w, lat_s = lonlat(w0, s0); lon_e, lat_n = lonlat(w0 + SPAN, s0 + SPAN)
    quads = {quadkey(la, lo) for la in (lat_s, lat_n) for lo in (lon_w, lon_e)}
    spots = [local(lo, la) + (r,) for la, lo, r in LANDMARK_SPOTS]
    spots = [(e, n, r) for e, n, r in spots if w0 - 200 < e < w0 + SPAN + 200 and s0 - 200 < n < s0 + SPAN + 200]
    def near_landmark(e, n): return any((e - a) ** 2 + (n - b) ** 2 < r * r for a, b, r in spots)
    def tall_at(e, n):
        cx, cy = int(e // 256), int(n // 256)
        for i in (-1, 0, 1):
            for j in (-1, 0, 1):
                for pts, h, c in tall.get((cx + i, cy + j), ()):
                    if in_poly(e, n, pts): return h
        return None
    blds = []; prisms = []
    def colours(height, seed):
        roof = ROOFS[seed % len(ROOFS)]
        return roof, FACADES[(seed // 7) % len(FACADES)] if height >= 20 else tuple(int(r * .45 + c * .55) for r, c in zip(roof, (140, 132, 120)))
    def add(centre, yaw, length, width, height, seed):
        le, ln = centre[0] - w0, centre[1] - s0
        roof, wall = colours(height, seed)
        blds.append((le, ln, GROUND, yaw, length, width, height, roof, wall))
    def measured(pts, centre, yaw, length, width, height, seed):
        """Lidar: the measured height, or the real outline in tiers; else the given height."""
        sh = lidar_shape(pts, length * width)
        if sh and sh[0] == 'prism':
            top = max(t for _, t in sh[1]); roof, wall = colours(top, seed); cen = pts.mean(0)
            pb = prism_bytes(cen[0] - w0, cen[1] - s0, GROUND, roof, wall, sh[1], w0, s0)
            if pb: prisms.append(pb); return
            sh = ('box', top)
        add(centre, yaw, length, width, min(max(sh[1], 3.0), 600) if sh else height, seed)
    # OSM tall buildings whose centroid is in this tile, as their own boxes
    for cell in [(cx, cy) for cx in range(int(w0 // 256) - 1, int((w0 + SPAN) // 256) + 1) for cy in range(int(s0 // 256) - 1, int((s0 + SPAN) // 256) + 1)]:
        for pts, h, c in tall.get(cell, ()):
            if not (w0 <= c[0] < w0 + SPAN and s0 <= c[1] < s0 + SPAN) or near_landmark(*c): continue
            r = min_rect(pts)
            if r is None: continue
            centre, yaw, length, width = r
            if length < 4 or length > 600: continue
            measured(pts, centre, yaw, length, width, min(h, 600), int(abs(c[0] * 7 + c[1] * 13)))
    for q in quads:
        if not (CACHE / f'{q}.npz').exists(): continue
        for ring in partition(q):
            cl, ca = ring[:, 0].mean(), ring[:, 1].mean()
            if not (lon_w <= cl < lon_e and lat_s <= ca < lat_n): continue
            pts = np.column_stack(local(ring[:, 0], ring[:, 1]))
            r = min_rect(pts)
            if r is None: continue
            centre, yaw, length, width = r
            if length < 3 or width < 2 or length > 400 or near_landmark(*centre): continue
            if tall_at(*centre) is not None: continue        # drawn from OSM with its real height
            if in_rects(centre[0], centre[1], rects) or any(in_poly(centre[0], centre[1], p) for p in polys
                                                            if abs(p[0][0] - centre[0]) < 600 and abs(p[0][1] - centre[1]) < 600): continue
            area = length * width
            height = 4.5 if area < 150 else 6 if area < 600 else 8 if area < 3000 else 10 if area < 10000 else 13
            measured(pts, centre, yaw, length, width, height, int(abs(centre[0] * 3 + centre[1] * 5)))
    out = [b'CFOBJ002' if prisms else b'CFOBJ001', struct.pack('<2i2I', x, y, 0, len(blds))]
    for le_, ln_, z_, yaw, length, width, height, roof, wall in blds:
        out.append(struct.pack('<4f3H6B', le_, ln_, z_, yaw, int(length * 10), int(width * 10), int(height * 10),
                               *[int(c) for c in roof], *[int(c) for c in wall]))
    if prisms: out += [struct.pack('<I', len(prisms))] + prisms
    part = dest.with_suffix('.part'); part.write_bytes(b''.join(out)); part.replace(dest)
    return key, 'built', 0, len(blds) + len(prisms)


def work_city(item):
    key, name = item
    if 'b' not in _ctx: _ctx['b'] = airport_blocks()
    if _ctx.get('city') != name: _ctx['city'] = name; _ctx['tall'] = tall_index(name)
    return build_city(key, name, *_ctx['b'], _ctx['tall'])


_ctx = {}
def work(key):
    if 'b' not in _ctx:
        _ctx['b'] = airport_blocks()
        # photo tiles inside a city whose OSM heights are cached use them (no network in the workers)
        _ctx['city_of'] = {k: n for n in CITIES if (OSM_HEIGHTS / f'{n}.json').exists() for k in city_keys(n)}
    name = _ctx['city_of'].get(key)
    if name and _ctx.get('photo_city') != name: _ctx['photo_city'] = name; _ctx['photo_tall'] = tall_index(name)
    return build(key, *_ctx['b'], _ctx['photo_tall'] if name else None)


def main():
    from build_thor_fine_tiles import fine_keys
    ap = argparse.ArgumentParser(); ap.add_argument('--workers', type=int, default=4); ap.add_argument('--limit', type=int, default=0)
    ap.add_argument('--keys', help='x,y;x,y ... (testing)')
    ap.add_argument('--force', action='store_true', help='rebuild tiles that already exist')
    ap.add_argument('--cities', help='"all" or name,name: city buildings (see CITIES) instead of the photo tiles'); a = ap.parse_args()
    if a.force: os.environ['CF_OBJECTS_FORCE'] = '1'; globals()['FORCE'] = True
    OUT.mkdir(parents=True, exist_ok=True); lidar_prepare()
    # Every tile with a 0.5 m photo (the corridor plus the Thor's extra rings).
    stream = (DATA / 'stream_thor')
    keys = [tuple(map(int, k.split(','))) for k in a.keys.split(';')] if a.keys else sorted(tuple(map(int, f.stem[2:].split('_'))) for f in stream.glob('f_*.cft'))
    items = None
    if a.cities:
        photo = set(keys) if not a.keys else set()   # tiles with 0.5 m photos keep their photo build
        names = list(CITIES) if a.cities == 'all' else a.cities.split(',')
        for f in OSM_HEIGHTS.glob('*.partial.json'): f.unlink()
        os.environ['CF_HEIGHTS_RUN'] = '1'
        items, seen = [], set()
        for name in names:
            osm_tall(name); print(f'OSM HEIGHTS {name}', flush=True)
            for k in city_keys(name):
                if k not in photo and k not in seen: seen.add(k); items.append((k, name))
        keys = [k for k, _ in items]
    if a.limit: keys = keys[:a.limit]
    # Fetch every footprint partition once, before the workers start.
    quads = set()
    for x, y in keys:
        for e, n in ((x * SPAN, y * SPAN), ((x + 1) * SPAN, (y + 1) * SPAN), (x * SPAN, (y + 1) * SPAN), ((x + 1) * SPAN, y * SPAN)):
            lo, la = lonlat(e, n); quads.add(quadkey(la, lo))
    for i, q in enumerate(sorted(quads)):
        try: partition(q); print(f'FOOTPRINTS {i + 1}/{len(quads)} {q}', flush=True)
        except Exception as e: print(f'FOOTPRINTS {i + 1}/{len(quads)} {q} FAILED ({e!r}); no buildings there this run', flush=True)
    done = 0; trees = blds = 0; t0 = time.time()
    with concurrent.futures.ProcessPoolExecutor(a.workers) as pool:
        for key, status, nt, nb in (pool.map(work_city, items, chunksize=4) if items is not None else pool.map(work, keys, chunksize=4)):
            done += 1; trees += nt; blds += nb
            if done % 25 == 0 or done == len(keys): print(f'OBJECTS {done}/{len(keys)} trees {trees} buildings {blds} {time.time() - t0:.0f} s', flush=True)
    present = sorted(tuple(map(int, f.stem[2:].split('_'))) for f in OUT.glob('o_*_*.bin'))
    (OUT / 'o_index.bin').write_bytes(b'CFOIDX01' + struct.pack('<I', len(present)) + b''.join(struct.pack('<2i', *k) for k in present))
    print('DONE', len(present), 'tiles')


if __name__ == '__main__':
    main()
