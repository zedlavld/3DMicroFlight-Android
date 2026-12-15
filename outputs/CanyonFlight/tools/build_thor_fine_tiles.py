"""3DMicroFlight Thor (Android) scenery upgrade U3: fine photo tiles at 4096 px.

The 3DS pack (scenery/stream32, tools/build_corridor_v32.py) has 943 fine tiles
of 2048 m at 1024 px (2 m/px). This builds the same tiles at 4096 px
(0.5 m/px) from the USGS/USDA NAIP ImageServer (native ~0.3-0.6 m).

Each 4096 px tile covers exactly the ground of its 1024 px 3DS tile, apron
included (2048 m * 1024/1022, one 3DS pixel past each edge), so the game's
UV mapping and the fine/coarse blend are unchanged; only texel density rises.

  --fetch      (default source) read the NAIP COGs on Microsoft Planetary Computer
               (public, no account; newest capture first, older ones fill gaps)
               and warp them straight onto the 4096 px tile grid (cubic)
  --download   alternative: four 2048 px USGS ImageServer exports per tile
               (that service was timing out on 2026-11-12)
  --encode     ETC1 (tex3ds -q medium) 3DS-tiled mip chain 4096 -> 8 px,
               written as CFSTRM17 .cft files (same 32-byte header layout)

tex3ds stops at 1024 px, so larger levels are encoded in 1024 px chunks and
their 8x8 tiles placed into the full level; ETC1 blocks are independent, so the
result equals a single 4096 px encode.

    python -P outputs/CanyonFlight/tools/build_thor_fine_tiles.py --fetch [--workers 6]
    python -P outputs/CanyonFlight/tools/build_thor_fine_tiles.py --encode [--workers 4]

Needs rasterio (pip install --user rasterio). COGs are read through
tools/httprange.py (Python TLS + system trust store), not GDAL's own HTTP.
Planetary Computer imagery sits ~1 m from the ImageServer's (2 px east,
1 px south at 0.5 m on the first tile checked): negligible at runway scale.
Cache: $CF_DATA/naip_hd (one PNG per tile, ~20 GB)
Output: $CF_DATA/stream_thor/f_x_y.cft (~10.5 GB) + build_report.json
"""
from pathlib import Path
import argparse, concurrent.futures, json, math, os, struct, subprocess, sys, tempfile, time, urllib.parse, urllib.request
import numpy as np
from PIL import Image
DATA = Path(os.environ.get('CF_DATA', 'CirrusFlightData'))  # local data root (photos, caches, builds)

os.environ.pop('SSLKEYLOGFILE', None)
ROOT = Path(__file__).resolve().parent.parent
CACHE = Path(os.environ.get('CF_NAIP_HD', str(DATA / 'naip_hd')))
OUT = Path(os.environ.get('CF_STREAM_THOR', str(DATA / 'stream_thor')))
TEX3DS = r'C:\devkitPro\tools\bin\tex3ds.exe'
BASE = 'https://imagery.nationalmap.gov/arcgis/rest/services/USGSNAIPImagery/ImageServer'
LAT0 = 34.848598480225; LON0 = -111.78800201416
M = 6371000 * math.pi / 180; MX = M * math.cos(math.radians(LAT0))
SPAN = 2048.0; OLD = 1024; SIZE = 4096; QUAD = SIZE // 2; LEVELS = 10   # 4096 .. 8
STEP_OLD = SPAN / (OLD - 2)                                                # 3DS apron, metres


def index_entries():
    raw = (ROOT / 'data/corridor_index.bin').read_bytes()
    assert raw[:8] == b'CFINDEX5'
    count = struct.unpack_from('<I', raw, 12)[0]
    return [struct.unpack_from('<3i', raw, 16 + 12 * k) for k in range(count)]


def fine_keys(rings=0):
    """The 3DS corridor's fine tiles, plus `rings` rings of neighbours (Thor)."""
    k = {(x, y) for t, x, y in index_entries() if t == 0}
    return sorted({(x + dx, y + dy) for x, y in k for dx in range(-rings, rings + 1) for dy in range(-rings, rings + 1)})


