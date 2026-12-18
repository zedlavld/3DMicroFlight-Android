"""Region packs: the US scenery as a core zip plus one zip per region, so a user downloads only
where they want to fly.

    python tools/make_region_packs.py --scenery <dir>/3ds/CanyonFlight/scenery --data-zip <v1.1 data zip>
        [--buildings-zip <v1.1 buildings zip>] [--base-map ground_us4000.png] --out <dir> [--map-only] [--verify]

Input is the extracted 3DS v1.0 scenery (all 13 zips) plus the v1.1 data and buildings zips.
Output, all with paths from the SD root (3ds/CanyonFlight/scenery/...), so the zips merge like the 3DS ones:

  3DMicroFlight-scenery-core.zip          elevation for the whole US, ground colours, airports,
                                          night lights, buildings, the stream32 manifest (needed once)
  3DMicroFlight-scenery-<region>.zip      the photo tiles of one region (whole 16 x 16 tile folders)
  regions.json, SHA256SUMS.txt, region-map.png

A region is the set of stream32 folders whose centre lies in it. The Android game (scenery_stream.c,
folderInstalled) treats a folder that isn't on the device as no scenery: the ground there uses the
ground colours over the real terrain. A zip that would pass LIMIT bytes is split into -part1, -part2...
(GitHub release files must stay under 2 GiB). Fixed timestamps and sorted names: the same input gives
the same zips.
"""
import argparse, hashlib, json, math, re, sys, time, zipfile
from pathlib import Path

LAT0 = 34.848598480225; LON0 = -111.78800201416          # the game's flat projection (stream32 and elevation)
M = 6371000 * math.pi / 180; MX = M * math.cos(math.radians(LAT0))
E0, N0, US_SPACING = -1228800, -1177600, 4000             # include/terrain_stream.h; ground_us4000 lattice
LIMIT = 2_100_000_000                                     # GitHub: each release file under 2 GiB (2.147 GB)
PREFIX = '3ds/CanyonFlight/scenery/'
STAMP = (2026, 12, 18, 0, 0, 0)

# (slug, title, states) in map order, west to east. region() below assigns each folder.
REGIONS = [
    ('pacific-northwest', 'Pacific Northwest', 'Washington, Oregon, north-west Idaho'),
    ('california-nevada', 'California and Nevada', 'California, Nevada'),
    ('idaho-montana-west', 'Idaho and western Montana', 'Idaho, western Montana'),
    ('arizona-new-mexico', 'Arizona and New Mexico', 'Arizona, New Mexico, far west Texas'),
    ('utah-colorado', 'Utah and Colorado', 'Utah, Colorado'),
    ('wyoming-montana-east', 'Wyoming and eastern Montana', 'Wyoming, eastern Montana, northern Utah and Colorado'),
    ('northern-plains', 'Northern Plains', 'North and South Dakota, Nebraska, western Minnesota and Iowa'),
    ('kansas-oklahoma', 'Kansas and Oklahoma', 'Kansas, Oklahoma, Texas Panhandle'),
    ('texas', 'Texas', 'Texas'),
    ('great-lakes', 'Great Lakes', 'Minnesota, Wisconsin, Michigan, northern Iowa, Illinois, Indiana and Ohio'),
    ('ohio-valley', 'Ohio Valley', 'Missouri, southern Illinois, Indiana and Ohio, Kentucky'),
    ('south-central', 'South Central', 'Arkansas, Louisiana, Mississippi, western Tennessee'),
    ('southeast', 'Southeast', 'Alabama, Georgia, Florida, the Carolinas, eastern Tennessee'),
    ('mid-atlantic', 'Mid-Atlantic', 'Virginia, West Virginia, Maryland, Delaware, southern New Jersey'),
    ('northeast', 'Northeast', 'Pennsylvania, New York, New Jersey, New England'),
]


def region(lon, lat):
    if lon < -114 and lat >= 42: return 'pacific-northwest'
    if lon < -111 and lat >= 42: return 'idaho-montana-west'
    if lon < -114: return 'california-nevada'
    if lon < -103 and lat < 37: return 'arizona-new-mexico'
    if lon < -103: return 'utah-colorado' if lat < 41 else 'wyoming-montana-east'
    if lon < -94:
        if lat >= 40: return 'northern-plains'
        return 'kansas-oklahoma' if lat >= 34 else 'texas'
    if lon < -82:
        if lat >= 41: return 'great-lakes'
        if lat >= 37: return 'ohio-valley'
        return 'south-central' if lon < -88 else 'southeast'
    if lat >= 40.5: return 'northeast'
    if lat >= 37: return 'mid-atlantic'
    return 'southeast'


