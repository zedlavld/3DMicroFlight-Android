"""3DS city buildings (prototype): the Thor port's building tiles, thinned for the 3DS.

Reads the Thor object tiles (o_x_y.bin, 2048 m tiles, from the CirrusFlight Thor branch's
tools/build_thor_objects.py: Microsoft US Building Footprints and OpenStreetMap, ODbL 1.0;
USGS lidar heights, public domain) and writes one small file per tile for the 3DS:

  Layout (v1.1p7): <out>/<x//16>_<y//16>/b_x_y.bin, plus <out>/index.bin:
    'CFBIDX01', u32 count, then i32 x, y per tile, sorted by x then y (the game opens only
    listed tiles; a folder per 16 x 16 tiles keeps each lookup short on the 3DS).

  b_x_y.bin  'CFB3D001', i32 x, i32 y, u32 buildings, u32 vertices
    per building: i16 cx, cy (dm from the tile's south-west corner; the game samples the
                  ground there), u16 vertex count
    per vertex:   i16 x, y (dm, tile-local), i16 h (dm above the sampled ground; walls
                  start 3 m below it so slopes don't show a gap), u8 r, g, b (lighting
                  baked from a fixed sun), u8 0                                (10 B)
  Vertices are plain triangle lists (three per triangle), walls then roof.

Only buildings at least --min-height tall are kept (20 m: the skyline, not the houses), and
each tile keeps the most prominent of them (height x sqrt(footprint area)) until the triangle
cap is reached. Within a tile, buildings of FAR_MIN (30 m) and taller come first, so the game
can draw just that group for tiles more than 2 km away. Every wall and roof is wound anticlockwise seen from outside, so the game can
cull back faces.

    python -P tools/build_3ds_buildings.py [--src $CF_DATA/objects_thor]
        [--out $CF_DATA/buildings3ds] [--area all|las_vegas,tucson,duluth]
        [--box X0 Y0 X1 Y1] [--cap 2000]
"""
from pathlib import Path
import argparse, math, struct, sys
import os
DATA = Path(os.environ.get('CF_DATA', 'CirrusFlightData'))  # local data root (photos, caches, builds)

SPAN = 2048.0
SUN = (-0.45, -0.55, 0.70)          # light from the south-west, fairly high
BELOW = -30                          # wall bottom, dm below the sampled ground

def shade(rgb, nx, ny, nz):
    l = math.sqrt(sum(c * c for c in SUN)); d = (nx * SUN[0] + ny * SUN[1] + nz * SUN[2]) / l
    k = 0.58 + 0.42 * max(0.0, d)
    return tuple(min(255, int(c * k)) for c in rgb)

def wall_tris(ax, ay, bx, by, top, rgb):
    """One wall quad (dm), outward normal from the edge direction (outer ring anticlockwise)."""
    dx, dy = bx - ax, by - ay; l = math.hypot(dx, dy)
    if l < 0.5:
        return []
    c = shade(rgb, dy / l, -dx / l, 0.0)
    a0, b0, b1, a1 = (ax, ay, BELOW), (bx, by, BELOW), (bx, by, top), (ax, ay, top)
    return [(a0, c), (b0, c), (b1, c), (a0, c), (b1, c), (a1, c)]

def box_building(e, n, yaw, length, width, height, roof, wall):
    """Oriented box from the Thor CFOBJ001 record; returns (cx, cy, verts, area, height)."""
    ca, sa = math.cos(yaw), math.sin(yaw); hl, hw = length / 2, width / 2
    corners = [(e + ca * u - sa * v, n + sa * u + ca * v) for u, v in ((-hl, -hw), (hl, -hw), (hl, hw), (-hl, hw))]
    pts = [(round(x * 10), round(y * 10)) for x, y in corners]; top = round(height * 10)
    verts = []
    for i in range(4):
        verts += wall_tris(*pts[i], *pts[(i + 1) % 4], top, wall)
    rc = shade(roof, 0, 0, 1)
    for t in ((0, 1, 2), (0, 2, 3)):
        verts += [((pts[k][0], pts[k][1], top), rc) for k in t]
    return round(e * 10), round(n * 10), verts, length * width, height