THOR_INDEX = ROOT / 'build/android/data_thor/corridor_index.bin'
def write_thor_index():
    """Thor stream index: the 3DS entries plus every fine tile built at 4096 px
    (sorted by tier, x, y for streamCatalogHas' binary search)."""
    entries = set(index_entries())
    for f in OUT.glob('f_*.cft'):
        x, y = map(int, f.stem[2:].split('_')); entries.add((0, x, y))
    entries = sorted(entries)
    THOR_INDEX.parent.mkdir(parents=True, exist_ok=True)
    THOR_INDEX.write_bytes(b'CFINDEX5' + struct.pack('<2I', 1, len(entries)) + b''.join(struct.pack('<3i', *e) for e in entries))
    print(f'INDEX {sum(1 for e in entries if e[0] == 0)} fine + {sum(1 for e in entries if e[0] == 1)} coarse -> {THOR_INDEX}', flush=True)


def extent(x, y):
    """West, south, east, north in metres of the Sedona-centred frame."""
    return x * SPAN - STEP_OLD, y * SPAN - STEP_OLD, (x + 1) * SPAN + STEP_OLD, (y + 1) * SPAN + STEP_OLD


def quad_path(x, y, qx, qy): return CACHE / f'f_{x}_{y}_q{qx}{qy}.png'
def tile_path(x, y): return CACHE / f'f_{x}_{y}.png'


STAC = 'https://planetarycomputer.microsoft.com/api/stac/v1/search'
SAS = 'https://planetarycomputer.microsoft.com/api/sas/v1/token/naip'
_token = {'value': None, 'time': 0.0}
_token_lock = __import__('threading').Lock()


def sas_token():
    with _token_lock:
        if not _token['value'] or time.time() - _token['time'] > 1800:
            _token['value'] = json.load(urllib.request.urlopen(SAS, timeout=60))['token']; _token['time'] = time.time()
        return _token['value']


def fetch(key):
    """Warp Planetary Computer NAIP COGs onto the tile's 4096 px grid."""
    import rasterio
    from rasterio.transform import from_origin
    from rasterio.warp import Resampling, reproject
    from httprange import BlockCache, opener_for
    x, y = key; dest = tile_path(x, y)
    if dest.exists() or all(quad_path(x, y, qx, qy).exists() for qx in range(2) for qy in range(2)):
        return key
    w, s, e, n = extent(x, y); px = (e - w) / SIZE
    bbox = [LON0 + w / MX, LAT0 + s / M, LON0 + e / MX, LAT0 + n / M]
    transform = from_origin(bbox[0], bbox[3], px / MX, px / M)
    body = json.dumps({'collections': ['naip'], 'bbox': bbox, 'limit': 50, 'sortby': [{'field': 'datetime', 'direction': 'desc'}]}).encode()
    for attempt in range(4):
        try:
            items = json.load(urllib.request.urlopen(urllib.request.Request(STAC, data=body, headers={'Content-Type': 'application/json'}), timeout=120))['features']
            break
        except Exception:
            if attempt == 3: raise
            time.sleep(5 * (attempt + 1))
    out = np.zeros((3, SIZE, SIZE), dtype=np.uint8); filled = np.zeros((SIZE, SIZE), bool); cache = BlockCache(192)
    for item in items:
        if filled.all(): break
        tmp = np.zeros((3, SIZE, SIZE), dtype=np.uint8)
        for attempt in range(4):
            try:
                with rasterio.open(item['assets']['image']['href'] + '?' + sas_token(), opener=opener_for(cache)) as src:
                    reproject(source=rasterio.band(src, [1, 2, 3]), destination=tmp, src_nodata=0, dst_nodata=0,
                              dst_transform=transform, dst_crs='EPSG:4326', resampling=Resampling.cubic, num_threads=2)
                break
            except Exception:
                if attempt == 3: raise
                _token['time'] = 0; time.sleep(5 * (attempt + 1))
        new = (tmp.max(0) > 0) & ~filled
        out[:, new] = tmp[:, new]; filled |= new
    part = dest.with_suffix('.part.png'); Image.fromarray(out.transpose(1, 2, 0)).save(part, compress_level=3); part.replace(dest)
    return key


