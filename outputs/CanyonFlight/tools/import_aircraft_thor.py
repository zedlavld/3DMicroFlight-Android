"""3DMicroFlight Thor (Android) upgrade U2: full-detail aircraft exteriors.

Same conversion as tools/import_aircraft.py (SR22, SF50) and
tools/import_aircraft_v33.py (737 MAX, A321, F-16), with two differences:
  - no QEM reduction: every source triangle of the kept parts is used;
  - the paint atlas is SIZE px (default 2048) instead of 512, with every
    pixel offset of the 3DS layout scaled by SIZE/512.
Body axes, scaling, gear alignment, part selection, lighting, swatches and
file layouts are unchanged, so source/aircraft_mesh.c reads the output as is.
The 3DS tools and data/ are not touched.

    python -P outputs/CanyonFlight/tools/import_aircraft_thor.py [out dir] [--size 2048]

Output (default build/android/data_thor/): <name>_imported_mesh.bin and
<name>_texture.bin (RGB565 3DS-tiled mip chain SIZE..8 px); build_android.py
embeds these in place of the data/ files of the same name.
"""
from pathlib import Path
import argparse, json, struct, sys
import numpy as np
from PIL import Image, ImageDraw
sys.path.insert(0, str(Path(__file__).resolve().parent))
from glb_reader import Glb

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / 'third_party/aircraft'


def mip_chain(atlas, size):
    chain = []
    while size >= 8:
        a = np.asarray(atlas.resize((size, size), Image.Resampling.LANCZOS), dtype=np.uint16)
        rgb = ((a[:, :, 0] >> 3) << 11) | ((a[:, :, 1] >> 2) << 5) | (a[:, :, 2] >> 3)
        y, x = np.indices((size, size)); m = np.zeros((size, size), dtype=np.int64)
        for bit in range(3): m |= ((x >> bit) & 1) << (bit * 2); m |= ((y >> bit) & 1) << (bit * 2 + 1)
        index = ((y // 8) * (size // 8) + x // 8) * 64 + m; o = np.empty(size * size, dtype='<u2'); o[index.ravel()] = rgb.ravel()
        chain.append(o.tobytes()); size //= 2
    return b''.join(chain)


def light_of(p, f, welded):
    n = np.cross(p[f[:, 1]] - p[f[:, 0]], p[f[:, 2]] - p[f[:, 0]])
    if welded:
        key = np.round(p / (np.ptp(p, 0).max() * 1e-5)).astype(np.int64); _, inv = np.unique(key, axis=0, return_inverse=True); inv = inv.ravel()
    else:
        inv = np.arange(len(p))
    acc = np.zeros((inv.max() + 1, 3))
    for k in range(3): np.add.at(acc, inv[f[:, k]], n)
    normals = acc[inv]; normals /= np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1e-12)
    return np.clip(.70 + .25 * (-normals[:, 2]) + .08 * normals[:, 1], .45, 1)


def srgb(c): return tuple(int(round(255 * min(1, max(0, x)) ** (1 / 2.2))) for x in c[:3])


def general_aviation(out, S):
    """tools/import_aircraft.py, unreduced, SIZE atlas."""
    k = S / 512
    palette = [(240, 242, 244), (35, 65, 100), (24, 43, 60), (28, 29, 32), (145, 156, 165), (210, 30, 22), (24, 184, 65)]
    for name, type_ in [('sr22', 0), ('sf50', 1)]:
        g = Glb(SRC / (name + '.glb')); meshes = list(g.meshes())
        keep = [14, 15, 12, 16, 10, 9] if type_ == 0 else [0, 1]
        allp = np.concatenate([meshes[j][2] for j in keep]); forward = allp[:, 0] if type_ == 0 else allp[:, 2]; lateral = allp[:, 2] if type_ == 0 else allp[:, 0]
        length = 7.9248 if type_ == 0 else 9.35736; span = 11.684 if type_ == 0 else 11.79576
        sx = length / np.ptp(forward); sy = span / np.ptp(lateral); offset = (3.05 if type_ == 0 else 4.05) - forward.max() * sx
        def coordinates(p):
            if type_ == 0: return np.column_stack([p[:, 0] * sx + offset, (p[:, 2] - (lateral.min() + lateral.max()) / 2) * sy, -(p[:, 1] - 2) * sy])
            return np.column_stack([p[:, 2] * sx + offset, (p[:, 0] - (lateral.min() + lateral.max()) / 2) * sy, -p[:, 1] * sy])
        inner = round(496 * k); edge = round(8 * k)
        base = g.image(16 if type_ == 0 else 0).convert('RGB').resize((inner, inner), Image.Resampling.LANCZOS)
        atlas = Image.new('RGB', (S, S), (238, 240, 242)); atlas.paste(base, (edge, edge)); d = ImageDraw.Draw(atlas)
        for j, color in enumerate(palette): d.rectangle((j * 32 * k, 0, j * 32 * k + 32 * k - 1, 7 * k - 1), fill=color)
        result = []; propfirst = propcount = 0; pivot = [0, 0, 0]
        for j in keep:
            node, material, p, uv, f = meshes[j]; p = coordinates(p)
            if type_ == 1: f = f[:, [0, 2, 1]]
            normals = np.zeros_like(p); n = np.cross(p[f[:, 1]] - p[f[:, 0]], p[f[:, 2]] - p[f[:, 0]])
            for c in range(3): np.add.at(normals, f[:, c], n)
            normals /= np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1e-12)
            light = np.clip(.70 + .25 * (-normals[:, 2]) + .08 * normals[:, 1], .45, 1)
            glass = (type_ == 0 and j in [12, 16]) or (type_ == 1 and material == 0)
            if glass: uv = np.tile([80.5 * k / S, 1 - 3.5 * k / S], (len(p), 1))
            else: uv = np.column_stack([(edge + .5 + np.clip(uv[:, 0], 0, 1) * (inner - 1)) / S, 1 - (edge + .5 + np.clip(uv[:, 1], 0, 1) * (inner - 1)) / S])
            if type_ == 0 and j == 9: propfirst = len(result); propcount = len(f); pivot = ((p.min(0) + p.max(0)) / 2).tolist()
            for face in f:
                v = np.column_stack([p[face], uv[face], light[face]]).astype('<f4'); result.append(v.tobytes() + struct.pack('<f', 0))
        (out / (name + '_imported_mesh.bin')).write_bytes(struct.pack('<3I3f', len(result), propfirst, propcount, *pivot) + b''.join(result))
        (out / (name + '_texture.bin')).write_bytes(mip_chain(atlas, S))
        print(name, len(result), 'triangles', flush=True)


