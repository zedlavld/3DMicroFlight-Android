"""3DMicroFlight Thor (Android): airport detail from OpenStreetMap.

For every airport in data/airports_v31.json this asks the Overpass API for the
aerodrome's own area (aeroway=aerodrome) and keeps:
  - taxiway / taxilane centrelines (+ width tag)       -> yellow centrelines, blue edge lights
  - aeroway=holding_position nodes                      -> hold-short markings across the taxiway
  - windsocks (aeroway or man_made=windsock)            -> 3D windsocks
  - buildings inside the aerodrome (+ hangar/terminal)  -> extruded footprints, triangulated roofs
Coordinates go to the game's Sedona-centred east/north frame (same equirectangular
origin as the photo and elevation tools).

Data (c) OpenStreetMap contributors, ODbL 1.0 (https://www.openstreetmap.org/copyright).
X-Plane material is not used anywhere (user rule).

Output build/android/data_thor/thor_airports.bin, embedded by tools/build_android.py:
  'CFAPT001', u32 airports, then per airport:
    char id[8], u32 lines, holds, socks, buildings
    lines:     u16 points, f32 width, points * (f32 e, f32 n)
    holds:     f32 e, n, dir_e, dir_n, width
    socks:     f32 e, n
    buildings: f32 height, u8 kind (0 other, 1 hangar, 2 terminal), u16 points,
               points * (f32 e, f32 n), u16 triangles, triangles * 3 u16
Raw answers are cached in $CF_DATA/osm_airports/<ID>.json.

    python -P outputs/CanyonFlight/tools/build_thor_airports.py [--refresh]
"""
from pathlib import Path
import argparse, json, math, os, struct, time, urllib.parse, urllib.request
DATA = Path(os.environ.get('CF_DATA', 'CirrusFlightData'))  # local data root (photos, caches, builds)

ROOT = Path(__file__).resolve().parent.parent
CACHE = Path(os.environ.get('CF_OSM_CACHE', str(DATA / 'osm_airports')))
OUT = ROOT / 'build/android/data_thor/thor_airports.bin'
LAT0 = 34.848598480225; LON0 = -111.78800201416
M = 6371000 * math.pi / 180; MX = M * math.cos(math.radians(LAT0))
OVERPASS = 'https://overpass-api.de/api/interpreter'
QUERY = """[out:json][timeout:120];
(way["aeroway"="aerodrome"](around:2500,{lat},{lon});relation["aeroway"="aerodrome"](around:2500,{lat},{lon}););
map_to_area->.a;
(
 way["aeroway"~"^(taxiway|taxilane)$"](area.a);
 node["aeroway"="holding_position"](area.a);
 node["aeroway"="windsock"](area.a);node["man_made"="windsock"](area.a);
 way["building"](area.a);
 way["aeroway"~"^(hangar|terminal)$"](area.a);
);
out geom tags;"""


def local(lat, lon): return (lon - LON0) * MX, (lat - LAT0) * M


def fetch(ident, lat, lon, refresh):
    path = CACHE / f'{ident}.json'
    if path.exists() and not refresh:
        return json.loads(path.read_text())
    body = urllib.parse.urlencode({'data': QUERY.format(lat=lat, lon=lon)}).encode()
    req = urllib.request.Request(OVERPASS, data=body, headers={'User-Agent': '3DMicroFlight-scenery-tools/1.0'})
    for attempt in range(5):
        try:
            data = json.load(urllib.request.urlopen(req, timeout=180))
            break
        except Exception as e:
            if attempt == 4: raise
            print(f'  {ident}: {e}; retrying', flush=True); time.sleep(20 * (attempt + 1))
    CACHE.mkdir(parents=True, exist_ok=True); path.write_text(json.dumps(data))
    time.sleep(3)   # be gentle with the public server
    return data


def area2(p):
    return sum(p[i][0] * p[(i + 1) % len(p)][1] - p[(i + 1) % len(p)][0] * p[i][1] for i in range(len(p)))


def triangulate(poly):
    """Ear clipping on a simple CCW polygon; returns index triples."""
    idx = list(range(len(poly))); tris = []
    def inside(p, a, b, c):
        def s(p1, p2, p3): return (p1[0] - p3[0]) * (p2[1] - p3[1]) - (p2[0] - p3[0]) * (p1[1] - p3[1])
        d1, d2, d3 = s(p, a, b), s(p, b, c), s(p, c, a)
        return not ((d1 < 0 or d2 < 0 or d3 < 0) and (d1 > 0 or d2 > 0 or d3 > 0))
    guard = 0
    while len(idx) > 3 and guard < 10000:
        guard += 1
        for k in range(len(idx)):
            i0, i1, i2 = idx[k - 1], idx[k], idx[(k + 1) % len(idx)]
            a, b, c = poly[i0], poly[i1], poly[i2]
            if (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]) <= 0: continue
            if any(inside(poly[j], a, b, c) for j in idx if j not in (i0, i1, i2)): continue
            tris.append((i0, i1, i2)); idx.pop(k); break
        else:
            break   # degenerate: give up on the rest
    if len(idx) == 3: tris.append(tuple(idx))
    return tris