def download(key):
    x, y = key; w, s, e, n = extent(x, y); half = (e - w) / 2
    for qx in range(2):
        for qy in range(2):           # qy 0 = north half (image top)
            path = quad_path(x, y, qx, qy)
            if path.exists():
                continue
            qw = w + qx * half; qn = n - qy * half
            bbox = [LON0 + qw / MX, LAT0 + (qn - half) / M, LON0 + (qw + half) / MX, LAT0 + qn / M]
            params = {'f': 'json', 'bbox': ','.join(map(str, bbox)), 'bboxSR': 4326, 'imageSR': 4326, 'size': f'{QUAD},{QUAD}',
                      'format': 'png', 'bandIds': '0,1,2', 'renderingRule': json.dumps({'rasterFunction': 'NaturalColor'}),
                      'interpolation': 'RSP_BilinearInterpolation', 'adjustAspectRatio': 'false'}
            request = BASE + '/exportImage?' + urllib.parse.urlencode(params)
            for attempt in range(6):
                try:
                    response = json.load(urllib.request.urlopen(request, timeout=240))
                    if 'href' not in response:
                        raise RuntimeError(str(response)[:300])
                    data = urllib.request.urlopen(response['href'], timeout=240).read()
                    part = path.with_suffix('.part'); part.write_bytes(data)
                    with Image.open(part) as im:
                        assert im.size == (QUAD, QUAD), im.size
                    part.replace(path); break
                except Exception:
                    if attempt == 5:
                        raise
                    time.sleep(5 * (attempt + 1))
    return key


def tex3ds_etc1(image, scratch):
    """Raw tex3ds ETC1 payload (3DS 8x8 tiles) of one power-of-two image."""
    fd, png = tempfile.mkstemp(suffix='.png', dir=scratch); os.close(fd); out = png[:-4] + '.bin'
    try:
        image.save(png)
        subprocess.run([TEX3DS, '-f', 'etc1', '-q', 'medium', '-r', '-z', 'none', '-o', out, png], check=True, capture_output=True)
        data = Path(out).read_bytes()
    finally:
        for p in (png, out):
            try: os.unlink(p)
            except OSError: pass
    payload = data[4:]
    assert data[0] == 0 and int.from_bytes(data[1:4], 'little') == len(payload) == image.size[0] * image.size[1] // 2
    return payload


