"""Draws the program's icon, twintailor.ico, which the Windows build puts in twintailor.exe (apps/twintailor).

Run it again after a change here, and commit the .ico it writes; the build does not run it:

    python assets/icon/make-icon.py

The picture is a circle skirt laid flat, as the Ring tool drafts it: a teal ring sector on a dark tile, with a
light seam line stitched along its hem. Only the standard library is used: each size is drawn with 4 x 4 samples
in every pixel and kept as a PNG inside the .ico.
"""

import math
import pathlib
import struct
import zlib

TILE = (32, 34, 38)       # the window's panel colour (theme::panel)
TEAL = (57, 197, 187)     # Miku teal, the colour of what a formula drives (theme::formula)
SEAM = (230, 231, 234)    # the window's text colour (theme::text)
SIZES = (16, 24, 32, 48, 64, 128, 256)
SAMPLES = 4


def colour_at(x, y):
    """The colour at (x, y) on a tile 1 wide, y down, or None outside the tile."""
    # A tile with rounded corners.
    corner = 0.18
    cx, cy = min(max(x, corner), 1 - corner), min(max(y, corner), 1 - corner)
    if (x - cx) ** 2 + (y - cy) ** 2 > corner ** 2:
        return None
    # The skirt: a ring sector hanging from a centre above the tile's middle.
    centre = (0.5, 0.06)
    inner, outer, half = 0.17, 0.82, math.radians(33)
    dx, dy = x - centre[0], y - centre[1]
    r, angle = math.hypot(dx, dy), math.atan2(dx, dy)  # angle 0 is straight down
    if inner <= r <= outer and abs(angle) <= half:
        seam = outer - 0.075
        stitch = 0.022
        on_seam = abs(r - seam) <= stitch / 2 and abs(angle) <= half - 0.09
        dash = int((angle + half) / 0.085) % 2 == 0
        return SEAM if on_seam and dash else TEAL
    return TILE


def png(size):
    rows = []
    for py in range(size):
        row = bytearray([0])  # no filter
        for px in range(size):
            total = [0.0, 0.0, 0.0, 0.0]
            for sy in range(SAMPLES):
                for sx in range(SAMPLES):
                    c = colour_at((px + (sx + 0.5) / SAMPLES) / size, (py + (sy + 0.5) / SAMPLES) / size)
                    if c is not None:
                        total[0] += c[0]
                        total[1] += c[1]
                        total[2] += c[2]
                        total[3] += 1
            n = SAMPLES * SAMPLES
            if total[3] == 0:
                row += bytes(4)
            else:
                row += bytes([round(total[0] / total[3]), round(total[1] / total[3]), round(total[2] / total[3]),
                              round(255 * total[3] / n)])
        rows.append(bytes(row))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)

    header = struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)  # 8 bits, RGBA
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(b"".join(rows), 9)) + chunk(b"IEND", b"")


def main():
    images = [png(size) for size in SIZES]
    out = struct.pack("<HHH", 0, 1, len(images))
    offset = 6 + 16 * len(images)
    for size, image in zip(SIZES, images):
        side = 0 if size == 256 else size  # 0 stands for 256
        out += struct.pack("<BBBBHHII", side, side, 0, 0, 1, 32, len(image), offset)
        offset += len(image)
    out += b"".join(images)
    path = pathlib.Path(__file__).with_name("twintailor.ico")
    path.write_bytes(out)
    print(f"Wrote {path} ({len(out)} bytes)")


if __name__ == "__main__":
    main()
