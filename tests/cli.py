"""End-to-end tests against the native executable, using only Python's stdlib."""
import csv
import io
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest
import zlib

ROOT = Path(__file__).resolve().parents[1]
BINARY = Path(sys.argv.pop(1)).resolve() if len(sys.argv) > 1 else ROOT / "build/glyphloom"
TINY = ROOT / "examples/tiny/glyphs.tsv"
HEADER = ("glyphloom-source\t1\nline_height\tbaseline\tcount\n"
          "8\t6\t1\ncodepoint\tadvance\tleft\ttop\tfile\n")
GLYPH = "U+0041\t4\t0\t5\tmask.pgm\n"


def tree(root):
    return {p.relative_to(root): p.read_bytes() for p in root.rglob("*") if p.is_file()}


def pgm(path):
    magic, dimensions, maximum, raster = path.read_bytes().split(b"\n", 3)
    w, h = map(int, dimensions.split())
    if (magic, maximum, len(raster)) != (b"P5", b"255", w * h):
        raise AssertionError("invalid P5 output")
    return w, h, raster


class GlyphloomCLI(unittest.TestCase):
    def setUp(self):
        temp = TemporaryDirectory(prefix="glyphloom tests ")
        self.addCleanup(temp.cleanup)
        self.tmp = Path(temp.name)
        self.input = self.tmp / "source.tsv"
        self.mask = self.tmp / "mask.pgm"
        self.page = self.tmp / "my page"
        self.input.write_text(HEADER + GLYPH, encoding="ascii")
        self.mask.write_bytes(b"P5\n1 1\n255\n\xff")

    def cli(self, *args, code=0, contains=None):
        result = subprocess.run([BINARY, *args], cwd=self.tmp, timeout=20, capture_output=True)
        self.assertEqual(result.returncode, code, f"{args!r}\n{result.stderr!r}")
        if code:
            self.assertEqual(result.stdout, b"")
            self.assertTrue(result.stderr.startswith(b"glyphloom: "), result.stderr)
        else:
            self.assertEqual(result.stderr, b"")
        if contains is not None:
            self.assertIn(contains.encode(), result.stderr if code else result.stdout)
        return result.stdout.decode()

    def test_cli_usage_and_ranges(self):
        self.cli("--help", contains="--padding")
        self.cli("--version", contains="1.0.0")
        for args in [(), ("unknown",), ("unpack",), ("generate", "--scale", "3"),
                     ("render", self.page, "test.pgm"), ("verify", self.page, "--unknown", "0"),
                     ("demo", "out", "extra"), ("compare", self.input, "--width")]:
            with self.subTest(args=args):
                self.cli(*args, code=2)
        for args in [("--width", "3", "--width", "4"), ("--width", "16385"),
                     ("--width", "0"), ("--width", "42949672960"), ("--padding", "-1"),
                     ("--padding", "1x"), ("--padding", "1025"), ("--method", "random"),
                     ("--max-height", "0"), ("--max-height", "2.5")]:
            with self.subTest(args=args):
                self.cli("pack", self.input, self.page, *args, code=2)
        self.assertFalse(self.page.exists())

    def test_generated_roundtrip_and_both_packers(self):
        font = self.tmp / "font"
        self.cli("generate", font)
        self.assertEqual(len(tree(font)), 101)
        source = font / "glyphs.tsv"
        self.cli("pack", source, self.page, contains="100 glyphs, 128x124")
        self.cli("verify", self.page, "--source", source, contains="pixels and metrics")
        self.cli("unpack", self.page, "extract")
        self.assertEqual(tree(font), tree(self.tmp / "extract"))
        self.cli("pack", "extract/glyphs.tsv", "repack", "--method", "skyline")
        self.assertEqual(tree(self.page), tree(self.tmp / "repack"))
        self.cli("pack", source, "baseline", "--method", "shelf", contains="128x134")
        self.cli("verify", "baseline", "--source", source)
        for name in ("baseline", "repack"):
            self.cli("render", name, name + ".pgm", "--text", "Café → 42 ★\nxyz", "--scale", "3")
        self.assertEqual(pgm(self.tmp / "baseline.pgm"), pgm(self.tmp / "repack.pgm"))

    def test_demo_and_reproducible_files(self):
        self.cli("demo", "a")
        self.cli("demo", "b")
        self.assertEqual(tree(self.tmp / "a"), tree(self.tmp / "b"))
        demo = self.tmp / "a"
        self.assertEqual(tree(demo / "font"), tree(demo / "extracted"))
        self.assertEqual((demo / "comparison.tsv").read_text(),
                         self.cli("compare", demo / "font/glyphs.tsv"))
        data = (demo / "preview.ppm").read_bytes()
        header = b"P6\n1216 1032\n255\n"
        self.assertTrue(data.startswith(header))
        self.assertEqual(len(data), len(header) + 1216 * 1032 * 3)
        self.assertTrue(any(pgm(demo / "render.pgm")[2]))
        # Compare pixels instead of compressed PNG bytes across zlib versions.
        for ext in ("svg", "png"):
            subprocess.run([sys.executable, ROOT / "tools/preview.py", demo / "preview.ppm",
                            self.tmp / ("comparison." + ext)], check=True, timeout=20)
        self.assertEqual((ROOT / "docs/comparison.svg").read_bytes(),
                         (self.tmp / "comparison.svg").read_bytes())
        png = (self.tmp / "comparison.png").read_bytes()
        self.assertEqual(png[12:16], b"IHDR")
        self.assertEqual(png[37:41], b"IDAT")
        length = int.from_bytes(png[33:37], "big")
        raw = zlib.decompress(png[41:41 + length])
        stride = 1 + 3 * 1216
        self.assertEqual(len(raw), stride * 1032)
        self.assertFalse(any(raw[::stride]))
        self.assertEqual(b"".join(raw[i+1:i+stride] for i in range(0, len(raw), stride)),
                         data[len(header):])

    def test_documented_sweep(self):
        run = subprocess.run([sys.executable, ROOT / "tools/sweep.py", BINARY],
                             capture_output=True, text=True, check=True, timeout=40)
        self.assertEqual(run.stdout, (ROOT / "examples/sweep.tsv").read_text())
        self.assertEqual(run.stderr, "")

    def test_comparison_and_height_limit(self):
        self.cli("generate", "font")
        manifest = "font/glyphs.tsv"
        rows = list(csv.DictReader(io.StringIO(self.cli("compare", manifest)), delimiter="\t"))
        self.assertEqual([int(row["texels"]) for row in rows], [17152, 15872])
        self.assertEqual([row["padded_pct"] for row in rows], ["89.07", "96.25"])
        self.assertEqual([row["bitmap_texels"] for row in rows], ["10729"] * 2)
        self.cli("pack", manifest, self.page, "--max-height", "123", code=1, contains="height 124")
        self.assertFalse(self.page.exists())
        self.cli("pack", manifest, self.page, "--max-height", "124", contains="skyline")
        self.cli("pack", manifest, "narrow", "--width", "48", "--max-height", "334", contains="shelf")
        self.cli("pack", manifest, "tie", "--width", "64", contains="skyline")
        self.cli("pack", manifest, "too small", "--width", "11", code=1, contains="including padding")

    def test_tiny_ascii_and_binary(self):
        self.cli("pack", TINY, self.page, "--width", "12", contains="12x10")
        self.cli("verify", self.page, "--source", TINY)
        guide = (ROOT / "docs/format.md").read_text(encoding="utf-8")
        self.assertIn(TINY.read_text(), guide)
        self.assertIn((self.page / "atlas.tsv").read_text(), guide)
        self.cli("render", self.page, "tiny.pgm", "--text", "Ag ")
        w, h, samples = pgm(self.tmp / "tiny.pgm")
        self.assertEqual((w, h), (10, 8))
        rows = [list(samples[y*w:(y+1)*w]) for y in range(h)]
        self.assertEqual(rows[1][:3], [64, 255, 64])
        self.assertEqual(rows[-1][4:7], [255, 255, 0])
        self.assertFalse(any(samples[8::10]) or any(samples[9::10]))
        self.cli("unpack", self.page, "tiny-source")
        self.cli("pack", "tiny-source/glyphs.tsv", "tiny-page", "--width", "12")
        self.assertEqual(tree(self.page), tree(self.tmp / "tiny-page"))

    def test_first_raster_sample_and_crlf(self):
        self.input.write_bytes((HEADER + GLYPH).replace("\n", "\r\n").encode())
        for first in [0, 9, 10, 13, 32, 35, 128, 255]:
            payload = bytes([first, 255 - first])
            self.mask.write_bytes(b"P5\r\n# generated\r\n2 1\r\n255\r\n" + payload)
            out = self.tmp / f"case-{first}"
            self.cli("pack", self.input, out, "--width", "2", "--padding", "0")
            self.assertEqual(pgm(out / "atlas.pgm"), (2, 1, payload))

    def test_cr_only_pgm_comment(self):
        self.mask.write_bytes(b"P2\r# a comment\r1 1\r255\r222\r")
        self.cli("pack", self.input, self.page, "--width", "1", "--padding", "0")
        self.assertEqual(pgm(self.page / "atlas.pgm"), (1, 1, bytes([222])))

    @unittest.skipIf(sys.platform == "win32", "requires a POSIX read-only file descriptor")
    def test_failed_stdout(self):
        with self.input.open("rb") as sink:
            result = subprocess.run([BINARY, "compare", self.input], stdout=sink,
                                    stderr=subprocess.PIPE, timeout=20)
        self.assertEqual(result.returncode, 1)
        self.assertIn(b"standard output", result.stderr)

    def test_bad_pgm_inputs(self):
        for data in [b"", b"P6\n1 1\n255\n123", b"P2\n1 1\n1\n1", b"P5\n1 2\n255\n0",
                     b"P5\n1 1\n255\n00", b"P2\n1 1\n255\n256", b"P2\n1 1\n255\n-1",
                     b"P2 1 1 255 0 1", b"P2 16384 4097 255 0", b"P5 0 1 255\n",
                     b"P5 -1 1 255\n", b"P5 1 1 255", b"P2 42949672960 1 255\n1"]:
            with self.subTest(data=data):
                self.mask.write_bytes(data)
                self.cli("pack", self.input, self.page, code=1, contains="mask.pgm")
                self.assertFalse(self.page.exists())

    def test_bad_source_manifest(self):
        valid = HEADER + GLYPH
        for content in [valid.replace("source\t1", "source\t2"), valid.replace("8\t6", "8\t9"),
                        valid.replace("U+0041", "U+D800"), valid.replace("U+0041", "U+110000"),
                        valid.replace("U+0041", "A"), valid.replace("mask.pgm", "../mask.pgm"),
                        valid.replace("mask.pgm", "missing.pgm"), valid.replace("mask.pgm", "a\0b"),
                        valid.replace("\t4\t", "\t-2\t"), valid.replace("6\t1\n", "6\t0\n"),
                        valid.replace("6\t1\n", "6\t2\n") + GLYPH, valid + GLYPH, HEADER, ""]:
            with self.subTest(content=content):
                self.input.write_text(content, encoding="ascii")
                self.cli("pack", self.input, self.page, code=1)
                self.assertFalse(self.page.exists())

    def test_corrupt_manifest_geometry(self):
        self.cli("pack", TINY, self.page, "--width", "12")
        path = self.page / "atlas.tsv"
        original = path.read_text().splitlines()
        # Move A left by one. The bitmaps are disjoint but their gutters intersect.
        for line, field, value, message in [
                (5, 1, "5", "overlap"), (5, 1, "1", "overlap"), (5, 1, "0", "bounds"),
                (5, 2, "9", "bounds"), (5, 3, "0", "width"), (6, 1, "2147483647", "x"),
                (2, 0, "11", "dimensions"), (2, 5, "auto", "metadata"),
                (5, 0, "U+0020", "duplicate"), (2, 6, "2", "extra rows")]:
            with self.subTest(line=line, field=field, value=value):
                lines = list(original)
                cells = lines[line].split("\t")
                cells[field] = value
                lines[line] = "\t".join(cells)
                path.write_text("\n".join(lines) + "\n")
                self.cli("verify", self.page, code=1, contains=message)
                self.cli("render", self.page, "bad.pgm", "--text", "A", code=1)
                self.cli("unpack", self.page, "bad-font", code=1)

    def test_corrupt_pixels_and_source_metrics(self):
        self.cli("pack", self.input, self.page, "--width", "4")
        path = self.page / "atlas.pgm"
        data = path.read_bytes()
        for index in (0, 3, 11):
            changed = bytearray(data)
            changed[-12 + index] = 5
            path.write_bytes(changed)
            self.cli("verify", self.page, code=1, contains="padding")
        path.write_bytes(data.replace(b"\xff", b"\x01"))
        self.cli("verify", self.page)
        self.cli("verify", self.page, "--source", self.input, code=1, contains="pixels")
        path.write_bytes(data)
        self.input.write_text(HEADER + GLYPH.replace("\t4\t", "\t3\t"))
        self.cli("verify", self.page, "--source", self.input, code=1, contains="metrics")

    def test_existing_outputs_survive(self):
        self.cli("pack", self.input, self.page)
        snapshot = tree(self.page)
        for args in [("pack", self.input, self.page), ("demo", self.page),
                     ("generate", self.page), ("unpack", self.page, self.page),
                     ("render", self.page, self.page / "atlas.pgm", "--text", "A")]:
            self.cli(*args, code=1)
            self.assertEqual(tree(self.page), snapshot)

    def test_negative_bearing_zero_advance_and_empty_line(self):
        for offset in (1, 16384):
            self.input.write_text(HEADER.replace("8\t6", "1\t1") +
                                  f"U+0041\t0\t-{offset}\t1\tmask.pgm\n")
            out = self.tmp / f"left-{offset}"
            self.cli("pack", self.input, out, "--width", "1", "--padding", "0")
            self.cli("render", out, out / "A.pgm", "--text", "A")
            self.assertEqual(pgm(out / "A.pgm"), (offset, 1, b"\xff" + bytes(offset - 1)))
            self.cli("render", out, out / "blank.pgm", "--text", "\n")
            self.assertEqual(pgm(out / "blank.pgm"), (1, 2, b"\0\0"))

    def test_missing_glyph_and_render_limits(self):
        self.cli("pack", self.input, self.page)
        for text, reason in [("★", "U+2605"), ("A"*4097, "limits")]:
            self.cli("render", self.page, "oops.pgm", "--text", text, code=1, contains=reason)
            self.assertFalse((self.tmp / "oops.pgm").exists())
        self.cli("render", self.page, "oops.pgm", "--text", "A", "--scale", "17", code=2)


if __name__ == "__main__":
    unittest.main(verbosity=2)