def hull(points):
    pts = sorted(set(points))
    if len(pts) < 3:
        return pts
    def cross(o, a, b): return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0])
    lo, hi = [], []
    for q in pts:
        while len(lo) >= 2 and cross(lo[-2], lo[-1], q) <= 0: lo.pop()
        lo.append(q)
    for q in reversed(pts):
        while len(hi) >= 2 and cross(hi[-2], hi[-1], q) <= 0: hi.pop()
        hi.append(q)
    return lo[:-1] + hi[:-1]

def min_rect(points):
    """Minimum-area rectangle around points (dm), corners anticlockwise."""
    h = hull(points); best = None
    for i in range(len(h)):
        ax, ay = h[i]; bx, by = h[(i + 1) % len(h)]; l = math.hypot(bx - ax, by - ay)
        if l < 1e-6:
            continue
        ux, uy = (bx - ax) / l, (by - ay) / l
        us = [x * ux + y * uy for x, y in h]; vs = [-x * uy + y * ux for x, y in h]
        area = (max(us) - min(us)) * (max(vs) - min(vs))
        if best is None or area < best[0]:
            best = (area, ux, uy, min(us), max(us), min(vs), max(vs))
    if best is None:
        return None
    _, ux, uy, u0, u1, v0, v1 = best
    return [(round(u * ux - v * uy), round(u * uy + v * ux)) for u, v in ((u0, v0), (u1, v0), (u1, v1), (u0, v1))]

def box_tier(rect, top, roof, wall):
    verts = []
    for i in range(4):
        verts += wall_tris(*rect[i], *rect[(i + 1) % 4], top, wall)
    rc = shade(roof, 0, 0, 1)
    for t in ((0, 1, 2), (0, 2, 3)):
        verts += [((rect[k][0], rect[k][1], top), rc) for k in t]
    return verts

# Tile boxes (x0, y0, x1, y1) of the cities the Thor port has buildings for (its CITIES table),
# with each city's height cut-off in metres: smaller skylines keep their mid-rise blocks.
AREAS = {'las_vegas': ((-152, 65, -146, 75), 20.0), 'tucson': ((32, -149, 42, -138), 12.0),
         'duluth': ((871, 642, 881, 651), 12.0)}

# The other cities of the Thor CITIES table (name: lat, lon, half size km). They have no lidar:
# heights come from OpenStreetMap tags, and untagged footprints get at most 13 m from their area,
# so a 20 m cut-off keeps only measured or tagged towers.
METROS = {
    'new_york': (40.7400, -73.9700, 14), 'los_angeles': (34.0500, -118.2500, 14), 'chicago': (41.8800, -87.6400, 12),
    'san_francisco': (37.7800, -122.3600, 11), 'seattle': (47.6100, -122.3300, 9), 'washington': (38.9000, -77.0300, 10),
    'boston': (42.3550, -71.0600, 9), 'philadelphia': (39.9520, -75.1650, 9), 'atlanta': (33.7550, -84.3900, 10),
    'houston': (29.7600, -95.3700, 12), 'dallas': (32.7800, -96.8000, 11), 'denver': (39.7400, -104.9900, 10),
    'miami': (25.7750, -80.1950, 9), 'minneapolis': (44.9750, -93.2650, 9), 'san_diego': (32.7200, -117.1600, 9),
    'st_louis': (38.6270, -90.2000, 8), 'phoenix': (33.4500, -112.0700, 12),
    'portland': (45.5200, -122.6750, 8), 'salt_lake_city': (40.7600, -111.8900, 8), 'detroit': (42.3310, -83.0460, 8),
    'new_orleans': (29.9510, -90.0710, 7), 'nashville': (36.1620, -86.7780, 7), 'charlotte': (35.2270, -80.8430, 7),
    'pittsburgh': (40.4410, -79.9950, 7), 'kansas_city': (39.0997, -94.5786, 7), 'austin': (30.2700, -97.7400, 8),
    'san_antonio': (29.4240, -98.4930, 7), 'orlando': (28.5400, -81.3790, 7), 'baltimore': (39.2900, -76.6120, 7),
}
LAT0, LON0 = 34.848598480225, -111.78800201416
_M = 6371000 * math.pi / 180; _MX = _M * math.cos(math.radians(LAT0))
for _name, (_la, _lo, _h) in METROS.items():
    _dla = _h * 1000 / _M; _dlo = _h * 1000 / (_M * math.cos(math.radians(_la)))
    _e0, _n0 = (_lo - _dlo - LON0) * _MX, (_la - _dla - LAT0) * _M; _e1, _n1 = (_lo + _dlo - LON0) * _MX, (_la + _dla - LAT0) * _M
    AREAS[_name] = ((math.floor(_e0 / SPAN), math.floor(_n0 / SPAN), math.floor(_e1 / SPAN), math.floor(_n1 / SPAN)), 20.0)