def encode_level(image, scratch):
    w = image.size[0]
    if w <= OLD:
        return tex3ds_etc1(image, scratch)
    tiles = w // 8; per = OLD // 8; level = np.zeros((tiles, tiles, 32), dtype=np.uint8)
    for cy in range(w // OLD):
        for cx in range(w // OLD):
            chunk = image.crop((cx * OLD, cy * OLD, (cx + 1) * OLD, (cy + 1) * OLD))
            level[cy * per:(cy + 1) * per, cx * per:(cx + 1) * per] = np.frombuffer(tex3ds_etc1(chunk, scratch), dtype=np.uint8).reshape(per, per, 32)
    return level.tobytes()


def covered(a): return a.std() > 10 and (a.max(2) > 5).mean() > .99


def encode(key, scratch):
    x, y = key; dest = OUT / f'f_{x}_{y}.cft'
    total = sum((SIZE >> l) ** 2 // 2 for l in range(LEVELS))
    if dest.exists() and dest.stat().st_size == total + 32:
        return {'x': x, 'y': y, 'status': 'kept'}
    if tile_path(x, y).exists():
        with Image.open(tile_path(x, y)) as t:
            full = t.convert('RGB')
    else:
        quads = [quad_path(x, y, qx, qy) for qy in range(2) for qx in range(2)]
        if not all(q.exists() for q in quads):
            return {'x': x, 'y': y, 'status': 'not downloaded'}
        full = Image.new('RGB', (SIZE, SIZE))
        for qy in range(2):
            for qx in range(2):
                with Image.open(quad_path(x, y, qx, qy)) as q:
                    full.paste(q.convert('RGB'), (qx * QUAD, qy * QUAD))
    if not covered(np.asarray(full)):
        return {'x': x, 'y': y, 'status': 'no imagery coverage'}
    memory = full.transpose(Image.Transpose.FLIP_TOP_BOTTOM)   # texture-memory row order, as the 3DS pack
    payload = bytearray(); level = memory
    for l in range(LEVELS):
        if l:
            level = memory.resize((SIZE >> l, SIZE >> l), Image.Resampling.LANCZOS)
        payload += encode_level(level, scratch)
    assert len(payload) == total
    raw = b'CFSTRM17' + struct.pack('<2i4I', x, y, SIZE, LEVELS - 1, len(payload), 0) + payload
    part = dest.with_suffix('.tmp'); part.write_bytes(raw); part.replace(dest)
    return {'x': x, 'y': y, 'status': 'built', 'bytes': len(raw)}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--fetch', action='store_true'); ap.add_argument('--download', action='store_true'); ap.add_argument('--encode', action='store_true')
    ap.add_argument('--workers', type=int, default=4); ap.add_argument('--limit', type=int, default=0)
    ap.add_argument('--rings', type=int, default=0, help='also this many rings of tiles around the 3DS corridor')
    ap.add_argument('--index', action='store_true', help='write the Thor stream index from the built tiles')
    a = ap.parse_args()
    keys = fine_keys(a.rings)
    if a.limit: keys = keys[:a.limit]
    print(f'{len(keys)} fine tiles', flush=True)
    started = time.time()
    if a.fetch or a.download:
        CACHE.mkdir(parents=True, exist_ok=True); failed = []
        if a.fetch: sys.path.insert(0, str(Path(__file__).resolve().parent))
        with concurrent.futures.ThreadPoolExecutor(max(1, min(a.workers, 8))) as pool:
            futures = {pool.submit(fetch if a.fetch else download, k): k for k in keys}
            for i, f in enumerate(concurrent.futures.as_completed(futures), 1):
                try: f.result()
                except Exception as e: failed.append({'tile': futures[f], 'error': str(e)[:300]}); print('FAILED', failed[-1], flush=True)
                if i % 25 == 0 or i == len(keys):
                    print(f'DOWNLOAD {i}/{len(keys)} failed {len(failed)} {time.time() - started:.0f} s', flush=True)
        if failed: print(f'{len(failed)} tiles failed to download (left to the 2 m tiles)', flush=True)
    if a.encode:
        OUT.mkdir(parents=True, exist_ok=True); scratch = Path(tempfile.mkdtemp(prefix='thor_etc1_')); results = []
        with concurrent.futures.ThreadPoolExecutor(max(1, a.workers)) as pool:
            futures = [pool.submit(encode, k, scratch) for k in keys]
            for i, f in enumerate(concurrent.futures.as_completed(futures), 1):
                results.append(f.result())
                if i % 10 == 0 or i == len(keys):
                    print(f'ENCODE {i}/{len(keys)} {time.time() - started:.0f} s', flush=True)
        status = {}
        for r in results: status[r['status']] = status.get(r['status'], 0) + 1
        report = {'format': 'CFSTRM17 + x,y,dimension(4096),maxLevel(9),payloadBytes,reserved; ETC1 3DS-tiled mip payload, tex3ds -q medium',
                  'source': BASE, 'attribution': 'USGS, USDA, The National Map: Orthoimagery', 'status': status,
                  'tiles': sorted(results, key=lambda r: (r['x'], r['y']))}
        (OUT / 'build_report.json').write_text(json.dumps(report, indent=1))
        print('DONE', status, flush=True)
    if a.index:
        write_thor_index()


if __name__ == '__main__':
    main()
