"""drag.py WORKERS - drag and drop with the mouse, and what became of the files"""
from desk import *
def pos(a, name, pane=0, grid=False):
    """where an entry is drawn: found by asking with clicks is slow, so by its row"""
    w = zwin(a); names = ["Drawer", "a.zip", "b.lha", "empty", "link", "man.guide", "pic.jpg", "pic.png", "readme.txt", "script"]
    if os.environ.get("FARM_68020"): return w["x"] + 185, w["y"] + 47 + 9 * names.index(name)       # 640 x 256
    return w["x"] + (250 if pane == 0 else 640), w["y"] + (68 if a.split else 54) + 17 * names.index(name) + (0)
def lst(a, d): return sorted(a.do("List %s LFORMAT %%n" % d).split())
def case(name, rx, act, check, split=False):
    def fn(a):
        a.split = split
        fresh(a, *rx); front(a); time.sleep(.5)
        a.shot(OUT + "/dr-%s-a.png" % name)
        act(a); time.sleep(2.2); a.shot(OUT + "/dr-%s-b.png" % name)
        ws = [w["t"] for w in a.wins() if w["t"] and not w["t"].endswith("- Zorro")]
        ok = check(a); q = quit_zorro(a)
        return "%s %s %s" % ("ok" if ok is True else "WRONG " + repr(ok), ws, q)
    return ("drag." + name, fn)
def dnd(src, dst, how=""): return lambda a: a.drag(*pos(a, *src), *(dst(a) if callable(dst) else pos(a, *dst)), how)
def has(d, *n): return lambda a: True if all(x in lst(a, d) for x in n) else lst(a, d)
def spot(x, y): return lambda a: (zwin(a)["x"] + x, zwin(a)["y"] + y)
two = ["CMD VIEWLIST", "CMD SPLITV", "GO RAM:z 0", "GO RAM:z/Drawer 1"]
CASES = [
    case("folder", ["CMD VIEWLIST", "SELECT readme.txt"], dnd(("readme.txt",), ("Drawer",)), lambda a: True if "readme.txt" in lst(a, "RAM:z/Drawer") and "readme.txt" in lst(a, "RAM:z") else (lst(a, "RAM:z"), lst(a, "RAM:z/Drawer"))),
    case("folder-shift", ["CMD VIEWLIST", "SELECT readme.txt"], dnd(("readme.txt",), ("Drawer",), "SHIFT"), lambda a: True if "readme.txt" in lst(a, "RAM:z/Drawer") and "readme.txt" not in lst(a, "RAM:z") else (lst(a, "RAM:z"), lst(a, "RAM:z/Drawer"))),
    case("shift-new", ["CMD VIEWLIST", "SELECT empty"], dnd(("pic.png",), ("Drawer",), "SHIFT"), lambda a: True if "pic.png" in lst(a, "RAM:z/Drawer") and "pic.png" not in lst(a, "RAM:z") else (lst(a, "RAM:z"), lst(a, "RAM:z/Drawer"))),
    case("shift-click", ["CMD VIEWLIST", "SELECT empty"], lambda a: (a.click(*pos(a, "pic.png"), "SHIFT"), a.click(*pos(a, "empty"), "SHIFT")), lambda a: (lambda t: True if "1 selected" in t and "pic.png" in t else t[-200:])(a.rx("STATUS", "SELECTED 1", "SELECTED 2"))),
    case("pane", two, dnd(("pic.png",), spot(700, 400)), has("RAM:z/Drawer", "pic.png"), True),
    case("place", ["CMD VIEWLIST"], dnd(("pic.jpg",), spot(60, 105)), has("Work:", "pic.jpg")),
    case("desktop", ["CMD VIEWLIST"], dnd(("pic.png",), lambda a: (700, 680)), lambda a: True if "pic.png" in lst(a, "RAM:z") else lst(a, "RAM:z")),
    case("trash", ["CMD VIEWLIST"], dnd(("script",), lambda a: (48, 515)), lambda a: True if "script" not in lst(a, "RAM:z") else lst(a, "RAM:z")),
    case("self", ["CMD VIEWLIST"], dnd(("Drawer",), ("Drawer",)), has("RAM:z", "Drawer", "readme.txt")),
    case("into-zip", ["CMD VIEWLIST"], dnd(("script",), ("a.zip",)), has("RAM:z", "script", "a.zip")),
    case("multi", ["CMD VIEWLIST", "SELECT empty", ], lambda a: (a.click(*pos(a, "pic.png"), "SHIFT"), a.drag(*pos(a, "pic.png"), *pos(a, "Drawer"))), lambda a: True if {"empty", "pic.png"} <= set(lst(a, "RAM:z/Drawer")) else lst(a, "RAM:z/Drawer")),
    case("band", ["CMD VIEWICONS"], lambda a: a.drag(zwin(a)["x"] + 800, zwin(a)["y"] + 300, zwin(a)["x"] + 240, zwin(a)["y"] + 50), lambda a: True),
    case("icon-folder", ["CMD VIEWICONS"], lambda a: a.drag(zwin(a)["x"] + 625, zwin(a)["y"] + 60, zwin(a)["x"] + 262, zwin(a)["y"] + 60), lambda a: True if len(lst(a, "RAM:z/Drawer")) == 3 else lst(a, "RAM:z/Drawer")),
    case("column", ["CMD VIEWLIST"], lambda a: a.drag(zwin(a)["x"] + 571, zwin(a)["y"] + 36, zwin(a)["x"] + 480, zwin(a)["y"] + 36), lambda a: True),
    case("splitter", two, lambda a: a.drag(zwin(a)["x"] + 577, zwin(a)["y"] + 270, zwin(a)["x"] + 400, zwin(a)["y"] + 270), lambda a: True, True),
    case("title", ["CMD VIEWLIST"], lambda a: a.drag(zwin(a)["x"] + 300, zwin(a)["y"] + 4, zwin(a)["x"] + 380, zwin(a)["y"] + 60), lambda a: True if zwin(a)["x"] == 240 else zwin(a)),
    case("size", ["CMD VIEWLIST"], lambda a: a.drag(zwin(a)["x"] + zwin(a)["w"] - 6, zwin(a)["y"] + zwin(a)["h"] - 4, zwin(a)["x"] + 420, zwin(a)["y"] + 300), lambda a: True if zwin(a)["w"] < 700 else zwin(a)),
    case("bookmark", ["CMD VIEWLIST", "SELECT Drawer"], dnd(("Drawer",), spot(60, 330)), lambda a: a.do("Type ENV:Zorro/Bookmarks", "Type ENVARC:Zorro/Bookmarks")[-300:] if "Drawer" not in a.do("Type ENV:Zorro/Bookmarks") else True),
    case("bookmark-head", ["CMD VIEWLIST"], dnd(("Drawer",), spot(60, 216)), lambda a: a.do("Type ENV:Zorro/Bookmarks", "Type ENVARC:Zorro/Bookmarks")[-300:] if "Drawer" not in a.do("Type ENV:Zorro/Bookmarks") else True),
    case("desk-icon", ["CMD VIEWLIST"], lambda a: a.drag(48, 180, 600, 60), lambda a: True),
    case("desk-to-win", ["CMD VIEWLIST"], lambda a: a.drag(215, 40, 700, 500), lambda a: True if "Font" in lst(a, "RAM:z") else lst(a, "RAM:z")),
]
if __name__ == "__main__":
    for x, r, h in sorted(run([c for c in CASES if not sys.argv[2:] or c[0][5:] in sys.argv[2:]], sample, n=int(sys.argv[1]), network_card="0")): print(x, "=>", r[:400], "\n     " + h[:500] if h else "")
