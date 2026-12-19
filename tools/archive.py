"""Build and byte-check a reproducible source archive from the release files."""
from hashlib import sha256
from pathlib import Path
import sys
import zipfile

ROOT = Path(__file__).resolve().parents[1]
FOLDER = "glyphloom-1.0.0"
FILES = """
.gitattributes .gitignore Makefile README.md
docs/comparison.svg docs/format.md
examples/sweep.tsv examples/tiny/A.pgm examples/tiny/g.pgm
examples/tiny/glyphs.tsv examples/tiny/space.pgm
include/glyphloom.hpp
src/demo.cpp src/fixtures.cpp src/formats.cpp src/main.cpp src/packing.cpp src/renderer.cpp
tests/cli.py tests/core.cpp tests/reference.py tests/render_reference.py
tools/archive.py tools/preview.py tools/sweep.py
""".split()


def release(target):
    expected = {}
    for name in sorted(FILES):
        path = ROOT / name
        if not path.is_file() or path.is_symlink() or path.resolve() != path:
            raise ValueError(f"expected a local release file at {path}")
        expected[f"{FOLDER}/{name}"] = path.read_bytes()
    with zipfile.ZipFile(target, "x") as archive:
        for path, data in expected.items():
            info = zipfile.ZipInfo(path, date_time=(2026, 1, 1, 0, 0, 0))
            info.create_system = 3
            info.external_attr = 0o100644 << 16
            archive.writestr(info, data, compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)
    with zipfile.ZipFile(target) as check:
        if check.namelist() != list(expected) or check.testzip() is not None:
            raise RuntimeError("release directory or CRC check failed")
        for path, data in expected.items():
            if check.read(path) != data:
                raise RuntimeError(f"release differs from {path}")
    print(f"Verified {len(expected)} files in {target}")
    print(f"SHA-256 {sha256(target.read_bytes()).hexdigest()}")


if __name__ == "__main__":
    if len(sys.argv) > 2:
        sys.exit("usage: python3 tools/archive.py [NEW_FILE.zip]")
    destination = Path(sys.argv[1]) if len(sys.argv) == 2 else ROOT / "build" / (FOLDER + "-source.zip")
    release(destination)
