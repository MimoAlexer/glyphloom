"""Compare CLI rendering with direct sparse composition of the input masks."""
from pathlib import Path
import random
import subprocess
import sys
from tempfile import TemporaryDirectory


def draw(text, glyphs, scale, height, baseline):
    # Work in unbounded signed coordinates, without using the packed page.
    # Read out the resulting bounding rectangle at the requested zoom.
    sparse = {}
    xbounds, ybounds = [0], [0]
    for row, line in enumerate(text.split("\n")):
        ybounds.append((row + 1) * height)
        x = 0
        for char in line:
            advance, left, top, samples = glyphs[char]
            for v, values in enumerate(samples):
                for u, sample in enumerate(values):
                    dx, dy = x + left + u, row * height + baseline - top + v
                    xbounds.extend((dx, dx + 1))
                    ybounds.extend((dy, dy + 1))
                    sparse[dx, dy] = max(sparse.get((dx, dy), 0), sample)
            x += advance
        xbounds.append(x)
    x0, y0 = min(xbounds), min(ybounds)
    w = max(1, max(xbounds) - x0) * scale
    h = (max(ybounds) - y0) * scale
    raster = bytes(sparse.get((x0 + x // scale, y0 + y // scale), 0)
                   for y in range(h) for x in range(w))
    return f"P5\n{w} {h}\n255\n".encode() + raster


def main(binary):
    rng = random.Random(18429)
    symbols = "AgXé→💡"
    tests = 0
    with TemporaryDirectory(prefix="glyphloom-render-") as folder:
        root = Path(folder)
        for i in range(16):
            height = rng.randint(3, 10)
            baseline = rng.randint(0, height)
            glyphs, lines = {}, []
            for j, symbol in enumerate(symbols):
                w, h = rng.randint(1, 6), rng.randint(1, 8)
                advance, left, top = rng.randint(0, 5), rng.randint(-4, 4), rng.randint(-3, 9)
                samples = [bytes(rng.randrange(256) for _ in range(w)) for _ in range(h)]
                glyphs[symbol] = (advance, left, top, samples)
                name = f"char{j}.pgm"
                (root / name).write_bytes(f"P5\n{w} {h}\n255\n".encode() + b"".join(samples))
                lines.append(f"U+{ord(symbol):04X}\t{advance}\t{left}\t{top}\t{name}\n")
            manifest = root / "input.tsv"
            manifest.write_text("glyphloom-source\t1\nline_height\tbaseline\tcount\n"
                                f"{height}\t{baseline}\t{len(lines)}\n"
                                "codepoint\tadvance\tleft\ttop\tfile\n" + "".join(lines),
                                encoding="ascii")
            page = root / f"page-{i}"
            subprocess.run([binary, "pack", manifest, page, "--width", "17",
                            "--padding", str(i % 3), "--method", ("skyline", "shelf")[i % 2]],
                           check=True, stdout=subprocess.DEVNULL, timeout=15)
            for scale in range(1, 5):
                text = "".join(rng.choice(symbols + "\n\n") for _ in range(17))
                expected = draw(text, glyphs, scale, height, baseline)
                output = root / f"render-{i}-{scale}.pgm"
                subprocess.run([binary, "render", page, output, "--text", text, "--scale", str(scale)],
                               check=True, stdout=subprocess.DEVNULL, timeout=15)
                if output.read_bytes() != expected:
                    raise AssertionError(f"font {i}, scale {scale}, text {text!r}")
                tests += 1
    print(f"Render reference passed {tests} randomized multiline images")


if __name__ == "__main__":
    main(Path(sys.argv[1]).resolve())
