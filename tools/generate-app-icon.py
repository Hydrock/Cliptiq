"""Build paperclip resources with --renderer PATH_TO_menu_preview_test.

Use --check to compare packaged frames and optionally the C++ renderer.
"""
import argparse
import pathlib
import struct
import subprocess
import tempfile
import zlib

from app_icon import ICO, icon_frames

ICNS = ICO.parents[1] / 'macos/cliptiq.icns'
SIZES = (16, 20, 24, 32, 40, 44, 48, 50, 64, 96, 128, 150, 256)


def render(renderer, size):
    with tempfile.TemporaryDirectory() as tmp:
        path = pathlib.Path(tmp) / 'icon.rgba'
        subprocess.run([renderer, '--app-rgba', str(size), path], check=True)
        pixels = path.read_bytes()
    stride = size * 4
    assert len(pixels) == stride * size
    return b''.join(b'\0' + pixels[i:i+stride] for i in range(0, len(pixels), stride))


def make_png(size, rows):
    def chunk(name, data):
        return (struct.pack('>I', len(data)) + name + data
                + struct.pack('>I', zlib.crc32(name + data)))
    header = struct.pack('>IIBBBBB', size, size, 8, 6, 0, 0, 0)
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', header)
            + chunk(b'IDAT', zlib.compress(rows, 9)) + chunk(b'IEND', b''))


def windows_icon(frames):
    directory = struct.pack('<HHH', 0, 1, len(frames))
    offset = 6 + 16 * len(frames)
    for size, png in frames.items():
        directory += struct.pack('<BBBBHHII', size % 256, size % 256,
                                 0, 0, 1, 32, len(png), offset)
        offset += len(png)
    return directory + b''.join(frames.values())


def mac_icon(frames):
    types = {16: b'icp4', 32: b'icp5', 64: b'icp6', 128: b'ic07', 256: b'ic08'}
    payload = b''.join(kind + struct.pack('>I', len(frames[size])+8) + frames[size]
                       for size, kind in types.items())
    return b'icns' + struct.pack('>I', len(payload)+8) + payload


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true')
    parser.add_argument('--renderer', type=pathlib.Path)
    args = parser.parse_args()
    if args.check:
        frames = icon_frames()
        assert set(frames) == set(SIZES)
        assert ICNS.read_bytes() == mac_icon(frames)
        if args.renderer:
            for size, png in frames.items():
                # One unfiltered IDAT per frame. Compression can vary by zlib version.
                assert png[37:41] == b'IDAT'
                assert zlib.decompress(png[41:-16]) == render(args.renderer.resolve(), size), size
        print('PASS shared paperclip artwork:', sorted(frames))
    elif args.renderer:
        frames = {s: make_png(s, render(args.renderer.resolve(), s)) for s in SIZES}
        ICO.write_bytes(windows_icon(frames))
        ICNS.write_bytes(mac_icon(frames))
    else:
        parser.error('Provide --renderer or --check')
