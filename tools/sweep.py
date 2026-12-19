"""Compare layouts on the same generated font using only the CLI."""
import csv
import io
from pathlib import Path
import subprocess
import sys
import tempfile


def run(binary, *args):
    return subprocess.run([binary, *args], check=True, text=True, stdout=subprocess.PIPE).stdout


def sweep(binary):
    with tempfile.TemporaryDirectory(prefix="glyphloom-sweep-") as tmp:
        source = Path(tmp) / "font"
        run(binary, "generate", source)
        writer = csv.writer(sys.stdout, delimiter="\t", lineterminator="\n")
        writer.writerow(["width", "padding", "shelf_height", "skyline_height",
                         "shelf_texels", "skyline_texels", "auto", "auto_savings_pct"])
        for pad in (0, 1, 2):
            for width in (48, 64, 96, 128, 192, 256):
                flags = ["--width", str(width), "--padding", str(pad)]
                output = run(binary, "compare", source / "glyphs.tsv", *flags)
                shelf, skyline = csv.DictReader(io.StringIO(output), delimiter="\t")
                if (shelf["method"], skyline["method"]) != ("shelf", "skyline"):
                    raise RuntimeError("unexpected comparison order")
                a, b = int(shelf["texels"]), int(skyline["texels"])
                auto = "shelf" if a < b else "skyline"
                target = Path(tmp) / f"auto-{width}-{pad}"
                run(binary, "pack", source / "glyphs.tsv", target, *flags)
                run(binary, "verify", target, "--source", source / "glyphs.tsv")
                header = (target / "atlas.tsv").read_text().splitlines()[2].split("\t")
                if header[5] != auto or int(header[1]) * width != min(a, b):
                    raise RuntimeError(f"auto selection disagrees for {width}, {pad}")
                writer.writerow([width, pad, shelf["height"], skyline["height"], a, b, auto,
                                 f"{100 * (a - min(a, b)) / a:.2f}"])


if __name__ == "__main__":
    sweep(Path(sys.argv[1] if len(sys.argv) > 1 else "build/glyphloom").resolve())
