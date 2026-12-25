"""fix19.py [CASE...] - after 1.71: AppIcons, Tools items and AppWindows made before the desktop, the titles of an empty list.
ZORRO_BIN=dir of 1.71 shows each of them going wrong"""
from walk import *
from PIL import ImageChops
SPOT = (300, 245) if REAL else (1270, 700)
DESK = "Run >NIL: <NIL: SYS:Utilities/Zorro DESKTOP"
def tools(a):
    a.click(*SPOT); time.sleep(.5); return [m for m in a.menus() if m["t"].split("  ")[0].strip().startswith(("one ", "two ", "Zorro"))]
def log(a, n="one"): return [l for l in open(a.work + "/%s.log" % n).read().split("\n") if l]
def snap(a, n):
    a.do("@move 640 700", "@wait 20"); f = OUT + "/f19-%s-%s.png" % (n, a.name); a.shot(f); return Image.open(f).convert("RGB").crop((0, 24, 1000, 700))
def helper(a): shutil.copy(os.path.dirname(os.path.abspath(__file__)) + "/zapp", a.work + "/zapp")
def desk(a, w=6): a.do("CD SYS:WBStartup", DESK, "Wait %d" % (w * 3 if REAL else w), t=40)
def before(a):
    """the helper runs first: icon there, answers a double-click, menus with a sub-menu, a drop target; gone when it ends"""
    helper(a); quit_zorro(a); a.do("Run >NIL: <NIL: Work:zapp one", "Wait 2"); desk(a); o = []
    for turn in ("first", "restarted"):
        n0 = len(log(a)); w = snap(a, turn); ms = tools(a); names = [m["t"].strip() for m in ms]
        for m in ms:
            if "title" not in m["t"]: a.pick(m["m"], m["i"], m["s"]); time.sleep(.6)
        a.do("Wait 1"); o.append("%s: menus %s got %s" % (turn, names, log(a)[n0:]))
        if turn == "first": first = w; a.do("Run >NIL: <NIL: rx \"address ZORRO; QUIT\"", "Wait 3"); o.append("still runs" if zorro_runs(a) else "quit"); desk(a)
    with_ = snap(a, "with"); a.do("Break `Status COMMAND Work:zapp` C", "Wait 3"); without = snap(a, "without")
    box = ImageChops.difference(with_, without).crop((0, 0, 900, 676)).getbbox(); o.append("icon at %s, %s" % (box, log(a)[-1])); o.append("after its end %s" % [m["t"] for m in tools(a)])
    if box:         # again, and a double-click where it was
        a.do("Run >NIL: <NIL: rx \"address ZORRO; QUIT\"", "Wait 3", "Run >NIL: <NIL: Work:zapp two", "Wait 2"); desk(a)
        x, y = (box[0] + box[2]) // 2, (box[1] + box[3]) // 2 + 24 - 6; a.click(x, y); a.click(x, y); a.do("Wait 1"); o.append("double-click %s" % log(a, "two")[1:])
    return "; ".join(o)
def churn(a):
    """two programs make and remove theirs without a pause while the desktop starts and ends"""
    helper(a); quit_zorro(a); a.do("Run >NIL: <NIL: Work:zapp one", "Run >NIL: <NIL: Work:zapp c1 CHURN", "Run >NIL: <NIL: Work:zapp c2 CHURN", "Wait 1"); ok = 0
    for k in range(5):
        desk(a, 3); ok += zorro_runs(a); a.do("Run >NIL: <NIL: rx \"address ZORRO; QUIT\"", "@wait %d" % (60 + 17 * k))
        for _ in range(20):
            if not zorro_runs(a): break
            time.sleep(.3)
        else: return "WOULD NOT QUIT in round %d" % k
    for l in a.do("Status").splitlines():
        if "Work:zapp" in l: a.do("Break %d C" % int(re.search(r"\d+", l).group()))
    a.do("Wait 4")
    return "%d of 5 rounds; %s %s" % (ok, log(a, "c1"), log(a, "c2"))
def titles(a):
    """an empty list in split view shows the same titles as a full one"""
    a.do("MakeDir Work:void"); o = []
    def strip(n):
        a.do("Wait 1"); w = zwin(a); f = OUT + "/f19-%s.png" % n; a.shot(f); im = Image.open(f).convert("RGB")
        return im.crop((w["x"] + 230, w["y"] + 40, w["x"] + w["w"] - 40, w["y"] + 64))
    fresh(a, "GO Work:void", "CMD VIEWLIST", "CMD SPLITV", "GO Work:void 0", "GO Work:void 1"); front(a); empty = strip("t-empty")
    a.rx("GO Work:smp 0", "GO Work:smp 1"); a.rx("GO Work:void 0", "GO Work:void 1"); o.append("made empty: %s" % ("ok" if not ImageChops.difference(empty, strip("t-after")).getbbox() else "DIFFERS from emptied later"))
    fresh(a, "GO Work:smp", "CMD VIEWLIST", "CMD SPLITV"); front(a); a.rx("GO Work:void 0", "GO Work:void 1"); o.append("against made full: %s" % ("ok" if not ImageChops.difference(empty, strip("t-ref")).getbbox() else "DIFFERS"))
    fresh(a, "GO Work:void", "CMD SPLITH", "CMD VIEWICONS", "CMD VIEWLIST", "CMD UNSPLIT", "CMD SPLITV", "GO Work:smp"); front(a); r = a.rx("SELECT readme.txt", "SELECTED 1"); strip("t-mix"); o.append("then used: " + ("ok" if "readme.txt" in r else r))
    return "; ".join(o)
def upgrade(a):
    """the stubs of 1.71 are still there when the new one starts (ZorroUpdate), and the other way round (OLD_BIN=dir of 1.71)"""
    helper(a); quit_zorro(a); old = os.environ.get("OLD_BIN", H + "/Amiga/bin71"); shutil.copy(old + "/Zorro", a.sys + "/Utilities/Zorro71"); o = []
    for v in ("71", "", "71", ""):
        a.do("CD SYS:WBStartup", "Run >NIL: <NIL: SYS:Utilities/Zorro%s DESKTOP" % v, "Wait 5", "Run >NIL: <NIL: Work:zapp one", "Wait 2"); n0 = len(log(a)); ms = tools(a)
        for m in ms:
            if "title" not in m["t"]: a.pick(m["m"], m["i"], m["s"]); time.sleep(.5)
        a.do("Wait 1"); o.append("%s %d items %d messages" % (v or "new", len(ms), len(log(a)) - n0)); a.do("Run >NIL: <NIL: rx \"address ZORRO; QUIT\"", "Wait 3", "Break `Status COMMAND Work:zapp` C", "Wait 2")
        if "Utilities/Zorro" in a.do("Status"): return "; ".join(o) + " DID NOT QUIT"
    return "; ".join(o)
CASES = {"upgrade": upgrade, "before": before, "churn": churn, "titles": titles}
if __name__ == "__main__":
    for x, r, h in sorted(run([(c + "#%d" % k, CASES[c]) for k, c in enumerate(sys.argv[1:] or CASES)], sample, n=10, network_card="0")): print(x, "=>", r, "\n     " + h[:900] if h else "", flush=True)