V33 = {
    'b737': dict(file='b737.glb', axes=lambda p: np.column_stack([p[:, 2], -p[:, 0], -p[:, 1]]), length=39.52, span=35.92, gear=[12, 13, 14, 15, 16, 17, 18, 19], mainGearX=-1.0, gearArmZ=2.6),
    'a321': dict(file='a321.glb', axes=lambda p: np.column_stack([p[:, 2], -p[:, 0], -p[:, 1]]), length=44.51, span=35.80, gear=list(range(2, 17)), mainGearX=-1.0, gearArmZ=2.7),
    'f16': dict(file='f16.glb', axes=lambda p: np.column_stack([p[:, 0], p[:, 2], -p[:, 1]]), length=15.06, span=9.96, gear=[5, 6], mainGearX=-.35, gearArmZ=1.6),
}


def airliners(out, S):
    """tools/import_aircraft_v33.py, unreduced, SIZE atlas."""
    k = S / 512
    for name, c in V33.items():
        g = Glb(SRC / c['file']); meshes = list(g.meshes()); mats = g.d.get('materials', [])
        def texOf(m):
            t = mats[m].get('pbrMetallicRoughness', {}).get('baseColorTexture', {}).get('index')
            return None if t is None else g.d['textures'][t]['source']
        P = np.concatenate([c['axes'](m[2]) for m in meshes])
        sx = c['length'] / np.ptp(P[:, 0]); sy = c['span'] / np.ptp(P[:, 1]); sz = sx
        def place(p): return np.column_stack([p[:, 0] * sx, (p[:, 1] - (P[:, 1].min() + P[:, 1].max()) / 2) * sy, p[:, 2] * sz])
        gearP = place(np.concatenate([c['axes'](meshes[j][2]) for j in c['gear']]))
        bottom = gearP[:, 2].max(); low = gearP[gearP[:, 2] > bottom - .25 * (bottom - gearP[:, 2].min())]
        split = (low[:, 0].min() + low[:, 0].max()) / 2; mainLow = low[low[:, 0] < split]
        dx = c['mainGearX'] - (mainLow[:, 0].min() + mainLow[:, 0].max()) / 2; dz = c['gearArmZ'] - bottom
        def coordinates(p): q = place(c['axes'](p)); q[:, 0] += dx; q[:, 2] += dz; return q
        split += dx
        images = sorted({texOf(m[1]) for m in meshes if texOf(m[1]) is not None})
        boxes = {}
        for im in images:
            uv = np.concatenate([np.clip(m[3], 0, 1) for m in meshes if texOf(m[1]) == im]); boxes[im] = (uv.min(0), uv.max(0))
        rects = {1: [(8, 8, 496, 344)], 2: [(8, 8, 344, 344), (356, 8, 148, 340)], 3: [(8, 8, 340, 344), (356, 8, 148, 168), (356, 184, 148, 168)]}[len(images)]
        rects = [tuple(round(v * k) for v in r) for r in rects]
        atlas = Image.new('RGB', (S, S), (230, 232, 234)); place_of = {}
        for im, (x, y, w, h) in zip(images, rects):
            lo, hi = boxes[im]; img = g.image(im).convert('RGB'); W, H = img.size
            crop = img.crop((int(lo[0] * W), int(lo[1] * H), max(int(lo[0] * W) + 1, int(np.ceil(hi[0] * W))), max(int(lo[1] * H) + 1, int(np.ceil(hi[1] * H)))))
            atlas.paste(crop.resize((w, h), Image.Resampling.LANCZOS), (x, y)); place_of[im] = (x, y, w, h, lo, hi)
        d = ImageDraw.Draw(atlas); swatch = {}
        flat = [m for m in range(len(mats)) if texOf(m) is None]
        for n, m in enumerate(flat):
            x, y = round((8 + (n % 10) * 50) * k), round((362 + (n // 10) * 50) * k)
            d.rectangle((x, y, x + round(47 * k), y + round(47 * k)), fill=srgb(mats[m].get('pbrMetallicRoughness', {}).get('baseColorFactor', [1, 1, 1, 1])))
            swatch[m] = ((x + 24 * k) / S, 1 - (y + 24 * k) / S)
        body = []; gear = []
        for j, (node, mat, p, uv, f) in enumerate(meshes):
            p = coordinates(p); uv = np.clip(uv, 0, 1); light = light_of(p, f, False); im = texOf(mat)
            if im is None: uv = np.tile(swatch[mat], (len(p), 1))
            else:
                x, y, w, h, lo, hi = place_of[im]; t = (uv - lo) / np.maximum(hi - lo, 1e-6)
                uv = np.column_stack([(x + .5 + t[:, 0] * (w - 1)) / S, 1 - (y + .5 + t[:, 1] * (h - 1)) / S])
            dest = gear if j in c['gear'] else body
            for face in f:
                v = np.column_stack([p[face], uv[face], light[face]]).astype('<f4'); dest.append(v.tobytes() + struct.pack('<f', 0))
        faces = body + gear
        G = np.frombuffer(b''.join(gear), dtype='<f4').reshape(-1, 19)[:, :18].reshape(-1, 3, 6)
        gx = G[:, :, 0].mean(1); gz = G[:, :, 2]
        noseTop = float(gz[gx >= split].min()); mainTop = float(gz[gx < split].min())
        raw = struct.pack('<7I4f', len(faces), 0, 0, len(body), len(gear), 0, 0, split, noseTop, mainTop, 0) + b''.join(faces)
        (out / (name + '_imported_mesh.bin')).write_bytes(raw)
        (out / (name + '_texture.bin')).write_bytes(mip_chain(atlas, S))
        print(name, len(faces), 'triangles,', len(gear), 'gear', flush=True)


if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('out', nargs='?', default=str(ROOT / 'build/android/data_thor'))
    ap.add_argument('--size', type=int, default=2048)
    a = ap.parse_args()
    out = Path(a.out); out.mkdir(parents=True, exist_ok=True)
    general_aviation(out, a.size); airliners(out, a.size)
