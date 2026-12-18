#!/usr/bin/env python3
"""
Generate Zorro's built-in 16x16 icons as C data (src/icons16.c) and a
preview PNG (docs/icons16.png).

Each icon is drawn with a small fixed palette; index 0 is transparent.
The C side stores every icon as horizontal runs (y, x0, x1, colour) so the
Amiga draws it with a handful of RectFill() calls in any screen depth.
"""
from PIL import Image, ImageDraw
import sys, os

PAL = [
    None,            # 0 transparent
    (0x3A, 0x3E, 0x46),  # 1 outline
    (0xFB, 0xFB, 0xFC),  # 2 white
    (0xD4, 0xD7, 0xDD),  # 3 light grey
    (0x4A, 0x90, 0xD9),  # 4 blue
    (0x2F, 0x6D, 0xB5),  # 5 dark blue
    (0x86, 0xBC, 0xEF),  # 6 light blue
    (0x4C, 0xAF, 0x50),  # 7 green
    (0xF5, 0x9E, 0x2B),  # 8 orange
    (0xE0, 0x43, 0x3C),  # 9 red
    (0x9C, 0x5C, 0xD4),  # 10 purple
    (0xF6, 0xC9, 0x3A),  # 11 yellow
    (0x26, 0xA6, 0x9A),  # 12 teal
    (0xA8, 0x74, 0x3E),  # 13 brown
    (0x22, 0x3A, 0x5E),  # 14 navy
    (0x8E, 0x93, 0x9C),  # 15 mid grey
    (0x23, 0x26, 0x2B),  # 16 near black
    (0xC9, 0x8E, 0x4E),  # 17 light brown
]

ICONS = {}


def icon(name):
    def deco(fn):
        im = Image.new("P", (16, 16), 0)
        im.putpalette(sum(((c or (0, 0, 0)) for c in PAL), ()))
        d = ImageDraw.Draw(im)
        fn(d)
        ICONS[name] = im
        return fn
    return deco


def page(d, fill=2, fold=3):
    # document with folded top-right corner
    d.polygon([(2, 0), (10, 0), (13, 3), (13, 15), (2, 15)], fill=fill, outline=1)
    d.polygon([(10, 0), (10, 3), (13, 3)], fill=fold, outline=1)


@icon("folder")
def _(d):
    d.rectangle((0, 2, 6, 4), fill=5, outline=5)
    d.rectangle((0, 4, 15, 14), fill=4, outline=5)
    d.line((1, 5, 14, 5), fill=6)


@icon("folder_link")
def _(d):
    d.rectangle((0, 2, 6, 4), fill=12, outline=12)
    d.rectangle((0, 4, 15, 14), fill=12, outline=1)
    d.line((1, 5, 14, 5), fill=2)
    d.line((5, 11, 10, 8), fill=2); d.line((8, 8, 10, 8), fill=2); d.line((10, 8, 10, 10), fill=2)


@icon("file")
def _(d):
    page(d)


@icon("text")
def _(d):
    page(d)
    for y in (5, 7, 9, 11, 13):
        d.line((4, y, 11 if y != 13 else 8, y), fill=15)


@icon("image")
def _(d):
    d.rectangle((0, 2, 15, 13), fill=6, outline=1)
    d.ellipse((10, 4, 12, 6), fill=11)
    d.polygon([(1, 12), (5, 7), (8, 10), (10, 8), (14, 12)], fill=7)


@icon("audio")
def _(d):
    page(d)
    d.rectangle((6, 11, 8, 13), fill=8)
    d.line((8, 5, 8, 12), fill=8); d.line((8, 5, 11, 6), fill=8); d.line((8, 6, 11, 7), fill=8)


@icon("video")
def _(d):
    d.rectangle((0, 3, 15, 13), fill=16, outline=1)
    for x in (2, 6, 10, 13):
        d.point((x, 4), fill=3); d.point((x, 12), fill=3)
    d.polygon([(6, 6), (6, 10), (10, 8)], fill=10)


@icon("archive")
def _(d):
    d.rectangle((1, 1, 14, 14), fill=17, outline=13)
    d.line((1, 4, 14, 4), fill=13)
    for y in range(5, 14, 2):
        d.point((7, y), fill=16); d.point((8, y + 1), fill=16)
    d.rectangle((6, 1, 9, 3), fill=11, outline=13)