def folder_box(name):
    """stream32 folder name (c-3_11, f49_26) -> tier, (west, south, east, north) in game metres."""
    t, bx, by = re.fullmatch(r'([cf])(-?\d+)_(-?\d+)', name).groups()
    span = 16 * (8192 if t == 'c' else 2048); bx, by = int(bx), int(by)
    # tile k covers k*size +- size/2 (streamWindow rounds to the nearest tile centre)
    size = span // 16
    return t, (bx * span - size / 2, by * span - size / 2, (bx + 1) * span - size / 2, (by + 1) * span - size / 2)


def folder_region(name):
    _, (w, s, e, n) = folder_box(name)
    return region(LON0 + (w + e) / 2 / MX, LAT0 + (s + n) / 2 / M)


def sha256(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for b in iter(lambda: f.read(1 << 22), b''): h.update(b)
    return h.hexdigest()


class Packer:
    """Writes name.zip, or name-part1.zip, name-part2.zip ... when the data passes LIMIT."""
    def __init__(self, out, name):
        self.out, self.name, self.parts, self.zf = out, name, [], None
    def _open(self):
        path = self.out / f'{self.name}-part{len(self.parts) + 1}.zip.tmp'
        self.zf = zipfile.ZipFile(path, 'w', zipfile.ZIP_DEFLATED, compresslevel=6, allowZip64=True); self.parts.append(path)
    def add_bytes(self, arc, data):
        if self.zf is None or self.zf.fp.tell() + len(data) > LIMIT:
            if self.zf: self.zf.close()
            self._open()
        info = zipfile.ZipInfo(arc, date_time=STAMP); info.compress_type = zipfile.ZIP_DEFLATED; info.external_attr = 0o644 << 16
        self.zf.writestr(info, data)
    def close(self):
        if self.zf: self.zf.close()
        names = [f'{self.name}.zip'] if len(self.parts) == 1 else [f'{self.name}-part{i}.zip' for i in range(1, len(self.parts) + 1)]
        for tmp, final in zip(self.parts, names): tmp.replace(self.out / final)
        return names


def draw_map(base, folders, out):
    from PIL import Image, ImageDraw, ImageFont
    im = Image.open(base).convert('RGB'); W, H = im.size
    k = 2; im = im.resize((W * k, H * k), Image.LANCZOS)
    dim = Image.new('RGB', im.size, (10, 24, 42)); im = Image.blend(im, dim, 0.35)
    over = Image.new('RGBA', im.size, (0, 0, 0, 0)); d = ImageDraw.Draw(over)
    palette = [(31, 119, 180), (255, 127, 14), (148, 103, 189), (214, 39, 40), (44, 160, 44), (23, 190, 207), (188, 189, 34),
               (227, 119, 194), (255, 187, 120), (174, 199, 232), (140, 86, 75), (152, 223, 138), (255, 152, 150), (197, 176, 213), (247, 182, 210)]
    colour = {slug: palette[i % len(palette)] for i, (slug, _, _) in enumerate(REGIONS)}
    def px(e, n): return ((e - E0) / US_SPACING * k, (H - 1 - (n - N0) / US_SPACING) * k)
    centre = {}
    for name in sorted(folders):
        t, (w, s, e, n) = folder_box(name)
        if t != 'c': continue
        r = folder_region(name); x0, y0 = px(w, n); x1, y1 = px(e, s)
        d.rectangle([x0, y0, x1, y1], fill=colour[r] + (90,), outline=colour[r] + (220,), width=1)
        centre.setdefault(r, []).append(((x0 + x1) / 2, (y0 + y1) / 2))
    im = Image.alpha_composite(im.convert('RGBA'), over); d = ImageDraw.Draw(im)
    try: font, small = ImageFont.truetype('arialbd.ttf', 22), ImageFont.truetype('arial.ttf', 19)
    except OSError: font = small = ImageFont.load_default()
    for i, (slug, title, _) in enumerate(REGIONS):
        if slug not in centre: continue
        xs, ys = zip(*centre[slug]); x, y = sum(xs) / len(xs), sum(ys) / len(ys)
        label = f'{i + 1}'
        d.ellipse([x - 17, y - 17, x + 17, y + 17], fill=(10, 24, 42, 230), outline=colour[slug] + (255,), width=3)
        d.text((x, y), label, font=font, fill=(255, 255, 255, 255), anchor='mm')
    # key
    kx, ky = 20, im.size[1] - 20 - 26 * len(REGIONS)
    d.rectangle([kx - 10, ky - 10, kx + 380, im.size[1] - 10], fill=(10, 24, 42, 215))
    for i, (slug, title, _) in enumerate(REGIONS):
        y = ky + 26 * i; d.rectangle([kx, y + 3, kx + 18, y + 21], fill=colour[slug] + (255,))
        d.text((kx + 28, y), f'{i + 1}  {title}', font=small, fill=(240, 240, 240, 255))
    im.convert('RGB').save(out, optimize=True)


def main(argv):
    ap = argparse.ArgumentParser()
    ap.add_argument('--scenery', required=True, type=Path); ap.add_argument('--data-zip', type=Path); ap.add_argument('--buildings-zip', type=Path)
    ap.add_argument('--base-map', type=Path); ap.add_argument('--out', required=True, type=Path)
    ap.add_argument('--map-only', action='store_true'); ap.add_argument('--verify', action='store_true')
    ap.add_argument('--only', help='comma-separated slugs (and/or core) to pack')
    a = ap.parse_args(argv)
    src = a.scenery; a.out.mkdir(parents=True, exist_ok=True)
    folders = sorted(p.name for p in (src / 'stream32').iterdir() if p.is_dir())
    by_region = {slug: [] for slug, _, _ in REGIONS}
    for f in folders: by_region[folder_region(f)].append(f)
    if a.base_map: draw_map(a.base_map, folders, a.out / 'region-map.png'); print('wrote region-map.png', flush=True)
    if a.map_only: return
    only = set(a.only.split(',')) if a.only else None
    meta_path = a.out / 'regions.json'
    meta = json.loads(meta_path.read_text()) if meta_path.exists() else {'packs': {}}
    start = time.time()

    def pack(slug, items):
        """items: (archive name, bytes-or-Path, size)"""
        p = Packer(a.out, f'3DMicroFlight-scenery-{slug}'); n = size = 0
        for arc, data in items:
            b = data.read_bytes() if isinstance(data, Path) else data; p.add_bytes(arc, b); n += 1; size += len(b)
        names = p.close()
        print(f'{slug}: {n} files, {size / 1e9:.2f} GB -> {", ".join(names)} ({(time.time() - start) / 60:.0f} min)', flush=True)
        return {'files': n, 'bytes': size, 'zips': {z: {'bytes': (a.out / z).stat().st_size, 'sha256': sha256(a.out / z)} for z in names}}

    if not only or 'core' in only:
        items = []
        for p in sorted(src.rglob('*')):
            rel = p.relative_to(src).as_posix()
            if p.is_file() and not re.match(r'stream32/[cf]-?\d+_-?\d+/', rel): items.append((PREFIX + rel, p))
        for z in (a.data_zip, a.buildings_zip):
            if z:
                with zipfile.ZipFile(z) as zz:
                    items += [(i.filename, zz.read(i)) for i in zz.infolist() if not i.is_dir()]
        info = pack('core', sorted(items, key=lambda t: t[0])); info.update(title='Core (needed once)', states='Elevation for all 48 states, ground colours, airports, night lights, city buildings')
        meta['packs']['core'] = info
        meta_path.write_text(json.dumps(meta, indent=1))
    for slug, title, states in REGIONS:
        if only and slug not in only: continue
        items = [(f'{PREFIX}stream32/{f}/{t.name}', t) for f in by_region[slug] for t in sorted((src / 'stream32' / f).iterdir())]
        info = pack(slug, items); info.update(title=title, states=states, folders=by_region[slug])
        meta['packs'][slug] = info
        meta_path.write_text(json.dumps(meta, indent=1))
    order = ['core'] + [s for s, _, _ in REGIONS]
    meta['packs'] = {k: meta['packs'][k] for k in order if k in meta['packs']}
    meta_path.write_text(json.dumps(meta, indent=1))
    (a.out / 'SHA256SUMS.txt').write_text(''.join(f'{z["sha256"]}  {n}\n' for v in meta['packs'].values() for n, z in v['zips'].items()))
    if a.verify:
        want = {PREFIX + p.relative_to(src).as_posix() for p in src.rglob('*') if p.is_file()}
        seen = {}
        for v in meta['packs'].values():
            for z in v['zips']:
                with zipfile.ZipFile(a.out / z) as zz:
                    bad = zz.testzip()
                    if bad: sys.exit(f'{z}: bad CRC in {bad}')
                    for n in zz.namelist(): seen[n] = seen.get(n, 0) + 1
        missing = want - set(seen); twice = [n for n, c in seen.items() if c > 1]
        if missing or twice: sys.exit(f'verify failed: {len(missing)} missing, {len(twice)} in two zips')
        print(f'verified: {len(want)} scenery files, each in exactly one zip, CRCs good', flush=True)
    print(f'done in {(time.time() - start) / 60:.0f} min', flush=True)


if __name__ == '__main__':
    main(sys.argv[1:])
