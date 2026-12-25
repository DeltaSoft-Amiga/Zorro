# Libraries in ZorroTheme

ZorroTheme reads Linux icon theme archives and draws their icons with
these libraries, each in its folder with its licence:

| folder  | library                         | licence           | used for        |
|---------|---------------------------------|-------------------|-----------------|
| zlib    | zlib 1.3.1 (inflate only)       | zlib              | .gz, .zip, PNG  |
| xz      | xz-embedded (decoder)           | 0BSD / public dom.| .xz             |
| bzip2   | bzip2 1.0.8 (decompress only)   | bzip2 (BSD-like)  | .bz2            |
| nanosvg | nanosvg + nanosvgrast           | zlib              | SVG icons       |

Zorro's changes, all in nanosvg/nanosvg.h and nanosvg/nanosvgrast.h, marked
"Zorro:":

- `color` and `currentColor` in fill, stroke and stop-color (KDE Breeze,
  Papirus);
- `clipPath` and `clip-path` (two nested clips at most), drawn as a coverage
  mask (GNOME Adwaita);
- the contents of `mask`, `filter`, `symbol`, `pattern` and `marker` are not
  drawn as shapes.
- a dashed line of more than 10,000 dashes is drawn solid (a damaged file kept
  the rasterizer busy for ever).
