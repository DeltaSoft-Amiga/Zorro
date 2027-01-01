"""v185.py [CASE...] - what 1.85 added to Zorro: the Tools menu of the window and of the desktop, its ghosted items, AmiPart and iGame.
EXTRAS: AmiPart and iGame unpacked (drawers AmiPart, iGame); MUI: an unpacked MUI drawer. Pictures in farm/out/v185-*.png"""
from tools import *
EX = os.environ.get("EXTRAS", H + "/mui-test/chk/mk/ex"); MUI = os.environ.get("MUI", H + "/mui-test/chk/m/MUI"); SPOT = (1270, 700)
NAMES = ["Disk Space, ADF, Duplicates...", "Clipboard History...", "Screenshot...", "Keyboard Languages...", "System Meter", "Network...", "Web Browser", "AmiPart, Hard Disks...", "iGame, WHDLoad Games..."]
WIN = NAMES + ["Copy, Paste in All Programs", "System Report...", "Check for New Version..."]; DESK = NAMES + ["System Report...", "Check for New Version..."]
OURS = {"Disk Space": "ZorroDisk", "Clipboard": "ZorroHistory", "Screenshot": "ZorroShot", "Keyboard": "ZorroKeys", "System Meter": "ZorroMeter", "Network": "ZorroNet", "System Report": "ZorroReport", "Check for": "ZorroUpdate", "Copy, Paste": "ZorroClip"}
def pic(a, n): a.shot(OUT + "/v185-%s.png" % n)
def titles(a): return [w["t"] for w in a.wins() if w["t"]]
def base(a, *progs):
    """Zorro with all its tools next to it, and of the others only progs"""
    prep(a); u = a.sys + "/Utilities/"
    for f in set(OURS.values()): shutil.copy(ZORRO + "/" + f, u + f)
    e = a.sys + "/Prefs/Env-Archive/Zorro/"
    for f in ("Path-iGame", "Path-AmiPart", "Browser"):
        if os.path.exists(e + f): os.remove(e + f)
    a.do("Delete >NIL: ENV:Zorro/Path-#? ENV:Zorro/Browser")
    for d in ("Internet/Tachyon", "Tools/AmiPart", "Tools/iGame", "Games/iGame"): shutil.rmtree(a.sys + "/" + d, ignore_errors=True)
    for p in progs: put(a, p)
def put(a, p): shutil.copytree(EX + "/" + p, a.sys + "/Tools/" + p)
def tools(a, desk=False):
    if desk: a.click(*SPOT); time.sleep(.6)
    return [m for m in a.menus() if m["menu"] == "Tools"]
def text(m): return [x["t"].strip() for x in m if x["t"].strip() and not x["t"].startswith(("-", "(image)"))]
def off(m): return [x["t"].strip()[:12] for x in m if x["t"].strip() and x["f"][0] != "E" and not x["t"].startswith(("-", "(image)"))]
def choose(a, name, desk=False):
    m = [x for x in tools(a, desk) if x["t"].strip().startswith(name)]; need("item " + name, len(m), 1); return a.pick(m[0]["m"], m[0]["i"], m[0]["s"])
def front_zorro(a):
    w = next(w for w in a.wins() if w["t"] and "M" in w["f"] and w["h"] > 150); a.click(w["x"] + 60, w["y"] + 4); time.sleep(.5)
def window(a):
    """the menu of the window: what is in it, what is ghosted, and that it changes by itself"""
    base(a); fresh(a, "GO RAM:z"); front_zorro(a); m = tools(a); pic(a, "win"); need("items", [x for x in text(m) if x], WIN); need("ghosted", sorted(off(m)), sorted(["Web Browser", "AmiPart, Har", "iGame, WHDLo"]))
    need("not in Project", [x["t"] for x in a.menus() if x["menu"] == "Project" and x["t"].strip() in WIN + ["Tools"]], [])
    put(a, "AmiPart"); a.do("Run >NIL: NewShell CON:0/500/300/80/x", "Wait 2"); front_zorro(a); a.do("Wait 1"); need("AmiPart came", sorted(off(tools(a))), sorted(["Web Browser", "iGame, WHDLo"]))
    shutil.rmtree(a.sys + "/Tools/AmiPart"); os.remove(a.sys + "/Utilities/ZorroNet"); a.click(100, 510); a.do("Wait 1"); front_zorro(a); a.do("Wait 1"); need("gone", sorted(off(tools(a))), sorted(["Web Browser", "AmiPart, Har", "iGame, WHDLo", "Network..."])); return "ok"
