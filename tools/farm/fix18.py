"""fix18.py [CASE...] - what the round after 1.7 found: a module started as a program, a question behind its window, icons
without a file, the drawer of started commands, a long .backdrop. ZORRO_BIN=dir of 1.7 shows each of them going wrong"""
from walk import *
SPOT = (1270, 700)
def tops(a): return [w["t"] for w in a.wins() if w["t"]]
def module(a):
    """opened as Workbench does"""
    o = []
    for m in ("Zorro.smb", "Zorro.sftp"):
        a.do("zopen SYS:Utilities/" + m, "Wait 2"); o.append(m + (" lives" if "ok" in a.do("Echo ok", t=8) else " DOWN"))
    fresh(a); a.rx("GO SYS:Utilities", "SELECT Zorro.smb", "CMD OPEN"); a.do("Wait 2"); a.shot(OUT + "/f18-module.png")
    return ", ".join(o) + ", still " + a.do("Echo ok", t=8).strip()
def behind(cmd, title, prep=()):
    def f(a):
        fresh(a, *prep); front(a); a.do("Run >NIL: <NIL: rx \"address ZORRO; '%s'\"" % cmd, "Wait 3")
        q = [w for w in a.wins() if w["t"].startswith(title)]; main = zwin(a)
        if not q: return "no question: %s" % tops(a)
        x = y = None        # a spot of the main window that the question leaves free
        for x, y in ((main["x"] + 60, main["y"] + main["h"] - 5), (main["x"] + main["w"] // 2, main["y"] + 4)):
            if not (q[0]["x"] <= x < q[0]["x"] + q[0]["w"] and q[0]["y"] <= y < q[0]["y"] + q[0]["h"]): break
        a.click(x, y); a.do("@front " + main["t"], "@wait 30"); a.click(x, y); a.do("Wait 1"); w = [w for w in a.wins() if w["t"]][0]
        a.key("ESC"); a.do("Wait 1"); left = [t for t in tops(a) if t.startswith(title)]
        return "in front: %s, active %s; after Esc left %s; %s" % (w["t"], "A" in w["f"], left, quit_zorro(a) or "quits")
    return f
def lone(a):
    shutil.copy(ZORRO + "/dist/Zorro.info", a.work + "/smp/Game.info"); fresh(a, args="Work:smp"); front(a); a.rx("SELECT Game.info")
    m = [m for m in a.menus() if m["t"].startswith("Leave Out")]; r = a.pick(m[0]["m"], m[0]["i"], m[0]["s"]) if m else "no Leave Out"; a.do("Wait 2")
    bd = open(a.work + "/.backdrop").read().split() if os.path.exists(a.work + "/.backdrop") else []
    m = [m for m in a.menus() if m["t"].startswith("Information")]; a.pick(m[0]["m"], m[0]["i"], m[0]["s"]); a.do("Wait 3"); a.shot(OUT + "/f18-lone.png")
    return "backdrop %s, windows %s" % (bd, tops(a))
def programs(a):
    d = a.sys + "/Prefs/Env-Archive/Zorro"; os.makedirs(d, exist_ok=True); open(d + "/Programs", "w").write("[-]\nDrawer = WB SYS:Prefs\nWhere = CD >Work:cd.txt\n")
    a.do("CD SYS:WBStartup", "Run >NIL: <NIL: SYS:Utilities/Zorro DESKTOP", "Wait 6"); o = []
    for t in ("Drawer", "Where"):
        a.click(*SPOT); time.sleep(.5); m = [m for m in a.menus() if m["t"] == t]
        if not m: return "no menu entry"
        a.pick(m[0]["m"], m[0]["i"], m[0]["s"]); a.do("Wait 4")
    c = a.work + "/cd.txt"; return "windows %s, command ran in %s" % (tops(a), open(c).read().strip() if os.path.exists(c) else "?")
def backdrop(a):
    n = [":smp/no such file, but its line is kept, number %04d" % i for i in range(400)]; open(a.work + "/.backdrop", "w").write("\n".join(n[:200] + [":smp/readme.txt"] + n[200:]) + "\n")
    shutil.copy(ZORRO + "/dist/Zorro.info", a.work + "/smp/readme.txt.info")
    a.do("Run >NIL: <NIL: SYS:Utilities/Zorro DESKTOP", "Wait 6"); a.click(*SPOT); a.shot(OUT + "/f18-bd0.png")
    m = {m["t"]: m for m in a.menus()}; pa = [m[t] for t in m if t.startswith("Put Away")]; sa = [m[t] for t in m if t.startswith("Select All") or t.startswith("Select Contents")]
    if not pa or not sa: return "menus: %s" % list(m)
    a.pick(sa[0]["m"], sa[0]["i"], sa[0]["s"]); a.do("Wait 1"); a.pick(pa[0]["m"], pa[0]["i"], pa[0]["s"]); a.do("Wait 3")
    l = open(a.work + "/.backdrop").read().split("\n"); return "%d of 400 other lines left, its own %s" % (len([x for x in l if x in n]), "still there" if ":smp/readme.txt" in l else "gone")
CASES = {"module": module, "connect": behind("CMD CONNECT", "Zorro - Connect"), "themes": behind("CMD THEMES", "Zorro - Icon Themes"), "rename": behind("CMD RENAME", "Zorro - Rename", ("CMD SELALL",)),
         "palette": behind("CMD PALETTE", "Zorro - "), "compare": behind("CMD COMPARE", "Zorro - Compare", ("CMD SPLITV", "GO RAM:z 0", "GO Work:smp 1")), "delete": behind("CMD DELETE", "Zorro", ("SELECT readme.txt",)),
         "lone": lone, "programs": programs, "backdrop": backdrop}
if __name__ == "__main__":
    for x, r, h in sorted(run([(c, CASES[c]) for c in sys.argv[1:] or CASES], sample, n=10, network_card="0")): print(x, "=>", r[:600], "\n     " + h[:500] if h else "", flush=True)
