# Glyphloom

A C++17 command-line tool for packing grayscale bitmap glyphs into one texture page. It writes an 8-bit PGM and a tab-separated glyph map, then reads them back to verify pixels, extract glyphs or render UTF-8 text. It has no runtime dependencies beyond the C++ standard library.

![The same 100 generated glyphs packed on a 128-pixel page. Shelf takes 134 rows and skyline takes 124.](docs/comparison.svg)

Both panels use the same magnification. Dim cells show bitmap extents, bright pixels show ink and black marks padding or free space. Glyphloom renders every label from the saved atlas. It uses original five-column pixel sketches, with no external fonts.

## Build and run

Use GNU Make and a C++17 compiler with `<filesystem>`. A direct compiler command is also included below. Python 3.9+ with its standard library is needed only for tests, the comparison sweep, source packaging and optional PNG or SVG conversion.

```sh
make -j2
build/glyphloom --help
build/glyphloom demo build/demo
cat build/demo/comparison.tsv
```

Open `build/demo/preview.ppm` in a Netpbm viewer, or make a PNG with `python3 tools/preview.py build/demo/preview.ppm build/preview.png`. Use an output name ending in `.svg` to reproduce the text-only comparison graphic above. The demo writes a generated font, two atlas directories, a two-line `render.pgm` and an extracted copy of the source font. It checks both layouts against the source and compares their rendered samples.

All output paths must be **new**, with an existing parent directory. Use another name for a second run. An I/O error can leave partial files in the new directory. No network, font installation or graphics device is required.

## Pack your first page

```sh
build/glyphloom generate build/font
build/glyphloom compare build/font/glyphs.tsv --width 128 --padding 1
build/glyphloom pack build/font/glyphs.tsv build/page --width 128 --padding 1 --method auto
build/glyphloom verify build/page --source build/font/glyphs.tsv
build/glyphloom render build/page build/hello.pgm --text 'Café → 42 ★' --scale 3
build/glyphloom unpack build/page build/restored
diff -r build/font build/restored
```

For an editable example, [examples/tiny](examples/tiny) has three tiny ASCII PGM images, including a blank space and a descender.

```sh
build/glyphloom pack examples/tiny/glyphs.tsv build/tiny --width 12 --padding 1
build/glyphloom render build/tiny build/tiny.pgm --text 'Ag gA' --scale 12
build/glyphloom verify build/tiny --source examples/tiny/glyphs.tsv
```

| Command | Behavior |
| --- | --- |
| `generate DIR [--scale N]` | Draw 95 printable ASCII glyphs and ° × é → ★. Default scale 2. |
| `pack SOURCE.tsv DIR` | Write `atlas.pgm` and `atlas.tsv`. Defaults are `--width 128 --padding 1 --method auto --max-height 16384`. |
| `compare SOURCE.tsv` | Print a TSV row per algorithm. Accepts `--width` and `--padding`. The `fits` column checks built-in page limits. |
| `verify DIR [--source SOURCE.tsv]` | Check page dimensions, codepoints, padded bounds, overlap, tight height and all blank space. Add the source to check every metric and glyph sample. |
| `render DIR OUT.pgm --text UTF8 [--scale N]` | Read a saved page and draw text. Default scale 1. Pass real newlines to draw multiple lines. |
| `unpack DIR NEW_DIR` | Extract a source manifest and canonical P5 bitmaps. |
| `demo DIR` | Run the two-packer comparison, round trip and renderer demo above. |

Pass options after positional arguments. Scales are integers 1–16. Exit codes are 0 for success, 1 for data, file or packing errors and 2 for invalid arguments. Use `--help` or `--version` at the top level.

## What does the packer save?

These are exact page sizes for the 100 generated glyphs at scale 2, with one pixel of padding on **each side**. The page width is fixed. Height is cropped to the last padded row. The metric is uncompressed one-byte texels, excluding headers and metadata.

