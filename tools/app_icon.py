"""Read PNG frames from the shared application icon for native packages."""
import pathlib
import struct

ICO = pathlib.Path(__file__).resolve().parents[1] / 'resources/windows/cliptiq.ico'


def icon_frames():
    data = ICO.read_bytes()
    reserved, kind, count = struct.unpack_from('<HHH', data)
    assert (reserved, kind) == (0, 1)
    frames = {}
    for index in range(count):
        width, height, _, _, _, _, length, offset = struct.unpack_from(
            '<BBBBHHII', data, 6 + 16 * index)
        size = width or 256
        png = data[offset:offset + length]
        assert width == height and size not in frames
        assert png.startswith(b'\x89PNG\r\n\x1a\n') and len(png) == length
        assert struct.unpack_from('>II', png, 16) == (size, size)
        frames[size] = png
    return frames
