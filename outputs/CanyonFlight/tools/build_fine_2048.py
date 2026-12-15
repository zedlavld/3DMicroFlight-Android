"""2048 px sharp photo tiles for Android devices short of storage.

The Thor's sharp tiles (tools/build_thor_fine_tiles.py, CFSTRM17) hold an ETC1
mip chain 4096 -> 8 px, largest level first. Dropping the 4096 px level
(8,388,608 bytes) leaves a complete 2048 -> 8 px chain of the same encode:
no re-encoding, no extra loss, a quarter of the size (11.2 MB -> 2.8 MB).
The game accepts both (source/stream_plan.c streamHeaderValid).

    python -P outputs/CanyonFlight/tools/build_fine_2048.py [SRC] [DEST]

SRC defaults to $CF_DATA/stream_thor (left untouched), DEST to
$CF_DATA/stream_thor2048. Existing up-to-date outputs are skipped.
"""
import os, struct, sys
from pathlib import Path
DATA = Path(os.environ.get('CF_DATA', 'CirrusFlightData'))  # local data root (photos, caches, builds)

FULL, TOP = 11184800, 4096 * 4096 // 2      # 4096 px chain; its top level (ETC1, 4 bits per pixel)
HALF = FULL - TOP                           # 2796192: 2048 -> 8 px


def convert(src, dest):
    raw = src.read_bytes()
    magic, (x, y, size, max_level, payload, reserved) = raw[:8], struct.unpack('<2i4I', raw[8:32])
    if magic != b'CFSTRM17' or size != 4096 or max_level != 9 or payload != FULL or len(raw) != 32 + FULL:
        raise ValueError(f'{src.name}: not a 4096 px CFSTRM17 tile ({magic}, {size}, {max_level}, {payload}, {len(raw)})')
    out = b'CFSTRM17' + struct.pack('<2i4I', x, y, 2048, 8, HALF, reserved) + raw[32 + TOP:]
    assert len(out) == 32 + HALF
    part = dest.with_suffix('.tmp'); part.write_bytes(out); part.replace(dest)   # new mtime: adb push --sync sends it


def main():
    src = Path(sys.argv[1] if len(sys.argv) > 1 else str(DATA / 'stream_thor'))
    dest = Path(sys.argv[2] if len(sys.argv) > 2 else str(DATA / 'stream_thor2048'))
    dest.mkdir(parents=True, exist_ok=True)
    tiles = sorted(src.glob('f_*.cft')); done = skipped = 0
    for i, f in enumerate(tiles):
        d = dest / f.name
        if d.exists() and d.stat().st_size == 32 + HALF and d.stat().st_mtime >= f.stat().st_mtime:
            skipped += 1; continue
        convert(f, d); done += 1
        if (i + 1) % 200 == 0: print(f'  {i + 1}/{len(tiles)}', flush=True)
    print(f'{len(tiles)} tiles: {done} written, {skipped} already there; '
          f'{len(tiles) * (32 + FULL) / 1e9:.1f} GB -> {len(tiles) * (32 + HALF) / 1e9:.1f} GB in {dest}')


if __name__ == '__main__':
    main()