FAR_MIN = 30.0   # metres; must match BLD_FAR_MIN_DM in source/aircraft_render.c

# Triangle cap per tile where the default (--cap) would put too many in view: Manhattan and
# Brooklyn fill tile after tile with towers.
CAPS = {'new_york': 1000}

# Landmark models of source/landmarks.c drawn over places the Thor tiles still have buildings:
# (lat, lon, radius m). Buildings with their centre inside are left out (the Thor port removes
# its own landmarks' footprints already).
LANDMARK_SPOTS = [(38.871019, -77.055947, 260), (38.897642, -77.036540, 45), (38.881369, -77.036571, 50),
                  (37.802373, -122.405834, 25), (34.118213, -118.300372, 55), (37.826629, -122.422931, 60),
                  (28.585747, -80.650913, 150), (29.749856, -95.080712, 45)]
def _spots():
    out = []
    for la, lo, r in LANDMARK_SPOTS:
        out.append(((lo - LON0) * _MX, (la - LAT0) * _M, r))
    return out
def under_landmark(e, n):
    return any((e - a) ** 2 + (n - b) ** 2 < r * r for a, b, r in _spots())

SIMPLE = 8   # outer rings with more corners become their minimum-area rectangle

def read_tile(path):
    b = path.read_bytes()
    magic = b[:8]
    if magic not in (b'CFOBJ001', b'CFOBJ002'):
        return []
    x, y, nt, nb = struct.unpack_from('<iiII', b, 8); q = 24 + nt * 20
    out = []
    for i in range(nb):
        e, n, z, yaw = struct.unpack_from('<4f', b, q); L, W, H = struct.unpack_from('<3H', b, q + 16)
        roof, wall = tuple(b[q + 22:q + 25]), tuple(b[q + 25:q + 28]); q += 28
        out.append(box_building(e, n, yaw, L / 10, W / 10, H / 10, roof, wall))
    if magic == b'CFOBJ002' and q + 4 <= len(b):
        count, = struct.unpack_from('<I', b, q); q += 4
        for _ in range(count):
            e, n, z = struct.unpack_from('<3f', b, q); roof, wall = tuple(b[q + 12:q + 15]), tuple(b[q + 15:q + 18])
            parts = b[q + 18]; q += 20
            verts, area, tallest = [], 0.0, 0.0
            for _ in range(parts):
                top_dm, rings, tris = struct.unpack_from('<3H', b, q); q += 6
                lens = struct.unpack_from(f'<{rings}H', b, q); q += rings * 2; total = sum(lens)
                pts = [struct.unpack_from('<2h', b, q + k * 4) for k in range(total)]; q += total * 4
                idx = struct.unpack_from(f'<{tris * 3}H', b, q); q += tris * 6
                top = top_dm; tallest = max(tallest, top / 10)
                if lens and lens[0] > SIMPLE:
                    ring = pts[:lens[0]]
                    area = max(area, abs(sum(ring[k][0] * ring[(k + 1) % len(ring)][1] - ring[(k + 1) % len(ring)][0] * ring[k][1] for k in range(len(ring)))) / 200.0)
                    rect = min_rect(ring)
                    if rect:
                        verts += box_tier(rect, top, roof, wall)
                    continue
                base = 0
                for r, ln in enumerate(lens):
                    ring = pts[base:base + ln]
                    signed = sum(ring[k][0] * ring[(k + 1) % ln][1] - ring[(k + 1) % ln][0] * ring[k][1] for k in range(ln))
                    if (r == 0) != (signed > 0):   # outer ring anticlockwise, holes clockwise: walls face out
                        ring = ring[::-1]
                    for k in range(ln):
                        verts += wall_tris(*ring[k], *ring[(k + 1) % ln], top, wall)
                    if r == 0 and ln >= 3:   # footprint area of the outer ring (m^2)
                        area = max(area, abs(sum(ring[k][0] * ring[(k + 1) % ln][1] - ring[(k + 1) % ln][0] * ring[k][1] for k in range(ln))) / 200.0)
                    base += ln
                rc = shade(roof, 0, 0, 1)
                for t in range(0, len(idx) - 2, 3):   # roof triangles anticlockwise from above
                    a, bq, c = idx[t:t + 3]
                    if a >= total or bq >= total or c >= total:
                        continue
                    pa, pb, pc = pts[a], pts[bq], pts[c]
                    if (pb[0] - pa[0]) * (pc[1] - pa[1]) - (pb[1] - pa[1]) * (pc[0] - pa[0]) < 0:
                        pb, pc = pc, pb
                    verts += [((q[0], q[1], top), rc) for q in (pa, pb, pc)]
            out.append((round(e * 10), round(n * 10), verts, area, tallest))
    return out

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--src', default=str(DATA / 'objects_thor'))
    ap.add_argument('--out', default=str(DATA / 'buildings3ds'))
    ap.add_argument('--area', default='all', help='"all" or comma-separated names from AREAS')
    ap.add_argument('--box', type=int, nargs=4, help='tile x0 y0 x1 y1 (instead of --area)')
    ap.add_argument('--cap', type=int, default=2000, help='triangles per tile (v1.1p1 used 3000)')
    ap.add_argument('--min-height', type=float, help='metres; lower buildings are left out (default: per area, 20 with --box)')
    a = ap.parse_args()
    src, out = Path(a.src), Path(a.out); out.mkdir(parents=True, exist_ok=True)
    boxes = [(a.box, 20.0)] if a.box else [AREAS[k] for k in (AREAS if a.area == 'all' else a.area.split(','))]
    names = [None] if a.box else list(AREAS if a.area == 'all' else a.area.split(','))
    cells = {}
    for name, ((x0, y0, x1, y1), mh) in zip(names, boxes):
        for x in range(x0, x1 + 1):
            for y in range(y0, y1 + 1):
                cells.setdefault((x, y), (a.min_height or mh, CAPS.get(name, a.cap)))
    tiles = kept = tris_all = 0; written = []
    for (x, y), (min_h, cap) in cells.items():
        if True:
            p = src / f'o_{x}_{y}.bin'
            if not p.exists():
                continue
            blds = [bd for bd in read_tile(p) if bd[2] and bd[4] >= min_h and not under_landmark(x * SPAN + bd[0] / 10, y * SPAN + bd[1] / 10)]
            blds.sort(key=lambda bd: -bd[4] * math.sqrt(max(bd[3], 1.0)))
            chosen, tris = [], 0
            for bd in blds:
                t = len(bd[2]) // 3
                if tris + t > cap:
                    continue          # a smaller building later may still fit
                chosen.append(bd); tris += t
            if not chosen:
                continue
            # tall buildings (FAR_MIN and up) first: the game draws only that group for far tiles
            chosen.sort(key=lambda bd: (bd[4] < FAR_MIN, -bd[4] * math.sqrt(max(bd[3], 1.0))))
            body = bytearray()
            for cx, cy, verts, _, _ in chosen:
                body += struct.pack('<hhH', cx, cy, len(verts))
                for (vx, vy, vh), (r, g, bb) in verts:
                    body += struct.pack('<hhhBBBB', vx, vy, vh, r, g, bb, 0)
            nv = sum(len(bd[2]) for bd in chosen)
            sub = out / f'{x // 16}_{y // 16}'; sub.mkdir(exist_ok=True); written.append((x, y))
            (sub / f'b_{x}_{y}.bin').write_bytes(b'CFB3D001' + struct.pack('<iiII', x, y, len(chosen), nv) + body)
            tiles += 1; kept += len(chosen); tris_all += tris
            print(f'b_{x}_{y}: {len(chosen)}/{len(blds)} buildings, {tris} triangles, {len(body) // 1024} KB', flush=True)
    written.sort()
    (out / 'index.bin').write_bytes(b'CFBIDX01' + struct.pack('<I', len(written)) + b''.join(struct.pack('<ii', x, y) for x, y in written))
    print(f'{tiles} tiles, {kept} buildings, {tris_all} triangles -> {out}')

if __name__ == '__main__':
    main()
