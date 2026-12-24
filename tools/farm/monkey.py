"""monkey.py SECONDS WORKERS [SEED [SCENE...]] - random mouse and keys in every window, on machines
that watch the memory. The network card is out: nothing random goes to the Internet."""
import random, sys, threading
from walk import *

ZW = "Zorro"
SCENES = {      # name: (program, how to get there)
    "list": ("Zorro", ["CMD VIEWLIST"]), "icons": ("Zorro", ["CMD VIEWICONS"]),
    "split": ("Zorro", ["CMD SPLITV", "GO SYS: 1"]), "splith": ("Zorro", ["CMD SPLITH", "CMD VIEWICONS", "GO devices:// 1"]),
    "tabs": ("Zorro", ["CMD NEWTAB", "GO SYS:C", "CMD NEWTAB", "GO Work:smp/a.zip"]),
    "preview": ("Zorro", ["CMD PREVIEW", "SELECT pic.jpg"]), "find": ("Zorro", ["CMD FIND"]),
    "rename1": ("Zorro", ["SELECT readme.txt", "*CMD RENAME"]), "renameall": ("Zorro", ["CMD SELALL", "*CMD RENAME"]),
    "sync": ("Zorro", ["CMD SPLITV", "GO RAM:z 0", "GO Work:smp 1", "*CMD COMPARE"]),
    "palette": ("Zorro", ["SELECT Drawer", "*CMD PALETTE"]), "themes": ("Zorro", ["*CMD THEMES"]),
    "connect": ("Zorro", ["*CMD CONNECT"]), "desktop": ("Zorro", ["CMD CLOSE"]),
    "compress": ("Zorro", ["CMD SELALL", "*CMD COMPRESS"]),
    "meter": ("ZorroMeter", None), "metersets": ("ZorroMeter", "set"), "alerts": ("ZorroMeter", "alerts"), "net": ("ZorroNet", None), "netwifi": ("ZorroNet", None),
    "theme": ("ZorroTheme", None),
}

def prog_runs(a, prog): return ("/%s\n" % prog) in a.do("Status") + "\n" or (":%s\n" % prog) in a.do("Status") + "\n"

