#!/usr/bin/env python3
"""mktheme.py - turn a freedesktop (GNOME, XFCE, Cinnamon, KDE...) icon theme
into a Zorro icon theme bundle.

    mktheme.py THEME SIZE OUT.ztb [--matte R,G,B] [--name NAME]

THEME is a theme name in /usr/share/icons (or ~/.icons) or a theme folder.
The bundle holds one 256-colour image (and a darker "selected" image) per
icon Zorro uses; on the Amiga, zmktheme writes them as .info files with
icon.library:

    zmktheme Zorro-Mint-Y-48.ztb PROGDIR:Themes/Mint-Y

PNG and SVG icons are read (SVG through librsvg). Edges that
are partly transparent are blended with the matte colour (the Workbench
grey by default), since Amiga icons have one transparent colour only.
"""
import argparse, configparser, io, os, struct, subprocess, sys
from PIL import Image

# what Zorro asks for: file name in the theme -> (Workbench type, names to try)
WBDISK, WBDRAWER, WBTOOL, WBPROJECT, WBGARBAGE = 1, 2, 3, 4, 5
ICONS = {
    "folder":            (WBDRAWER,  ["folder", "inode-directory"]),
    "folder-remote":     (WBDRAWER,  ["folder-remote", "network-server", "folder"]),
    "user-home":         (WBDRAWER,  ["user-home", "folder-home", "folder"]),
    "user-desktop":      (WBDRAWER,  ["user-desktop", "desktop", "folder"]),
    "user-trash":        (WBGARBAGE, ["user-trash", "user-trash-full", "trashcan_empty"]),
    "user-trash-full":   (WBGARBAGE, ["user-trash-full", "user-trash"]),
    "computer":          (WBDISK,    ["computer", "system", "drive-harddisk"]),
    "drive-harddisk":    (WBDISK,    ["drive-harddisk", "harddrive", "drive-harddisk-system"]),
    "drive-removable-media": (WBDISK, ["drive-removable-media", "drive-removable-media-usb", "media-removable", "drive-harddisk"]),
    "media-floppy":      (WBDISK,    ["media-floppy", "drive-removable-media", "drive-harddisk"]),
    "drive-optical":     (WBDISK,    ["drive-optical", "media-optical", "drive-harddisk"]),
    "media-memory":      (WBDISK,    ["media-memory", "drive-harddisk-solidstate", "drive-harddisk"]),
    "network-workgroup": (WBDISK,    ["network-workgroup", "network-server", "folder-remote"]),
    "text-x-generic":    (WBPROJECT, ["text-x-generic", "text-plain", "text-x-preview"]),
    "unknown":           (WBPROJECT, ["unknown", "application-octet-stream", "text-x-generic"]),
    "image-x-generic":   (WBPROJECT, ["image-x-generic", "image-png", "image"]),
    "audio-x-generic":   (WBPROJECT, ["audio-x-generic", "audio-mpeg", "audio"]),
    "video-x-generic":   (WBPROJECT, ["video-x-generic", "video-mp4", "video"]),
    "package-x-generic": (WBPROJECT, ["package-x-generic", "application-x-archive", "application-zip"]),
    "application-x-cd-image": (WBPROJECT, ["application-x-cd-image", "application-x-raw-disk-image", "media-optical", "package-x-generic"]),
    "application-x-executable": (WBTOOL, ["application-x-executable", "application-x-executable-script", "system-run", "exec"]),
    "text-x-script":     (WBPROJECT, ["text-x-script", "application-x-shellscript", "text-x-generic"]),
    "application-x-sharedlib": (WBPROJECT, ["application-x-sharedlib", "application-x-object", "unknown"]),
    "font-x-generic":    (WBPROJECT, ["font-x-generic", "application-x-font-ttf", "font"]),
    "x-office-document": (WBPROJECT, ["x-office-document", "application-pdf", "text-x-generic"]),
    "application-pdf":   (WBPROJECT, ["application-pdf", "x-office-document"]),
    "text-html":         (WBPROJECT, ["text-html", "text-x-generic"]),
}

SEARCH = [os.path.expanduser("~/.icons"), os.path.expanduser("~/.local/share/icons"),
          "/usr/share/icons", "/usr/share/pixmaps"]


def theme_dir(name):
    if os.path.isdir(name):
        return name
    for b in SEARCH:
        d = os.path.join(b, name)
        if os.path.isfile(os.path.join(d, "index.theme")):
            return d
    return None


class Theme:
    def __init__(self, path):
        self.path = path
        cp = configparser.ConfigParser(interpolation=None, strict=False)
        cp.read(os.path.join(path, "index.theme"), encoding="utf-8")
        it = cp["Icon Theme"] if cp.has_section("Icon Theme") else {}
        self.inherits = [s.strip() for s in it.get("Inherits", "").split(",") if s.strip()]
        self.dirs = []      # (subdir, nominal size, scale, scalable)
        for d in [s.strip() for s in (it.get("Directories", "") + "," + it.get("ScaledDirectories", "")).split(",") if s.strip()]:
            sec = cp[d] if cp.has_section(d) else {}
            size = int(sec.get("Size", "48"))
            scale = int(sec.get("Scale", "1"))
            kind = sec.get("Type", "Threshold")
            self.dirs.append((d, size, scale, kind == "Scalable"))

    def find(self, name, want):
        best = None
        for d, size, scale, scalable in self.dirs:
            for ext in (".png", ".svg"):
                f = os.path.join(self.path, d, name + ext)
                if not os.path.exists(f):
                    continue
                eff = size * scale
                if "symbolic" in d:
                    continue            # one-colour panel icons
                if scalable:
                    score = 1           # renders sharp at any size
                elif eff == want:
                    score = 0
                elif eff > want:
                    score = 2 + (eff - want) / 100.0
                else:
                    score = 10 + (want - eff)
                if scale > 1:
                    score += 0.5        # HiDPI copies of a smaller design
                if best is None or score < best[0]:
                    best = (score, f)
        return best[1] if best else None