| Width | Shelf height | Skyline height | Automatic choice | Fewer texels than shelf |
| ---: | ---: | ---: | --- | ---: |
| 48 | 334 | 346 | Shelf | 0.00% |
| 64 | 264 | 264 | Skyline | 0.00% |
| 96 | 172 | 168 | Skyline | 2.33% |
| 128 | 134 | 124 | Skyline | 7.46% |
| 192 | 92 | 86 | Skyline | 6.52% |
| 256 | 72 | 64 | Skyline | 11.11% |

At width 128, the two layouts use 17,152 and 15,872 texels. The 10,729 bitmap texels include all zero samples inside each box. Reserving padding brings the total to 15,277 texels, or 89.07% and 96.25% of each page. The `bitmap_pct` and `padded_pct` columns report these two area ratios. Neither measures visible ink.

[All 18 cases](examples/sweep.tsv) cover padding 0, 1 and 2. Each row checks the automatic choice by packing and verifying a real page. Skyline wins 14, shelf wins 3, and 1 ties. Reproduce the measurements with the following commands.

```sh
python3 tools/sweep.py build/glyphloom > build/sweep.tsv
diff examples/sweep.tsv build/sweep.tsv
```

### Placement rules

1. Sort by descending bitmap height, descending width and ascending Unicode scalar. Add `2p` to both dimensions. No rotation, trimming, deduplication or randomness occurs during packing.
2. **Shelf** uses next-fit decreasing height. Start a new row when the next padded glyph would run past the right edge.
3. **Skyline** records one occupied height per column. For every legal horizontal position compute support `y = max(window)` and trapped area `y × padded_width − sum(window)`. Choose the smallest tuple `(y, trapped area, x)`. A decreasing queue and a running sum scan all positions in linear time per glyph.
4. **Auto** tries both and chooses the shorter layout, favoring skyline for equal heights. It checks the height limit after comparing candidates. Output is always sorted by codepoint.

For `n` glyphs and width `W`, sorting takes `O(n log n)`. Placement adds `O(n)` for shelf or `O(nW)` for skyline. The skyline uses `O(W)` extra storage. Copying and validation use memory proportional to the page. Both algorithms are heuristics. A failed height limit does not prove the rectangles are impossible to pack.

## File format and renderer

See [the version 1 format](docs/format.md) for the precise schemas, limits and coordinate conventions. Each source record specifies a Unicode codepoint, advance, horizontal bearing, vertical bearing and local PGM filename. A rendered glyph uses `x = pen_x + left` and `y = line_y + baseline − top`. Then the pen moves by `advance`. The renderer preserves negative bearings, trailing spaces and descenders and takes the maximum sample where glyphs overlap.

This tool handles single-channel coverage maps and one page. It provides simple left-to-right layout without shaping, kerning, bidirectional reordering or fallback. Unknown codepoints produce an error. Zero-filled gutters can isolate nearest or linear samples at the base level. Mipmaps and edge extrusion are outside the format.

## Verification and development

```sh
make test
# Optional on Linux with GCC's AddressSanitizer and UndefinedBehaviorSanitizer
make sanitize
```

The native tests check boundary cases plus 600 round trips on 300 generated fonts. The CLI suite covers malformed inputs, output preservation, exact samples, matched documentation and the 18-case sweep. An independent Python implementation computes every skyline window by brute force and compares 180 actual packs, including shuffled manifests, to expected page bytes and coordinates. A second reference draws directly from source masks and checks 64 randomized, multiline renders with signed bearings and overlapping glyphs.

If a traced container blocks LeakSanitizer, use `ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 make sanitize` for address and undefined-behavior checks only. On a normal Linux host the default target leaves leak checks enabled.

`make archive` runs the tests and packages an explicit list of release files under `build/`. It fixes ZIP timestamps and permissions, verifies every extracted member against its source and prints the SHA-256 digest. Choose another output with `python3 tools/archive.py new-name.zip` if the default file already exists.

To compile directly without Make, run `c++ -std=c++17 -O2 -Iinclude src/*.cpp -o glyphloom`. Substitute `./glyphloom` for `build/glyphloom` and create an empty `build` directory for the examples. The normal build uses `build/` for generated files. `make clean` removes that directory, including any examples inside it.