def scene(a, name):
    prog, how = SCENES[name]
    fresh(a)
    if prog != "Zorro":
        quit_zorro(a)
        a.do("Break >NIL: `Status COMMAND SYS:Utilities/%s` C" % prog)
        arg = " Work:smp/theme.zip" if prog == "ZorroTheme" else ""
        a.do("Run >NIL: <NIL: SYS:Utilities/" + prog + arg, "Wait 4", t=40)
        if how:             # its Settings or Alerts window
            w = next(w for w in a.wins() if w["t"].startswith("Meter") or 60 < w["w"] < 130)
            a.click(w["x"] + w["w"] // 2, w["y"] + w["h"] // 2); a.do("@wait 20"); a.pick(0, 6 if how == "alerts" else 5); a.do("Wait 2")
        return
    a.rx(*[h for h in how if h[0] != "*"])
    front(a)
    for h in how:
        if h[0] == "*": a.do("Run >NIL: <NIL: rx \"address ZORRO; '%s'\"" % h[1:], "Wait 2")

def one(rnd, a, wins, menus):
    """a random thing a user might do, as agent lines"""
    ws = [w for w in wins if w["w"] > 40 and w["h"] > 12]
    top = ws[:3] or [dict(x=0, y=0, w=SW, h=SH)]
    w = top[0] if rnd.random() < .75 else rnd.choice(top)
    def pt(w=w):
        if rnd.random() < .3:       # near an edge: toolbars, buttons, scrollers
            return (w["x"] + rnd.randrange(w["w"]), w["y"] + rnd.choice([rnd.randrange(min(48, w["h"])), w["h"] - 1 - rnd.randrange(min(40, w["h"]))]))
        return w["x"] + rnd.randrange(w["w"]), w["y"] + rnd.randrange(w["h"])
    r = rnd.random()
    q = rnd.choice(["", "", "", " SHIFT", " CTRL", " ALT"])
    if r < .36: return ["@click %d %d%s" % (*pt(), q)]
    if r < .44: return ["@click %d %d DOUBLE%s" % (*pt(), q)]
    if r < .52:                     # the right-click menu and something in it
        x, y = pt()
        return ["@click %d %d RIGHT" % (x, y), "@wait 8", "@click %d %d" % (min(SW - 1, x + rnd.randrange(8, 120)), min(SH - 1, y + rnd.randrange(-120, 170)))]
    if r < .62:
        x, y = pt(); x2, y2 = pt(rnd.choice(wins) if wins else w)
        n = rnd.randrange(2, 7)
        return ["@down %d %d" % (x, y), "@wait 2"] + ["@move %d %d" % (x + (x2 - x) * k // n, y + (y2 - y) * k // n) for k in range(1, n + 1)] + \
               ["@wait 2", ("@up %d %d" % (x2, y2)) + q]
    if r < .82:
        k = rnd.choice([0x44, 0x44, 0x45, 0x42, 0x46, 0x41, 0x4C, 0x4D, 0x4D, 0x4E, 0x4F, 0x40] + list(range(0x50, 0x5A)) + list(range(0x10, 0x1A)) + list(range(0x20, 0x29)) + list(range(0x31, 0x38)) + list(range(1, 11)) + [0x7A, 0x7B, 0x5F])
        return ["@key %x %x" % (k, rnd.choice([0, 0, 0, SHIFT, CTRL, ALT, CTRL | SHIFT, AMIGA]))] * rnd.choice([1, 1, 1, 3])
    if r < .90 and menus:
        m = rnd.choice(menus)
        return ["@pick %d %d %d" % (m["m"], m["i"], m["s"])]
    if r < .97: return ["@text " + rnd.choice(["a", "readme.txt", "x" * 40, "*.*", "#?", "RAM:z", "SYS:", "\xe9\xdf", "Work:smp/a.zip", "../..", "/", "10.0.0.300", "zzz.lha", "~(a|b"])]
    return ["@wait 25"]

def episode(name, seed, secs):
    def fn(a):
        rnd = random.Random(seed); prog = SCENES[name][0]
        scene(a, name)
        end = time.time() + secs; n = 0; log = []; again = 0
        h0 = len(a.hits()); a.seg()
        while time.time() < end:
            wins = a.wins()
            if n % 5 == 0 and not prog_runs(a, prog):       # it was told to quit
                again += 1; scene(a, name); continue
            menus = [m for m in a.menus() if m["t"] != "(image)" and "E" in m["f"]] if n % 4 == 0 or not log else menus
            l = one(rnd, a, wins, menus); log.append(l); n += 1
            a.do(*l, t=45)
            h = brief(None, a.hits()[h0:]) if len(a.hits()) > h0 else ""
            if h:
                time.sleep(.5)
                a.shot(OUT + "/mk-%s-%d.png" % (name, seed))
                return "HIT after %d: %s" % (n, log[-4:])
        a.do("@wait 5")
        for p in ("ZorroMeter", "ZorroNet", "ZorroTheme"):
            if prog_runs(a, p): a.do("Break `Status COMMAND SYS:Utilities/%s` C" % p)
        q = quit_zorro(a)
        if "NOT" in q or "break" in q: a.shot(OUT + "/mk-%s-%d.png" % (name, seed)); q += " AFTER %s" % log[-7:]
        return "%d steps, %d restarts %s" % (n, again, "" if not q.startswith("ESC") else "") + (q if "AFTER" in q else "")
    return ("%s#%d" % (name, seed), fn)

def setup(a):
    sample(a)
    with zipfile.ZipFile(a.work + "/smp/theme.zip", "w") as z:
        for t in "ABCDEF":      # six themes: the window that asks which
            z.writestr(t + "/index.theme", "[Icon Theme]\nName=%s\nDirectories=48/places\n[48/places]\nSize=48\n" % t)
            b = io.BytesIO(); Image.new("RGBA", (48, 48), "blue").save(b, "PNG")
            for n in ("folder", "user-trash", "drive-harddisk"): z.writestr(t + "/48/places/%s.png" % n, b.getvalue())

if __name__ == "__main__":
    secs, n = int(sys.argv[1]), int(sys.argv[2]); seed = int(sys.argv[3]) if len(sys.argv) > 3 else 1
    names = sys.argv[4:] or list(SCENES)
    t = time.time()
    jobs = [episode(s, seed + k, secs) for k in range(max(1, n // len(names))) for s in names]
    res = run(jobs, setup, n=n, **({} if os.environ.get("NET") else {"network_card": "0"}))
    print("%d episodes, %d s" % (len(res), time.time() - t))
    for x, r, h in sorted(res): print(x, "=>", r[:420], "\n     " + h[:700] if h else "")
