# Glyphloom file format, version 1

A font directory contains a source manifest (by convention `glyphs.tsv`) and its bitmap files. A packed page consists of `atlas.tsv` and `atlas.pgm` in one directory. Binary samples represent coverage from 0 (clear) to 255 (solid). Everything uses integer pixel units. There is no embedded font or platform-dependent structure.

## Source manifest

The first four lines identify the version, name the font-level fields, give their values and name the record fields. The remaining lines are glyphs. Use a single tab between fields and either LF or CRLF between rows. Do not include a BOM, blank lines or comments in the TSV. Header labels are literal. The last newline is optional.

```text
glyphloom-source	1
line_height	baseline	count
8	6	3
codepoint	advance	left	top	file
U+0020	2	0	0	space.pgm
U+0041	4	0	5	A.pgm
U+0067	4	0	4	g.pgm
```

- `line_height` is the distance between adjacent baselines. `baseline` is the distance down from the line top to its baseline, from zero through `line_height` inclusive.
- `count` must equal the number of records. Input order has no effect. Each codepoint must be unique. Use `U+` and 4–6 hex digits for a Unicode scalar, excluding surrogate codepoints.
- `advance` moves the pen right. It can be zero, even for visible glyphs. `left` is the signed offset rightward from the current pen. `top` is the signed distance **upward** from the baseline to the top of the bitmap. Overhangs outside the line box are allowed.
- `file` is a regular bitmap file beside the manifest. Use only a basename. Directory components, symbolic links, forward and backslashes, and colons are rejected.
- A space can use a 1×1 zero sample with positive advance. This keeps every rectangle nonempty.

## Atlas map

For the source above packed at width 12 with one pixel of padding and the default algorithm, the complete map is as follows.

```text
glyphloom-atlas	1
width	height	padding	line_height	baseline	method	count
12	10	1	8	6	skyline	3
codepoint	x	y	width	height	advance	left	top
U+0020	6	8	1	1	2	0	0
U+0041	6	1	3	5	4	0	5
U+0067	1	1	3	6	4	0	4
```

The header matches the actual image dimensions. `method` stores the algorithm used (`skyline` or `shelf`). Rows must be strictly ascending by codepoint. A record’s `x, y` specify its **content** origin, counted right and down from the image’s upper left. The content rectangle is half-open, `[x,x+w) × [y,y+h)`. The reserved rectangle expands by `p` on all four sides, including at page edges. Adjacent glyphs have at least `2p` clear pixels along their separating axis. All padding and unallocated samples must be zero. The last reserved row is the last row of the image.

For a normalized texture with the same orientation, sample the center of content pixel `(i,j)` at `((x+i+0.5)/page_width, (y+j+0.5)/page_height)`. Account for a flipped vertical axis in your texture loader if necessary.

## Grayscale image files

- Input supports one Netpbm P2 (ASCII) or P5 (binary) image with a maxval of 255. Headers can contain whitespace and `#` comments between tokens. P2 sample values must be decimal integers in 0–255.
- For P5, put one whitespace separator after 255. CRLF counts as one separator. The next `width × height` bytes are samples in row-major order with no row padding or trailing bytes. For an unambiguous first sample, use LF as the header terminator.
- Output uses `P5`, LF, `width height`, LF, `255`, LF, then raw samples. Unpacking writes canonical `g-XXXX.pgm` names. It retains pixels and metrics. Source comments, filenames, row order and P2 formatting are discarded.
- The optional comparison sheet is P6 RGB with maxval 255. It is a visualization. The renderer consumes the PGM and TSV pair.

## Rendering and verification

`render` treats LF and CRLF in UTF-8 input as line breaks. Each new line resets the pen to zero and moves down by `line_height`. Width includes the furthest pen advance and the full extent of every bitmap. Height includes all line boxes and any overhangs. The background starts at zero. Overlapping samples use the maximum, followed by integer nearest-neighbor magnification. Missing glyphs and malformed UTF-8 are errors.

`verify` checks the stored geometry, declared page size, record count, metrics ranges, padding, free space and unique sorted codes. It does not infer the intended contents of a glyph or rerun the named packer. Supply `--source` to compare the original metrics and bitmap samples, including zeros, with the page.

## Limits

| Quantity | Range |
| --- | --- |
| Count | 1–4,096 glyphs |
| Side length, line height | 1–16,384 pixels |
| Padding per side | 0–1,024 pixels |
| Advance | 0–16,384 pixels |
| Left and top | −16,384 to 16,384 pixels |
| Total source samples | Up to 67,108,864 |
| Each atlas or rendered image | Up to 67,108,864 samples |
| TSV size and individual line | Up to 4 MiB and 4,096 bytes |
| Render input | 1–65,536 UTF-8 bytes |
| Scaled samples composited | Up to 268,435,456, including overlapping draws |

The compiler and OS may impose lower argument or path limits. Decimal fields do not take a leading plus sign. Requested `--max-height` restricts packing only. The comparison command reports the theoretical layouts and whether they fit the built-in side and area limits.
