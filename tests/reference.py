"""Independent CLI oracle. Run with python3 tests/reference.py build/glyphloom."""

import random
import re
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory


def cases():
    # (width, padding, bitmap sizes), deliberately in codepoint order.
    yield 12, 0, [(7, 5), (3, 5), (4, 6)]            # skyline wins 10 vs 11
    yield 12, 0, [(6, 4), (1, 9), (7, 6), (6, 6)]    # shelf wins 15 vs 16
    yield 12, 0, [(8, 3), (4, 7), (5, 5), (9, 2)]    # cavity beats leftmost
    yield 12, 0, [(1, 1), (3, 1), (10, 1)]           # tie, distinct layouts
    yield 11, 2, [(7, 3)]                            # exact fit including border
    yield 15, 1, [(3, 4)] * 11                       # codepoint tie-break
    rng = random.Random(7246)
    for p in range(4):
        for n in (2, 4, 7, 12, 18, 24):
            width = rng.randint(2 * p + 4, 32)
            yield width, p, [
                (rng.randint(1, min(width - 2 * p, 12)), rng.randint(1, 12))
                for _ in range(n)
            ]


def layout(width, pad, sizes, method):
    """Brute force every horizontal window, without a sliding maximum."""
    boxes = {}
    edge = [0] * width
    x = y = 0
    for i, (w, h) in sorted(enumerate(sizes), key=lambda g: (-g[1][1], -g[1][0], g[0])):
        span = w + 2 * pad
        if method == "skyline":
            def score(start):
                window = edge[start:start + span]
                base = max(window)
                return base, sum(base - v for v in window), start

            y, _, x = min(map(score, range(width - span + 1)))
        elif x + span > width:
            x, y = 0, max(edge)

        boxes[i] = (x + pad, y + pad, w, h)
        edge[x:x + span] = [y + h + 2 * pad] * span
        x += span
    return max(edge), boxes


def fixtures(root, sizes):
    header = ("glyphloom-source\t1\nline_height\tbaseline\tcount\n"
              f"24\t18\t{len(sizes)}\ncodepoint\tadvance\tleft\ttop\tfile\n")
    order = list(range(len(sizes)))
    random.Random(530 + len(sizes)).shuffle(order)
    if order == sorted(order):
        order.reverse()

    pixels = []
    rows = []
    for i, (w, h) in enumerate(sizes):
        # Include NUL, newline, '#' and space at the *start* of binary rasters.
        first = (0, 10, 35, 32)[i % 4]
        data = bytes([first]) + bytes((i * 67 + j * 29) % 256 for j in range(1, w * h))
        (root / f"{i}.pgm").write_bytes(f"P5\n{w} {h}\n255\n".encode() + data)
        pixels.append(data)
        rows.append(f"U+{65+i:04X}\t{w+1}\t0\t12\t{i}.pgm\n")
    for name, ids in (("ordered.tsv", range(len(sizes))), ("shuffled.tsv", order)):
        (root / name).write_text(header + "".join(rows[i] for i in ids), encoding="ascii")
    return pixels


def expected(width, placement, pixels):
    height, boxes = placement
    page = bytearray(width * height)
    entries = []
    for i, data in enumerate(pixels):
        x, y, w, h = boxes[i]
        entries.append(f"U+{65+i:04X}\t{x}\t{y}\t{w}\t{h}\t{w+1}\t0\t12")
        for row in range(h):
            start = (y + row) * width + x
            page[start:start + w] = data[row * w:(row + 1) * w]
    return entries, page


def check(binary, root, width, pad, sizes):
    pixels = fixtures(root, sizes)
    results = {name: layout(width, pad, sizes, name) for name in ("skyline", "shelf")}
    results["auto"] = min(results.values(), key=lambda pair: pair[0])  # stable, skyline first
    for method, placement in results.items():
        label = f"{method} width={width}, pad={pad}, sizes={sizes}"
        height = placement[0]
        entries, page = expected(width, placement, pixels)
        snapshots = []
        for order in ("ordered", "shuffled"):
            out = root / f"{method}-{order}"
            command = [binary, "pack", root / f"{order}.tsv", out, "--width", str(width),
                       "--padding", str(pad), "--method", method]
            result = subprocess.run(command, capture_output=True, timeout=15)
            if result.returncode:
                raise AssertionError(f"{label} {order}: {result.stderr.decode(errors='replace')}")
            table = (out / "atlas.tsv").read_bytes()
            image = (out / "atlas.pgm").read_bytes()
            rows = table.decode("ascii").splitlines()[-len(sizes):]
            if rows != entries:
                raise AssertionError(f"{label} {order}\nexpected {entries}\nreceived {rows}")
            # Consume exactly one separator after maxval so a white-space pixel survives.
            match = re.match(rb"P5\s+(\d+)\s+(\d+)\s+255(?:\r\n|\s)", image)
            if not match or tuple(map(int, match.groups())) != (width, height):
                raise AssertionError(f"{label} {order}: expected P5 {width}x{height}, 255")
            if image[match.end():] != page:
                raise AssertionError(f"{label} {order}: raster or zero padding differs")
            snapshots.append((table, image))
        if snapshots[0] != snapshots[1]:
            raise AssertionError(f"{label}: output files depend on source row order")
    return 2 * len(results)


def main(binary):
    count = 0
    for width, pad, sizes in cases():
        with TemporaryDirectory(prefix="glyphloom-reference-") as temp:
            count += check(binary, Path(temp), width, pad, sizes)
    print(f"Reference oracle passed {count} CLI packs including shuffled inputs")


if __name__ == "__main__":
    main(Path(sys.argv[1]).resolve())
