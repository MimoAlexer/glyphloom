"""Losslessly encode the demo's P6 page as PNG or text-only SVG."""
from pathlib import Path
import struct
import sys
import zlib


def u32(n):
    return struct.pack(">I", n)


def chunk(kind, data):
    return u32(len(data)) + kind + data + u32(zlib.crc32(kind + data))


def read_rgb(ppm):
    magic, size, value, pixels = ppm.split(b"\n", 3)
    width, height = map(int, size.split())
    if magic != b"P6" or value != b"255" or len(pixels) != 3 * width * height:
        raise ValueError("Expected the P6 image from 'glyphloom demo'")
    return width, height, pixels


def png(ppm):
    width, height, pixels = read_rgb(ppm)
    stride = width * 3
    rows = b"".join(b"\0" + pixels[i:i + stride] for i in range(0, len(pixels), stride))
    return (b"\x89PNG\r\n\x1a\n"
            + chunk(b"IHDR", u32(width) + u32(height) + bytes([8, 2, 0, 0, 0]))
            + chunk(b"IDAT", zlib.compress(rows, 9))
            + chunk(b"IEND", b""))


def svg(ppm):
    """Merge matching horizontal runs on consecutive rows into rectangles."""
    width, height, pixels = read_rgb(ppm)
    paths = {}
    active = {}
    for y in range(height + 1):
        runs = {}
        if y < height:
            row = pixels[y * width * 3:(y + 1) * width * 3]
            x = 0
            while x < width:
                color = row[x * 3:x * 3 + 3]
                end = x + 1
                while end < width and row[end * 3:end * 3 + 3] == color:
                    end += 1
                key = color, x, end - x
                runs[key] = active.pop(key, y)
                x = end
        for (color, x, w), start in active.items():
            paths.setdefault(color, []).append(f"M{x} {start}h{w}v{y-start}h-{w}z")
        active = runs
    header = (f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" '
              f'viewBox="0 0 {width} {height}" shape-rendering="crispEdges">')
    lines = [header, "<title>Glyphloom shelf and skyline comparison</title>"]
    for color, commands in sorted(paths.items()):
        for i in range(0, len(commands), 32):
            path = "".join(commands[i:i + 32])
            lines.append(f'<path fill="#{color.hex()}" d="{path}"/>')
    return ("\n".join(lines) + "\n</svg>\n").encode("ascii")


if __name__ == "__main__":
    if len(sys.argv) != 3 or Path(sys.argv[2]).suffix not in (".png", ".svg"):
        sys.exit("usage: python3 tools/preview.py INPUT.ppm OUTPUT.png|OUTPUT.svg")
    encode = svg if Path(sys.argv[2]).suffix == ".svg" else png
    data = encode(Path(sys.argv[1]).read_bytes())
    with Path(sys.argv[2]).open("xb") as output:
        output.write(data)