@icon("disk")
def _(d):
    d.rectangle((1, 1, 14, 14), fill=14, outline=1)
    d.rectangle((4, 1, 11, 5), fill=3)
    d.rectangle((8, 2, 9, 4), fill=14)
    d.rectangle((3, 8, 12, 14), fill=2)
    d.line((4, 10, 11, 10), fill=15); d.line((4, 12, 9, 12), fill=15)


@icon("exec")
def _(d):
    d.rectangle((0, 1, 15, 14), fill=2, outline=1)
    d.rectangle((1, 2, 14, 4), fill=4)
    d.point((2, 3), fill=2); d.point((4, 3), fill=2)
    d.rectangle((3, 7, 7, 11), fill=8)
    d.line((9, 7, 12, 7), fill=15); d.line((9, 9, 12, 9), fill=15); d.line((9, 11, 11, 11), fill=15)


@icon("script")
def _(d):
    d.rectangle((0, 1, 15, 14), fill=16, outline=1)
    d.line((2, 5, 4, 7), fill=7); d.line((4, 7, 2, 9), fill=7)
    d.line((6, 10, 10, 10), fill=2)


@icon("library")
def _(d):
    # gear
    c = 12
    d.ellipse((3, 3, 12, 12), fill=c, outline=1)
    for (x, y) in ((7, 0), (7, 13), (0, 7), (13, 7), (2, 2), (12, 2), (2, 12), (12, 12)):
        d.rectangle((x, y, x + 2 if x in (0, 13) or y in (0, 13) else x + 1,
                     y + 2 if y in (0, 13) or x in (0, 13) else y + 1), fill=c)
    d.ellipse((6, 6, 9, 9), fill=2)


@icon("font")
def _(d):
    page(d)
    d.line((4, 13, 7, 5), fill=16); d.line((7, 5, 10, 13), fill=16)
    d.line((5, 10, 9, 10), fill=16)


@icon("document")
def _(d):
    page(d)
    d.rectangle((3, 4, 12, 6), fill=9)
    d.line((4, 9, 11, 9), fill=15); d.line((4, 11, 11, 11), fill=15); d.line((4, 13, 9, 13), fill=15)


@icon("info")
def _(d):
    d.ellipse((1, 1, 14, 14), fill=12, outline=1)
    d.rectangle((7, 4, 8, 5), fill=2)
    d.rectangle((7, 7, 8, 11), fill=2)


@icon("drive")
def _(d):
    d.rectangle((0, 4, 15, 12), fill=3, outline=1)
    d.line((1, 9, 14, 9), fill=15)
    d.rectangle((11, 10, 12, 11), fill=7)
    d.line((2, 11, 8, 11), fill=15)


@icon("ram")
def _(d):
    d.rectangle((2, 3, 13, 12), fill=16, outline=1)
    for x in range(3, 13, 2):
        d.line((x, 1, x, 2), fill=15); d.line((x, 13, x, 14), fill=15)
    d.rectangle((4, 5, 6, 7), fill=15)


@icon("floppy")
def _(d):
    d.rectangle((1, 1, 14, 14), fill=5, outline=1)
    d.rectangle((4, 1, 11, 5), fill=3)
    d.rectangle((8, 2, 9, 4), fill=5)
    d.rectangle((3, 8, 12, 14), fill=2)


@icon("network")
def _(d):
    d.ellipse((1, 1, 14, 14), fill=6, outline=5)
    d.line((1, 7, 14, 7), fill=5); d.line((7, 1, 7, 14), fill=5)
    d.arc((4, 1, 11, 14), 0, 360, fill=5)


@icon("home")
def _(d):
    d.polygon([(8, 1), (15, 8), (13, 8), (13, 14), (3, 14), (3, 8), (1, 8)], fill=4, outline=5)
    d.rectangle((7, 10, 9, 14), fill=2)


@icon("bookmark")
def _(d):
    d.polygon([(3, 1), (12, 1), (12, 15), (8, 11), (3, 15)], fill=9, outline=1)


# --- toolbar glyphs (dark, on transparent) ----------------------------
@icon("tb_back")
def _(d):
    d.polygon([(2, 8), (8, 2), (8, 6), (14, 6), (14, 10), (8, 10), (8, 14)], fill=1)


@icon("tb_forward")
def _(d):
    d.polygon([(14, 8), (8, 2), (8, 6), (2, 6), (2, 10), (8, 10), (8, 14)], fill=1)


@icon("tb_up")
def _(d):
    d.polygon([(8, 2), (14, 8), (10, 8), (10, 14), (6, 14), (6, 8), (2, 8)], fill=1)


