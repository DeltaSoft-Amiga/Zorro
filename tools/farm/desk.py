"""desk.py - right-click menus (files, desktop, Places), the toolbar's right side, keys and drags: each entry chosen, photographed"""
from monkey import *
KEYSETS = [("F%d" % k, (0x4F + k, 0)) for k in range(1, 11)] + [("ctrl-" + c, (r, CTRL)) for c, r in
    zip("qwertyuiopasdfghjklzxcvbnm", list(range(0x10, 0x1A)) + list(range(0x20, 0x29)) + list(range(0x31, 0x38)))] + \
    [("amiga-" + c, (r, AMIGA)) for c, r in zip("qwertyuiopasdfghjklzxcvbnm", list(range(0x10, 0x1A)) + list(range(0x20, 0x29)) + list(range(0x31, 0x38)))] + \
    [("ctrl-%d" % k, (k, CTRL)) for k in range(1, 10)] + [("shift-" + n, (KEYS[n], SHIFT)) for n in ("F5", "F6", "RET", "DEL", "F10", "UP", "DOWN", "TAB")] + \
    [("alt-" + n, (KEYS[n], ALT)) for n in ("LEFT", "RIGHT", "UP", "DOWN", "RET")] + [(n, (KEYS[n], 0)) for n in ("RET", "TAB", "DEL", "BS", "UP", "DOWN", "LEFT", "RIGHT", "HELP", "SPACE", "ESC")] + \
    [("ctrl-shift-" + c, (r, CTRL | SHIFT)) for c, r in (("n", 0x36), ("p", 0x19), ("tab", 0x42), ("t", 0x14))]
SPOTS = {  # what is right-clicked: (rexx first, x, y in the window or None for the screen)
    "file": (["CMD VIEWLIST"], 300, 205), "folder": (["CMD VIEWLIST"], 300, 70), "zip": (["CMD VIEWLIST"], 300, 103), "empty": (["CMD VIEWLIST"], 400, 420),
    "icon": (["CMD VIEWICONS"], 230, 60), "gridempty": (["CMD VIEWICONS"], 500, 420), "place": ([], 60, 105), "device": ([], 60, 187), "bookmark": ([], 60, 250),
    "tab": (["CMD NEWTAB"], 230, 36), "path": ([], 300, 18), "tool": ([], 50, 20),
    "desk": ("screen", 600, 680), "diskicon": ("screen", 50, 180), "ram": ("screen", 80, 280), "trash": ("screen", 48, 520), "leftout": ("screen", 215, 40)}
def shut(a, w0): return [w["t"] or "(%dx%d)" % (w["w"], w["h"]) for w in a.wins() if (w["t"], w["w"]) not in w0]
def menu(name, idx):
    rx, x, y = SPOTS[name]
    def fn(a):
        fresh(a, *([] if rx == "screen" else rx)); w = front(a) or zwin(a)
        X, Y = (x, y) if rx == "screen" else (w["x"] + x, w["y"] + y)
        a.click(X, Y, "RIGHT"); time.sleep(.6)
        w0 = [(v["t"], v["w"]) for v in a.wins()]
        if idx == 0: a.shot(OUT + "/ctx-%s-00.png" % name)
        for _ in range(idx): a.key("DOWN")
        if idx: a.key("RET"); time.sleep(1.6); a.shot(OUT + "/ctx-%s-%02d.png" % (name, idx))
        new = shut(a, w0)
        if not idx: a.key("ESC")
        return "%s %s" % (new, quit_zorro(a))
    return ("%s.%d" % (name, idx), fn)
def key(n, k, grid):
    def fn(a):
        fresh(a, "CMD VIEWICONS" if grid else "CMD VIEWLIST", "SELECT readme.txt"); front(a)
        w0 = [(v["t"], v["w"]) for v in a.wins()]
        a.do("@key %x %x" % k); time.sleep(1.3); a.shot(OUT + "/key-%d-%s.png" % (grid, n))
        return "%s %s" % (shut(a, w0), quit_zorro(a))
    return ("key%d.%s" % (grid, n), fn)
if __name__ == "__main__":
    what, n = sys.argv[1], int(sys.argv[2])
    if what == "menus": jobs = [menu(s, 0) for s in SPOTS] + [menu(s, i) for s in SPOTS for i in range(1, {"file": 20, "folder": 20, "zip": 20, "empty": 20, "icon": 18, "gridempty": 18, "place": 9, "device": 9, "bookmark": 10, "desk": 12, "diskicon": 6, "ram": 5, "trash": 6, "leftout": 6}.get(s, 2))]
    else: jobs = [key(a_, k, 0) for a_, k in KEYSETS]
    t = time.time(); res = run(jobs, sample, n=n, network_card="0")
    print("%d done in %d s" % (len(res), time.time() - t))
    for x, r, h in sorted(res): print(x, "=>", r[:200], "\n     " + h[:400] if h else "")
