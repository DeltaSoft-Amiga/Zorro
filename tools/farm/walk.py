"""walk.py [part] - every menu item of Zorro, in several states, with the mouse"""
import json, re, sys, zipfile, tarfile, io
from farm import *

def sample(a):
    d = a.work + "/smp"
    os.makedirs(d + "/Drawer/Inner", exist_ok=True)
    open(d + "/readme.txt", "w").write("Hello Amiga\nline two\n" * 40)
    open(d + "/empty", "w").close()
    open(d + "/script", "w").write("Echo hello\n")
    open(d + "/Drawer/a.txt", "w").write("a\n"); open(d + "/Drawer/Inner/b.txt", "w").write("b\n")
    Image.radial_gradient("L").convert("RGB").save(d + "/pic.jpg"); Image.new("RGB", (300, 80), "red").save(d + "/pic.png")
    shutil.copy(ZORRO + "/dist/Zorro.info", d + "/Drawer.info"); shutil.copy(ZORRO + "/dist/Zorro.guide", d + "/man.guide")
    with zipfile.ZipFile(d + "/a.zip", "w") as z:
        z.writestr("in/one.txt", "one"); z.writestr("two.txt", "two" * 1000)
    a.do("CD Work:smp", "C:LhA >NIL: -r a b.lha Drawer readme.txt")

def fresh(a, *rx, args="RAM:z", view=()):
    quit_zorro(a)
    a.do("Delete >NIL: RAM:z ALL FORCE QUIET", "Delete >NIL: ENV:Zorro/#? QUIET", "Copy >NIL: Work:smp RAM:z ALL CLONE",
         "Echo >ENVARC:Zorro/Zorro.prefs IconTheme=", "MakeLink >NIL: RAM:z/link RAM:z/readme.txt SOFT",
         "Run >NIL: <NIL: SYS:Utilities/Zorro DESKTOP", "Wait %d" % (7 if REAL else 3), "Run >NIL: <NIL: SYS:Utilities/Zorro " + args, "Wait 1", t=60)
    for _ in range(60):
        if zwin(a): break
        time.sleep(.2)
    time.sleep(.6)
    if rx: a.rx(*rx)

def zwin(a):
    for w in a.wins():
        if w["t"].endswith("- Zorro"): return w

def front(a):
    w = zwin(a)
    if w: a.do("@front " + w["t"])
    return w

def zorro_runs(a): return "Utilities/Zorro\n" in a.do("Status") + "\n"

def extra(a):
    """windows on top of the usual ones"""
    return [w for w in a.wins() if "B" not in w["f"] and w["t"] != "Network log output" and not w["t"].endswith("- Zorro") and w["w"] > 160]

def close_extra(a):
    """Esc, then the close gadget; says what Esc did not close"""
    left = []
    for k in range(5):
        e = extra(a)
        if not e: break
        w = e[0]
        if "A" not in w["f"]: a.click(w["x"] + w["w"] // 2, w["y"] + 4)
        n = len(e)
        a.key("ESC"); time.sleep(.6)
        if os.environ.get("FARM_CAF") and len(extra(a)) >= n: a.do("@key 35 40"); time.sleep(.6)       # AmigaOS 3.9: left Amiga+B
        if len(extra(a)) >= n:
            left.append(w["t"] or "(%dx%d)" % (w["w"], w["h"]))
            if "C" in w["f"]: a.click(w["x"] + 8, w["y"] + 5); time.sleep(.6)
            else: a.key("RET"); time.sleep(.6)
    return left

def quit_zorro(a):
    """away with it, whatever is open; says if it would not go"""
    if not zorro_runs(a): return ""
    left = close_extra(a)
    note = "ESC-LEFT %s " % left if left else ""
    for k in range(3):
        a.do("Run >NIL: <NIL: rx \"address ZORRO; QUIT\"")
        for _ in range(12):
            time.sleep(.25)
            if not zorro_runs(a): return note
        close_extra(a)
    a.shot(OUT + "/noquit-%s.png" % a.name); a.seg(); print("WOULD NOT QUIT", a.name, a.wins(), a.tasks(["zorro"])[:3000], flush=True)
    a.do("Break `Status COMMAND SYS:Utilities/Zorro` C"); time.sleep(1.5)
    return note + ("had to break it" if not zorro_runs(a) else "WOULD NOT QUIT")

STATES = {
    "file": ["SELECT readme.txt"], "drawer": ["SELECT Drawer"], "zip": ["SELECT a.zip"], "none": [],
    "all": ["CMD SELALL"], "inzip": ["GO RAM:z/a.zip", "SELECT two.txt"], "computer": ["GO devices://"],
    "trash": ["GO SYS:Trashcan"], "splitgrid": ["CMD SPLITV", "CMD VIEWICONS", "SELECT readme.txt"],
}

def walk(state, it):
    def fn(a):
        fresh(a, *STATES[state])
        front(a); w0 = a.wins()
        r = a.pick(it["m"], it["i"], it["s"])
        time.sleep(1.6)
        w1 = a.wins()
        a.shot(OUT + "/walk-%s-%02d-%02d-%02d.png" % (state, it["m"], it["i"], it["s"] + 1))
        new = [w["t"] or "(%dx%d)" % (w["w"], w["h"]) for w in w1 if (w["t"], w["w"]) not in [(v["t"], v["w"]) for v in w0]]
        q = quit_zorro(a)
        return "%s new=%s %s" % (r.strip(), new, q)
    return ("%s|%d.%d.%d|%s" % (state, it["m"], it["i"], it["s"], it["t"].split("  ")[0]), fn)

if __name__ == "__main__":
    a = Amiga("w0", 0); a.reset(); a.start(300); a.watch(); sample(a); fresh(a); front(a); ms = a.menus(); a.stop()
    items = [m for m in ms if m["t"] != "(image)" and "E" in m["f"] and not (m["s"] < 0 and any(n["s"] >= 0 and (n["m"], n["i"]) == (m["m"], m["i"]) for n in ms))]
    print(len(items), "items"); assert ms[0]["menu"] == "Project"; json.dump(items, open(FARM + "/items.json", "w"))
    st = sys.argv[1].split(",") if len(sys.argv) > 1 else list(STATES)
    t = time.time()
    res = run([walk(s, i) for s in st for i in items], sample, n=int(sys.argv[2]) if len(sys.argv) > 2 else 16)
    res.sort()
    json.dump(res, open(OUT + "/walk-%s.json" % "-".join(st), "w"))
    print("%d done in %d s" % (len(res), time.time() - t))
    for n, r, h in res:
        bad = h or not r.endswith(" ") or "DEAD" in r or "ERROR" in r
        if bad or "-v" in sys.argv: print(n, "=>", r[:330], "\n     " + h[:500] if h else "")