def height_of(tags):
    for key in ('height', 'building:height'):
        try: return max(2.5, min(60, float(str(tags[key]).split()[0].replace('m', ''))))
        except (KeyError, ValueError, IndexError): pass
    try: return max(2.5, min(60, float(tags['building:levels']) * 3.4))
    except (KeyError, ValueError): pass
    kind = tags.get('building', tags.get('aeroway', ''))
    return {'hangar': 7.5, 'terminal': 10, 'control_tower': 20, 'tower': 20}.get(kind, 4.5)


def kind_of(tags):
    k = tags.get('building', '') + ' ' + tags.get('aeroway', '')
    return 1 if 'hangar' in k else 2 if 'terminal' in k else 0


def parse(data):
    lines, holds, socks, buildings, way_dirs = [], [], [], [], {}
    for el in data.get('elements', []):
        tags = el.get('tags', {})
        if el['type'] == 'way' and 'geometry' in el:
            pts = [local(g['lat'], g['lon']) for g in el['geometry']]
            if tags.get('aeroway') in ('taxiway', 'taxilane') and len(pts) >= 2:
                try: width = float(str(tags.get('width', '')).split()[0])
                except (ValueError, IndexError): width = 0
                lines.append((pts, width or (12 if tags['aeroway'] == 'taxilane' else 15)))
                for n, g in zip(el.get('nodes', []), range(len(pts))):
                    j = min(g + 1, len(pts) - 1); i = j - 1
                    way_dirs[n] = (pts[j][0] - pts[i][0], pts[j][1] - pts[i][1], lines[-1][1])
            elif ('building' in tags or tags.get('aeroway') in ('hangar', 'terminal')) and len(pts) >= 4:
                ring = pts[:-1] if pts[0] == pts[-1] else pts
                if len(ring) < 3 or len(ring) > 400: continue
                a = area2(ring) / 2
                if abs(a) < 30: continue            # sheds and kiosks
                if a < 0: ring = ring[::-1]
                tris = triangulate(ring)
                if tris: buildings.append((height_of(tags), kind_of(tags), ring, tris))
    for el in data.get('elements', []):
        tags = el.get('tags', {})
        if el['type'] != 'node': continue
        e, n = local(el['lat'], el['lon'])
        if tags.get('aeroway') == 'holding_position':
            # Direction from the nearest taxiway segment (Overpass geometry
            # output carries no node ids); skip holds more than 4 m off a line.
            best = None
            for pts, w in lines:
                for (ae, an), (be, bn) in zip(pts, pts[1:]):
                    de, dn = be - ae, bn - an; l2 = de * de + dn * dn
                    if l2 < 1e-6: continue
                    t = max(0, min(1, ((e - ae) * de + (n - an) * dn) / l2))
                    d = math.hypot(ae + de * t - e, an + dn * t - n)
                    if best is None or d < best[0]: best = (d, de, dn, w)
            if best and best[0] < 4:
                l = math.hypot(best[1], best[2]); holds.append((e, n, best[1] / l, best[2] / l, best[3]))
        elif tags.get('aeroway') == 'windsock' or tags.get('man_made') == 'windsock':
            socks.append((e, n))
    return lines, holds, socks, buildings


def main():
    ap = argparse.ArgumentParser(); ap.add_argument('--refresh', action='store_true'); a = ap.parse_args()
    records = (json.load(open(ROOT / 'data/airports_v31.json')) + json.load(open(ROOT / 'data/airports_thor.json')))
    airports = {}
    for r in records:
        if r['id'] not in airports or r.get('primary'): airports[r['id']] = r
    out = [b'CFAPT001', struct.pack('<I', len(airports))]; totals = [0, 0, 0, 0]
    for ident, r in sorted(airports.items()):
        lon, lat = LON0 + r['east'] / MX, LAT0 + r['north'] / M
        lines, holds, socks, buildings = parse(fetch(ident, lat, lon, a.refresh))
        print(f'{ident}: {len(lines)} taxiways, {len(holds)} holds, {len(socks)} windsocks, {len(buildings)} buildings', flush=True)
        for i, n in enumerate((len(lines), len(holds), len(socks), len(buildings))): totals[i] += n
        out.append(ident.encode().ljust(8, b'\0')[:8] + struct.pack('<4I', len(lines), len(holds), len(socks), len(buildings)))
        for pts, w in lines:
            out.append(struct.pack('<Hf', len(pts), w) + b''.join(struct.pack('<2f', *p) for p in pts))
        for h in holds: out.append(struct.pack('<5f', *h))
        for s in socks: out.append(struct.pack('<2f', *s))
        for hgt, kind, ring, tris in buildings:
            out.append(struct.pack('<fBH', hgt, kind, len(ring)) + b''.join(struct.pack('<2f', *p) for p in ring)
                       + struct.pack('<H', len(tris)) + b''.join(struct.pack('<3H', *t) for t in tris))
    OUT.parent.mkdir(parents=True, exist_ok=True); OUT.write_bytes(b''.join(out))
    print(f'TOTAL {totals[0]} taxiways, {totals[1]} holds, {totals[2]} windsocks, {totals[3]} buildings -> {OUT} ({OUT.stat().st_size // 1024} KB)')


if __name__ == '__main__':
    main()