def desktop(a):
    base(a, "iGame"); quit_zorro(a); a.do("Run >NIL: <NIL: SYS:Utilities/Zorro DESKTOP", "Wait 5"); m = tools(a, True); pic(a, "desk"); t = [x for x in text(m) if x]; need("items", t[:len(DESK)], DESK); need("ghosted", sorted(off(m)), sorted(["Web Browser", "AmiPart, Har"]))
    need("one Tools menu", len({x["m"] for x in a.menus() if x["menu"] == "Tools"}), 1); return "and of programs: %s" % t[len(DESK):]
def appmenu(a):
    """the items of other programs, below ours, and ours still work"""
    base(a); quit_zorro(a); a.do("Run >NIL: <NIL: SYS:Utilities/Zorro DESKTOP", "Wait 5"); shutil.copy(ZORRO + "/tools/farm/zapp", a.work + "/zapp"); a.do("Run >NIL: <NIL: Work:zapp one", "Wait 3"); m = tools(a, True); pic(a, "app"); t = text(m); return str(t)
def _all(a, desk):
    base(a, "AmiPart", "iGame"); shutil.copytree(MUI, a.sys + "/Expansion/MUI", dirs_exist_ok=True); a.do("Assign MUI: SYS:Expansion/MUI", "Assign LIBS: MUI:Libs ADD", "Assign LIBS: MUI:Libs/MUI ADD"); [shutil.copy(f, a.sys + "/Expansion/MUI/Libs/mui/") for f in __import__("glob").glob(EX + "/../../mcc/x/*/Libs/MUI/AmigaOS3/*")]; r = []
    if desk: quit_zorro(a); a.do("Run >NIL: <NIL: SYS:Utilities/Zorro DESKTOP", "Wait 5")
    else: fresh(a, "GO RAM:z")
    for n in (DESK if desk else WIN):
        if n == "Web Browser": continue
        if not desk: front_zorro(a)
        b = set(titles(a)); choose(a, n[:10], desk); time.sleep(6 if n[:3] in ("iGa", "Ami", "Che") else 4); pic(a, "%s-%s" % ("d" if desk else "w", n[:5].strip(" ,"))); z = a.active(); r.append("%s: %s" % (n[:12], sorted(set(titles(a)) - b))); k = 0
        while set(titles(a)) - b and k < 3 and not n.startswith(("System Meter",)): a.key("ESC"); time.sleep(.7); k += 1
        for w in a.wins():
            if w["t"] and w["t"] not in b and "C" in w["f"]: a.click(w["x"] + 5, w["y"] + 4); time.sleep(1.5)
    return "\n   ".join(r)
def allwin(a): return _all(a, False)
def alldesk(a): return _all(a, True)
def rexxes(a):
    """ARexx and the list of all commands; a program that is not there says so"""
    base(a); fresh(a, "GO RAM:z"); r = []
    for c, w in (("AMIPART", "not installed"), ("IGAME", "not installed")):
        open(a.work + "/q.rexx", "w").write("/* */ address ZORRO; 'CMD %s'" % c); a.do("Run >NIL: <NIL: rx Work:q.rexx"); time.sleep(2.5); pic(a, "no-" + c); r.append("%s %s" % (c, titles(a))); a.key("ESC"); time.sleep(1); a.key("RET"); time.sleep(1)
    a.rx("CMD SYSMETER", "CMD NETWORK"); time.sleep(4); r.append(str(titles(a))); pic(a, "rx"); return "; ".join(r)
def memory(a):
    """the menus made again and again"""
    base(a); fresh(a, "GO RAM:z"); a.do("Run >NIL: NewShell CON:0/500/300/80/x", "Wait 2"); m = None
    for i in range(14):
        put(a, "AmiPart") if i % 2 == 0 else shutil.rmtree(a.sys + "/Tools/AmiPart"); a.click(100, 510); time.sleep(.4); front_zorro(a); time.sleep(.5); need("turn %d" % i, "AmiPart, Har" in off(tools(a)), i % 2 == 1)
        if i == 3: m = a.mem()
    d = m - a.mem(); need("memory lost: %d" % d, d < 3000, True); return "%d bytes" % d
if __name__ == "__main__":
    T = [f for f in (window, desktop, appmenu, allwin, alldesk, rexxes, memory) if not sys.argv[1:] or f.__name__ in sys.argv[1:]]
    t = time.time(); res = run([(f.__name__, f) for f in T], lambda a: None, n=len(T)); print("%d done in %d s" % (len(res), time.time() - t))
    for n, r, h in sorted(res): print("##", n, "\n  ", r, "\n     HIT " + h[:900] if h else "")