def chain(name):
    """the theme and the ones it inherits from, then hicolor"""
    out, todo = [], [name]
    while todo:
        n = todo.pop(0)
        d = theme_dir(n)
        if not d or any(t.path == d for t in out):
            continue
        t = Theme(d)
        out.append(t)
        todo.extend(t.inherits)
    h = theme_dir("hicolor")
    if h and not any(t.path == h for t in out):
        out.append(Theme(h))
    return out


# SVG through librsvg (what GNOME itself uses), in the system's Python,
# which has the GObject bindings: python3-gi, gir1.2-rsvg-2.0
RSVG = r"""
import sys, gi
gi.require_version('Rsvg', '2.0')
from gi.repository import Rsvg
import cairo
path, size = sys.argv[1], int(sys.argv[2])
h = Rsvg.Handle.new_from_file(path)
s = cairo.ImageSurface(cairo.FORMAT_ARGB32, size, size)
c = cairo.Context(s)
vp = Rsvg.Rectangle()
vp.x = vp.y = 0
vp.width = vp.height = size
h.render_document(c, vp)
s.write_to_png(sys.stdout.buffer)
"""


def load(path, size):
    if path.endswith(".svg"):
        png = subprocess.run(["/usr/bin/python3", "-I", "-c", RSVG, path, str(size)],
                             check=True, capture_output=True).stdout
        im = Image.open(io.BytesIO(png))
    else:
        im = Image.open(path)
    im = im.convert("RGBA")
    if im.size != (size, size):
        im.thumbnail((size, size), Image.LANCZOS)
        c = Image.new("RGBA", (size, size), (0, 0, 0, 0))
        c.paste(im, ((size - im.width) // 2, (size - im.height) // 2))
        im = c
    return im


def to_indexed(im, matte):
    """256 colours: 0 transparent, 1..255 the picture (edges on the matte)"""
    w, h = im.size
    px = im.load()
    rgb = Image.new("RGB", (w, h), matte)
    mask = []
    rp = rgb.load()
    for y in range(h):
        for x in range(w):
            r, g, b, a = px[x, y]
            if a < 96:
                mask.append(False)
                continue
            mask.append(True)
            f = a / 255.0
            rp[x, y] = (int(r * f + matte[0] * (1 - f)), int(g * f + matte[1] * (1 - f)),
                        int(b * f + matte[2] * (1 - f)))
    q = rgb.quantize(colors=255, method=Image.MEDIANCUT, dither=Image.NONE)
    pal = q.getpalette()[:255 * 3]
    data = bytes((q.getpixel((i % w, i // w)) + 1) if mask[i] else 0 for i in range(w * h))
    used = max(data) + 1
    pal = [0, 0, 0] + pal[:(used - 1) * 3]
    return data, pal, used


def grey(im):
    """an icon in shades of one colour (the symbolic, panel style)"""
    sat = []
    px = im.tobytes()
    for i in range(0, len(px), 4):
        r, g, b, a = px[i:i + 4]
        if a > 128:
            sat.append(max(r, g, b) - min(r, g, b))
    return not sat or sum(sat) / len(sat) < 25


def selected(pal):
    """the selected look: darker and a little blue"""
    out = []
    for i in range(0, len(pal), 3):
        r, g, b = pal[i:i + 3]
        out += [int(r * 0.6), int(g * 0.6), min(255, int(b * 0.6) + 60)]
    return out


def build(theme, size, out, matte=(170, 170, 170), verbose=False):
    """write the bundle; returns the number of icons"""
    themes = chain(theme)
    if not themes:
        sys.exit("theme %s not found" % theme)
    entries = []
    for key, (wbtype, names) in ICONS.items():
        f = None
        for n in names:
            for t in themes:
                f = t.find(n, size)
                if f:
                    break
            if f:
                break
        if not f:
            if verbose:
                print("  missing: %s" % key)
            continue
        im = load(f, size)
        if size < 32 and grey(im):
            # some themes draw small places and devices in one colour, for
            # panels; the big coloured one, scaled down, fits Zorro better
            for n in names:
                g = None
                for t in themes:
                    g = t.find(n, 48)
                    if g:
                        break
                if g:
                    big = load(g, 48).resize((size, size), Image.LANCZOS)
                    if not grey(big):
                        im, f = big, g
                    break
        data, pal, n = to_indexed(im, matte)
        entries.append((key, wbtype, im.width, im.height, n, pal, data, selected(pal)))
        if verbose:
            print("  %-26s %s (%d colours)" % (key, os.path.relpath(f, "/usr/share/icons"), n))
    with open(out, "wb") as o:
        o.write(b"ZTB1" + struct.pack(">L", len(entries)))
        for key, wbtype, w, h, n, pal, data, pal2 in entries:
            k = key.encode()
            o.write(struct.pack(">B", len(k)) + k)
            o.write(struct.pack(">BHHH", wbtype, w, h, n))
            o.write(bytes(pal) + bytes(pal2) + data)
    return len(entries)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("theme")
    ap.add_argument("size", type=int)
    ap.add_argument("out")
    ap.add_argument("--matte", default="170,170,170")
    args = ap.parse_args()
    n = build(args.theme, args.size, args.out, tuple(int(v) for v in args.matte.split(",")), True)
    print("%s: %d icons" % (args.out, n))


if __name__ == "__main__":
    main()
