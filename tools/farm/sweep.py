"""sweep.py WORKERS [SCENE...] - clicks every spot of a window, 20 x 9 pixels apart (wider in the list of a big one), so that every
button is pressed at least once; what opens is photographed (once) and closed"""
from monkey import *

seen, seenlock = set(), threading.Lock()

def the_window(a, prog, extra_wanted):
    """the window to be clicked: the front one that is not a requester of an earlier click"""
    ws = [w for w in a.wins() if ("B" not in w["f"] or prog == "ZorroMeter" and w["w"] < 200) and w["w"] > 60 and w["h"] > 20]
    return ws[0] if ws else None

TOP = os.environ.get("SWEEP_TOP")     # only the first pixels: the title and the toolbar
def rows(name, part, of):
    prog = SCENES[name][0]
    def fn(a):
        def again():
            scene(a, name); time.sleep(.5)
            if prog == "Zorro": a.seg()
            return the_window(a, prog, None)
        w = again()
        if not w: return "no window"
        def idn(v): return (v["t"][-7:] if v["t"].endswith("- Zorro") else v["t"], v["w"], v["h"])     # any folder will do
        home = w["t"]; ident = idn(w); end = time.time() + (500 if REAL else 110); clicks = opened = lost = 0
        big = w["w"] * w["h"] > 250000      # a file manager window: its buttons are wider apart
        dx, dy = (23, 15) if big else (20, 9)
        ys = list(range(w["y"] + 3, w["y"] + w["h"] - 2, dy))
        ys = [y for y in ys if y < w["y"] + int(TOP)] if TOP else ys[part::of]
        if os.environ.get("SWEEP_Y"): ys = [int(v) for v in os.environ["SWEEP_Y"].split(",")] * 9        # only these rows
        random.Random(time.time() + part).shuffle(ys)       # time may run out: other rows next time
        for y in ys:
            if time.time() > end: return "%d clicks, time up at row %d of %d" % (clicks, ys.index(y), len(ys))
            for x in range(w["x"] + 6, w["x"] + w["w"] - 4, dx if y - w["y"] < 40 or not big else 61):
                if time.time() > end: break
                h0 = len(a.hits())
                a.click(x, y); clicks += 1; a.do("@wait 6")
                now = [v for v in a.wins() if "B" not in v["f"] and v["w"] > 100]
                if len(a.hits()) > h0:
                    time.sleep(.5); h = brief(a, a.hits()[h0:])
                    if h: a.shot(OUT + "/sw-hit-%s-%d-%d.png" % (name, x, y)); return "HIT at %d,%d" % (x - w["x"], y - w["y"])
                if home.endswith("- Zorro") and now and now[0]["t"].endswith("- Zorro") and now[0]["t"] != home:      # not on among the programs of the system
                    a.rx("GO RAM:z"); a.do("@wait 20"); now = [v for v in a.wins() if "B" not in v["f"] and v["w"] > 100]
                if now and idn(now[0]) == ident and now[0]["x"] == w["x"]: continue
                if now:
                    key = (name, now[0]["t"][:14], now[0]["w"] // 40)
                    with seenlock: new = key not in seen; seen.add(key)
                    if new:
                        opened += 1; time.sleep(.7)
                        a.shot(OUT + "/sw-%s-%04d-%04d.png" % (name, y - w["y"], x - w["x"]))
                a.key("ESC"); time.sleep(.3)
                now = the_window(a, prog, None)
                if not now or idn(now) != ident or now["x"] != w["x"]:
                    lost += 1; w2 = again()
                    if not w2: return "did not come back after %d,%d" % (x - w["x"], y - w["y"])
                    w = w2; ident = idn(w)
        for p in ("ZorroMeter", "ZorroNet", "ZorroTheme"):
            if prog_runs(a, p): a.do("Break `Status COMMAND SYS:Utilities/%s` C" % p)
        q = quit_zorro(a)
        return "%d clicks, %d new windows, opened again %d times %s" % (clicks, opened, lost, q if "NOT" in q else "")
    return ("%s/%d" % (name, part), fn)

if __name__ == "__main__":
    n = int(sys.argv[1]); names = sys.argv[2:] or list(SCENES); t = time.time()
    of = max(1, n // len(names))
    res = run([rows(s, k, of) for s in names for k in range(of)], setup, n=n, network_card="0")
    print("%d parts, %d s" % (len(res), time.time() - t))
    for x, r, h in sorted(res): print(x, "=>", r[:420], "\n     " + h[:900] if h else "")
