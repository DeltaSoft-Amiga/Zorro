#!/usr/bin/env python3
"""mkztheme.py - pack a Linux icon theme (KDE, GNOME, Cinnamon, XFCE...) into
one .ztheme file, which Zorro installs: View > Icon Theme > Install..., or a
double click on the file.

    mkztheme.py THEME [OUT.ztheme] [--name NAME] [--size 48]
    mkztheme.py --list

THEME is a theme installed on this computer (Papirus-Dark), a theme folder,
or an archive downloaded from store.kde.org, gnome-look.org... (.tar.gz,
.tar.xz, .tar.bz2, .zip); an archive with several themes gives one file for
each. Needs python3-pil, python3-gi and gir1.2-rsvg-2.0.

The file: "ZTP1", name (byte + text), licence (long + text), then for the
folders "" and "16": folder (byte + text) and a bundle of mktheme.py.
"""
import argparse, os, struct, subprocess, sys, tarfile, tempfile, zipfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mktheme


def licence(folder, name):
    """the theme's licence, from its folder or its Linux package"""
    d = os.path.realpath(folder)
    for up in range(3):
        for f in sorted(os.listdir(d)):
            p = os.path.join(d, f)
            if f.upper().startswith(("LICENSE", "LICENCE", "COPYING")) and os.path.isfile(p):
                return open(p, encoding="utf-8", errors="replace").read()
        if d in mktheme.SEARCH or os.path.dirname(d) in mktheme.SEARCH:
            break
        d = os.path.dirname(d)
    r = subprocess.run(["dpkg", "-S", os.path.join(folder, "index.theme")], capture_output=True, text=True)
    if r.returncode == 0:
        c = "/usr/share/doc/%s/copyright" % r.stdout.split(":")[0].split(",")[0]
        if os.path.isfile(c):
            return open(c, encoding="utf-8", errors="replace").read()
    print("  warning: no licence found for %s; look it up before you pass the file on" % name)
    return ""


def pack(theme, out, name, size):
    folder = mktheme.theme_dir(theme)
    if not folder:
        sys.exit("theme %s not found (--list shows the installed ones)" % theme)
    name = name or os.path.basename(os.path.realpath(folder) if not os.path.basename(folder) else folder)
    name = "".join(c for c in name if c not in '/:"*?#' and 32 <= ord(c) < 127)[:29].strip()
    out = out or name + ".ztheme"
    parts = []
    with tempfile.TemporaryDirectory() as t:
        for sub, s in (("", size), ("16", 16)):
            f = os.path.join(t, "b")
            n = mktheme.build(theme, s, f)
            if not n:
                sys.exit("%s has none of the icons Zorro uses" % theme)
            parts.append(bytes([len(sub)]) + sub.encode() + open(f, "rb").read())
    text = licence(folder, name)
    if text:
        text = "The %s icon theme, converted for Zorro (%dx%d and 16x16). Its licence:\n\n%s" % (name, size, size, text)
    raw = text.encode("latin-1", "replace")[:200000]
    with open(out, "wb") as o:
        o.write(b"ZTP1" + bytes([len(name)]) + name.encode() + struct.pack(">L", len(raw)) + raw + b"".join(parts))
    print("%s: %s, %d icons, %d KB" % (out, name, n, os.path.getsize(out) // 1024))


def unpack(path, to):
    if zipfile.is_zipfile(path):
        with zipfile.ZipFile(path) as z:
            z.extractall(to)            # drops absolute paths and ".."
    else:
        with tarfile.open(path) as t:
            # links that leave the folder are left out, not followed
            def safe(m, d):
                try:
                    return tarfile.data_filter(m, d)
                except tarfile.FilterError:
                    return None
            t.extractall(to, filter=safe)


def is_theme(d):
    f = os.path.join(d, "index.theme")
    return os.path.isfile(f) and "Directories" in open(f, encoding="utf-8", errors="replace").read()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("theme", nargs="?")
    ap.add_argument("out", nargs="?")
    ap.add_argument("--name")
    ap.add_argument("--size", type=int, default=48, choices=range(24, 129), metavar="24-128")
    ap.add_argument("--list", action="store_true")
    a = ap.parse_args()
    if a.list:
        for b in mktheme.SEARCH:
            for n in sorted(os.listdir(b)) if os.path.isdir(b) else []:
                if n != "hicolor" and is_theme(os.path.join(b, n)):
                    print(n)
        return
    if not a.theme:
        ap.error("which theme?")
    if os.path.isfile(a.theme):
        with tempfile.TemporaryDirectory() as t:
            unpack(a.theme, t)
            found = [d for d, _, _ in os.walk(t) if is_theme(d)]
            if not found:
                sys.exit("%s: no icon theme in it" % a.theme)
            # themes in one archive build on each other
            mktheme.SEARCH[:0] = sorted({os.path.dirname(d) for d in found})
            if len(found) > 1 and (a.out or a.name):
                sys.exit("%d themes in it: leave OUT and --name out" % len(found))
            for d in sorted(found):
                name = a.name or (os.path.basename(d) if d != t else os.path.basename(a.theme).split(".")[0])
                pack(d, a.out, name, a.size)
    else:
        pack(a.theme, a.out, a.name, a.size)


if __name__ == "__main__":
    main()