@icon("tb_home")
def _(d):
    d.polygon([(8, 1), (15, 8), (13, 8), (13, 14), (3, 14), (3, 8), (1, 8)], fill=1)
    d.rectangle((7, 10, 9, 14), fill=0)


@icon("tb_refresh")
def _(d):
    d.arc((2, 2, 13, 13), 40, 340, fill=1, width=2)
    d.polygon([(10, 1), (15, 4), (10, 7)], fill=1)


@icon("tb_split")
def _(d):
    d.rectangle((1, 2, 14, 13), outline=1)
    d.rectangle((2, 3, 13, 12), outline=1)
    d.line((7, 2, 7, 13), fill=1); d.line((8, 2, 8, 13), fill=1)


@icon("tb_list")
def _(d):
    for y in (3, 7, 11):
        d.rectangle((1, y, 3, y + 2), fill=1)
        d.rectangle((5, y + 1, 14, y + 1), fill=1)


@icon("tb_grid")
def _(d):
    for y in (1, 9):
        for x in (1, 9):
            d.rectangle((x, y, x + 5, y + 5), fill=1)


@icon("tb_hidden")
def _(d):
    d.ellipse((1, 4, 14, 11), outline=1)
    d.ellipse((5, 5, 10, 10), fill=1)


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    names = list(ICONS)
    # preview
    prev = Image.new("RGB", (len(names) * 20, 40), (0xEE, 0xEE, 0xEE))
    for i, n in enumerate(names):
        im = ICONS[n].convert("RGBA")
        px = im.load()
        src = ICONS[n].load()
        for y in range(16):
            for x in range(16):
                if src[x, y] == 0:
                    px[x, y] = (0, 0, 0, 0)
        prev.paste(im, (i * 20 + 2, 2), im)
        big = im.resize((32, 32), Image.NEAREST)
    prev = prev.resize((prev.width * 3, prev.height * 3), Image.NEAREST)
    os.makedirs(os.path.join(root, "docs"), exist_ok=True)
    prev.save(os.path.join(root, "docs", "icons16.png"))

    out = []
    out.append("/* generated by tools/mkicons.py - do not edit */")
    out.append('#include "icons16.h"\n')
    out.append("const ULONG zicon_palette[ZI_PALETTE] = {")
    out.append("    " + ", ".join("0x%02X%02X%02X" % c if c else "0x000000" for c in PAL))
    out.append("};\n")
    runs_all, index = [], []
    for n in names:
        src = ICONS[n].load()
        start = len(runs_all)
        for y in range(16):
            x = 0
            while x < 16:
                c = src[x, y]
                if c == 0:
                    x += 1
                    continue
                x0 = x
                while x + 1 < 16 and src[x + 1, y] == c:
                    x += 1
                runs_all.append((y, x0, x, c))
                x += 1
        index.append((start, len(runs_all) - start))
    out.append("const struct ZIconRun zicon_runs[] = {")
    for r in runs_all:
        out.append("    {%d,%d,%d,%d}," % r)
    out.append("};\n")
    out.append("const struct ZIconDef zicon_defs[ZI_COUNT] = {")
    for (n, (s, c)) in zip(names, index):
        out.append("    { %d, %d }, /* %s */" % (s, c, n))
    out.append("};")
    open(os.path.join(root, "src", "icons16.c"), "w").write("\n".join(out) + "\n")

    h = []
    h.append("/* generated by tools/mkicons.py - do not edit */")
    h.append("#ifndef ZORRO_ICONS16_H\n#define ZORRO_ICONS16_H\n")
    h.append("#include <exec/types.h>\n")
    h.append("#define ZI_PALETTE %d\n" % len(PAL))
    h.append("struct ZIconRun { UBYTE y, x0, x1, c; };")
    h.append("struct ZIconDef { UWORD first, count; };\n")
    h.append("enum {")
    for n in names:
        h.append("    ZI_%s," % n.upper())
    h.append("    ZI_COUNT\n};\n")
    h.append("extern const ULONG zicon_palette[ZI_PALETTE];")
    h.append("extern const struct ZIconRun zicon_runs[];")
    h.append("extern const struct ZIconDef zicon_defs[ZI_COUNT];\n")
    h.append("#endif")
    open(os.path.join(root, "src", "icons16.h"), "w").write("\n".join(h) + "\n")
    print("icons:", len(names), "runs:", len(runs_all))


main()
