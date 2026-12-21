#!/usr/bin/env python3
# Build a plain AmigaOS 3.2 system the way Install3.2's Installer script does it
# (new install, English, A1200 modules, GlowIcons, backdrops, American keymap,
# no printer drivers, no MMULibs). Paths follow the script's copyfiles steps.
import os, shutil, sys, fnmatch, re
X, T = sys.argv[1], sys.argv[2]
def D(disk, *p): return os.path.join(X, disk, disk, *p)
def find(parent, name):            # case-insensitive child lookup (AmigaDOS is)
    if os.path.isdir(parent):
        for n in os.listdir(parent):
            if n.lower() == name.lower(): return os.path.join(parent, n)
    return os.path.join(parent, name)
def tpath(rel):
    p = T
    for part in rel.split('/'):
        if part: p = find(p, part)
    return p
# Amiga protection bits, dates and comments from xdftool's .xdfmeta files,
# written as FS-UAE .uaem files so every file keeps them (p, s, e...)
META = {}
for disk in os.listdir(X):
    mf = os.path.join(X, disk, disk + ".xdfmeta")
    if not os.path.exists(mf): continue
    for line in open(mf, encoding="latin-1").read().splitlines()[1:]:
        path, rest = line.split(":", 1)
        prot, date, comment = (rest.split(",", 2) + ["", ""])[:3]
        META[os.path.join(X, disk, disk, path)] = (prot, date, comment)
def uaem(src, dst):
    m = META.get(src)
    if not m: return
    prot, date, comment = m
    flags = "".join(c if c in prot else "-" for c in "hsparwed")
    d, t = date.split(" ")
    dd, mm, yy = d.split(".")
    with open(dst + ".uaem", "w", encoding="latin-1") as fh:
        fh.write("%s %s-%s-%s %s %s\n" % (flags, yy, mm, dd, t, comment))
def cp(src, dst):                  # copy file or tree, merging, case-insensitive
    uaem(src, dst)
    if os.path.isdir(src):
        os.makedirs(dst, exist_ok=True)
        for n in os.listdir(src):
            if n.endswith('.xdfmeta'): continue
            cp(os.path.join(src, n), find(dst, n))
    else:
        os.makedirs(os.path.dirname(dst), exist_ok=True); shutil.copy2(src, dst)
def copyfiles(src, dstrel, include=None, exclude=()):
    dst = tpath(dstrel)
    if os.path.isfile(src): cp(src, find(dst, os.path.basename(src))); return
    for n in os.listdir(src):
        if n.endswith('.xdfmeta'): continue
        if include and not re.fullmatch(include, n, re.I): continue
        if any(n.lower() == e.lower() for e in exclude): continue
        cp(os.path.join(src, n), find(dst, n))
for d in ["Prefs/Env-Archive/Sys", "Prefs/Env-Archive/Versions", "Prefs/Presets/Backdrops", "Prefs/Presets/Pointers",
          "Fonts", "Expansion", "WBStartup", "Locale/Catalogs", "Locale/Languages", "Locale/Countries", "Locale/Help",
          "Classes/Gadgets", "Classes/DataTypes", "Classes/Images", "Devs/Monitors", "Devs/DataTypes", "Devs/DOSDrivers",
          "Devs/Printers", "Devs/Keymaps", "Storage/DOSDrivers", "Storage/Printers", "Storage/Monitors", "Storage/Keymaps",
          "Storage/DataTypes", "Libs", "Tools", "System"]:
    os.makedirs(tpath(d), exist_ok=True)
I = "Install3.2"
copyfiles(D(I, "HDTools"), "Tools", include=r"(hd|bru).*")
copyfiles(D(I, "Installer"), "System")
copyfiles(D(I, "Libs", "workbench.library"), "Libs")
copyfiles(D(I, "Libs", "icon.library"), "Libs")
copyfiles(D("Workbench3.2"), "", exclude=("Locale", "Disk.info"))
copyfiles(D("DiskDoctor", "C", "DAControl"), "C")
copyfiles(D("DiskDoctor", "C", "DiskDoctor"), "C")
copyfiles(D("DiskDoctor", "Devs", "trackfile.device"), "Devs")
copyfiles(D("Locale", "Countries"), "Locale/Countries")               # DOLOCALE, English
copyfiles(D("Extras3.2"), "", exclude=("Disk.info", "S"))
copyfiles(D("Extras3.2", "S"), "S")                                    # user-startup too: new install
copyfiles(D("Classes3.2"), "", exclude=("Disk.info",))
copyfiles(D("Fonts"), "Fonts", exclude=("Disk.info",))
St = "Storage3.2"
copyfiles(D(St), "Storage", include=r"(DataTypes|DOSDrivers|KeyMaps|Monitors|Printers)\.info")
copyfiles(D(St, "Classes", "DataTypes"), "Classes/DataTypes")
copyfiles(D(St, "C"), "C")
copyfiles(D(St, "DefIcons"), "Prefs/Env-Archive/Sys", include=r".*\.info")
copyfiles(D(St, "Presets", "Pointers"), "Prefs/Presets/Pointers")
copyfiles(D(St, "Monitors"), "Storage/Monitors")
copyfiles(D(St, "DOSDrivers"), "Storage/DOSDrivers")
copyfiles(D(St, "WBStartup"), "WBStartup")
copyfiles(D(St, "Env-Archive", "deficons.prefs"), "Prefs/Env-Archive")
copyfiles(D(St, "Env-Archive", "Pointer.prefs"), "Prefs/Env-Archive/Sys")
copyfiles(D(St, "Keymaps"), "Devs/Keymaps", include=r"usa[03].*")
copyfiles(D(St, "LIBS"), "Libs")
copyfiles(D("Backdrops3.2"), "Prefs/Presets/Backdrops", exclude=("Disk.info",))
copyfiles(D("GlowIcons3.2"), "")
tc = tpath("Trashcan.info")
if os.path.exists(tc): os.remove(tc)
if os.path.exists(tc + ".uaem"): os.remove(tc + ".uaem")
M = "ModulesA1200_3.2"
copyfiles(D(M, "DEVS"), "Devs"); copyfiles(D(M, "L"), "L"); copyfiles(D(M, "LIBS"), "Libs")
copyfiles(D(I, "Update", "Startup-HardDrive"), "S")
os.replace(tpath("S/Startup-HardDrive"), tpath("S/Startup-Sequence"))
os.replace(tpath("S/Startup-HardDrive") + ".uaem", tpath("S/Startup-Sequence") + ".uaem")
copyfiles(D(I, "Update", "Release"), "Prefs/Env-Archive/Versions")
for n in ("PAL", "PAL.info"):                                          # 50 Hz machine
    s = tpath("Storage/Monitors/" + n)
    if os.path.exists(s):
        os.replace(s, os.path.join(tpath("Devs/Monitors"), n))
        if os.path.exists(s + ".uaem"): os.replace(s + ".uaem", os.path.join(tpath("Devs/Monitors"), n) + ".uaem")
