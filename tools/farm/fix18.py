"""fix18.py [CASE...] - what the round after 1.7 found: a module started as a program, a question behind its window, icons
without a file, the drawer of started commands, a long .backdrop. ZORRO_BIN=dir of 1.7 shows each of them going wrong"""
from walk import *
SPOT = (1270, 700)
def tops(a): return [w["t"] for w in a.wins() if w["t"]]
def module(a):
    """opened as Workbench does"""
    o = []
    for m in ("Zorro.smb", "Zorro.sftp"):
        for k in range(40):         # it went down when the message of Workbench came in time, not always
            a.do("zopen SYS:Utilities/" + m, "@wait %d" % (k % 5))
        o.append(m + (" lives" if "ok" in a.do("Echo ok", t=8) else " DOWN"))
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
        a.shot(OUT + "/f18-behind-%s.png" % title[-7:].strip().lower()); a.key("ESC"); a.do("Wait 1"); a.shot(OUT + "/f18-after-%s.png" % title[-7:].strip().lower()); left = [t for t in tops(a) if t.startswith(title)]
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
    r = a.pick(sa[0]["m"], sa[0]["i"], sa[0]["s"]); a.do("Wait 1"); a.shot(OUT + "/f18-bd1-%s.png" % a.name); print(a.name, r, sa, pa)
    a.pick(pa[0]["m"], pa[0]["i"], pa[0]["s"]); a.do("Wait 3")
    l = open(a.work + "/.backdrop").read().split("\n"); return "%d of 400 other lines left, its own %s" % (len([x for x in l if x in n]), "still there" if ":smp/readme.txt" in l else "gone")
def about(a):
    """a message says something: an empty one is 136 x 72"""
    fresh(a, "SELECT readme.txt"); front(a); o = []
    for how in ("ABOUT", "DELETE"):
        a.do("Run >NIL: <NIL: rx \"address ZORRO; 'CMD %s'\"" % how, "Wait 2"); w = extra(a); a.shot(OUT + "/f18-%s.png" % how.lower())
        o.append("%s %s" % (how, "%dx%d %s" % (w[0]["w"], w[0]["h"], "ok" if w[0]["w"] > 200 else "EMPTY") if w else "no window")); close_extra(a)
    return ", ".join(o)
def search(a):
    """what is found below the first folder too: by name, by words, in an archive (all lost from 1.5 to 1.7)"""
    d = a.work + "/find"; os.makedirs(d + "/one/two", exist_ok=True)
    for f in ("needle.txt", "one/needle.txt", "one/two/needle.txt"): open(d + "/" + f, "w").write("some magicword here\n")
    open(d + "/one/other", "w").write("nothing\n")
    with zipfile.ZipFile(a.work + "/find.zip", "w") as z:
        for f in ("needle.txt", "one/needle.txt", "one/two/needle.txt"): z.writestr(f, "x")
    fresh(a); o = []; want = ["needle.txt", "one/needle.txt", "one/two/needle.txt"]
    for how, cmd in (("name", "SEARCH needle Work:find"), ("words", 'SEARCH "" Work:find TEXT magicword'), ("zip", "SEARCH needle Work:find.zip")):
        r = a.rx(cmd, "SLEEP 25", "WAIT", "CMD SELALL", "SELECTED 1", "SELECTED 2", "SELECTED 3", "SELECTED 4", t=60)
        got = sorted(l.split(None, 4)[4].split("/", 1)[1] if ".zip" in l else l.split(":", 1)[1].split("/", 1)[1] for l in r.splitlines() if l.startswith("SELECTED") and "-> 0 " in l and ":" in l)
        o.append("%s %s" % (how, "ok" if got == want else "WRONG %s | %s" % (got, r[-300:])))
    a.rx("SEARCH needle Work:find", "WAIT"); a.shot(OUT + "/f18-search.png")
    return "; ".join(o)
def closes(a):
    """a message goes away: by its button, by Esc (3.2), by Amiga+B and Amiga+V"""
    fresh(a, "SELECT readme.txt"); front(a); o = []
    for how in ("click", "esc", "amiga-b", "amiga-v"):
        a.do("Run >NIL: <NIL: rx \"address ZORRO; 'CMD ABOUT'\"", "Wait 2"); w = [w for w in a.wins() if w["t"] == "About Zorro"]
        if not w: o.append(how + " no window"); continue
        w = w[0]
        if how == "click": a.click(w["x"] + w["w"] // 2, w["y"] + w["h"] - 18)
        elif how == "esc": a.key("ESC")
        else: a.do("@key %s 40" % {"amiga-b": "35", "amiga-v": "34"}[how])
        a.do("Wait 1"); n = [w for w in a.wins() if w["t"] == "About Zorro"]; o.append(how + (" STAYS" if n else " ok"))
        if n: a.click(w["x"] + w["w"] // 2, w["y"] + w["h"] - 18); a.do("Wait 1")
    return ", ".join(o)
def control(a):
    """no Zorro at all: does the machine itself stop answering?"""
    if "Utilities/Zorro" in a.do("Status"): return "Zorro is running"
    e = time.time() + 60; n = 0
    while time.time() < e: a.do("@move %d %d" % (300 + n % 500, 200 + n % 300)); a.wins(); n += 1; n % 9 or a.do("Status")
    return "%d rounds without Zorro" % n
def trashsub(a):
    """Del in a folder of the Trashcan asks and deletes; it does not throw away once more"""
    a.do("MakeDir Work:Trashcan Work:Trashcan/old", "Copy SYS:Trashcan.info Work:Trashcan.info", "Echo >Work:Trashcan/old/junk x", "Echo >Work:top x")
    fresh(a, "GO Work:Trashcan/old", "SELECT junk"); front(a); a.do("Run >NIL: <NIL: rx \"address ZORRO; 'CMD TRASH'\"", "Wait 2"); w = a.wins()[0]
    if w["t"] != "Zorro - Delete": return "no question: %s, %s" % (w["t"], a.do("List Work:Trashcan ALL LFORMAT %p%n").split())
    a.click(w["x"] + 45, w["y"] + w["h"] - 13); a.do("Wait 2"); r = a.do("List Work:Trashcan ALL LFORMAT %p%n").split()
    a.rx("GO Work:", "SELECT top", "CMD TRASH"); a.do("Wait 2"); return "asked; after it %s; top went to %s" % (r, a.do("List Work:Trashcan ALL LFORMAT %p%n").split())
def clipkeep(a):
    """what was cut while a paste runs stays in the clipboard"""
    a.do("MakeDir RAM:big RAM:to", "Copy SYS:Libs RAM:big ALL >NIL:", "Protect RAM:big/#? rwed ALL >NIL:", t=60)
    fresh(a); r = a.rx("GO RAM:", "SELECT big", "CMD CUT", "GO Work:", "CMD PASTE", "GO RAM:z", "SELECT empty", "CMD CUT", "JOB", t=30); time.sleep(12); a.shot(OUT + "/clipkeep.png"); q = [w["t"] for w in a.wins()]
    if not q[0].endswith("- Zorro"): return "question: %s; left in big: %s" % (q, a.do("List RAM:big ALL LFORMAT %p%n").split())
    s = a.rx("JOB", "GO RAM:to", "CMD PASTE", "SLEEP 100"); return "%s ... %s -> %s" % (r[-30:].split(), s[:20].split(), a.do("List RAM:to LFORMAT %n").split())
def packstop(a):
    """Esc while LhA or Zip packs a lot"""
    a.do("MakeDir RAM:big", *["Copy SYS:Libs RAM:big/%d ALL >NIL:" % k for k in range(2 if os.environ.get("FARM_CAF") else 8)], t=90); o = [a.do("@mem").strip()]
    for name in ("one.lha", "two.zip"):
        fresh(a, "GO RAM:", "SELECT big"); front(a); a.do("Run >NIL: <NIL: rx \"address ZORRO; 'CMD COMPRESS'\"", "Wait 2", "@key 32 80", "@text %s" % name, "@key 44"); time.sleep(3)
        st = a.do("Status").count("C:LhA") + a.do("Status").count("C:Zip"); front(a); t = time.time(); a.key("ESC")
        while time.time() < t + 40 and not a.rx("JOB").strip().endswith("0"): time.sleep(.2)
        o.append("%s: packing %d, stopped after %.1f s, in front %s, files %s" % (name, st, time.time() - t, a.wins()[0]["t"], a.do("List RAM: LFORMAT %n:%l").split())); a.shot(OUT + "/packstop-%s.png" % name)
    return "; ".join(o)
def quitask(a):
    """a copy asks something: QUIT and Esc end it"""
    o = []
    for how in ("esc", "quit"):
        fresh(a, "CMD SPLITV", "GO RAM:z 0", "GO RAM:z/Drawer 1"); a.do("Copy RAM:z/readme.txt RAM:z/Drawer"); front(a)
        a.rx("GO RAM:z 0", "SELECT readme.txt"); a.do("Run >NIL: <NIL: rx \"address ZORRO; 'CMD COPYOTHER'\"", "Wait 2"); ws = [w["t"] for w in a.wins()]; w = zwin(a)
        if not ws[0].startswith("Zorro - File"): o.append("no question %s" % ws); continue
        if how == "esc": a.click(w["x"] + 300, w["y"] + 420); a.key("ESC"); time.sleep(1); o.append("esc: %s job %s" % ([w["t"] for w in a.wins() if "File" in w["t"]] or "gone", a.rx("JOB").strip()))
        else: a.do("Run >NIL: <NIL: rx \"address ZORRO; QUIT\""); time.sleep(2); o.append("quit: " + ("STILL THERE" if zorro_runs(a) else "gone"))
    return ", ".join(o)
CASES = {"quitask": quitask, "packstop": packstop, "trashsub": trashsub, "clipkeep": clipkeep, "control": control, "closes": closes, "search": search, "about": about, "module": module, "connect": behind("CMD CONNECT", "Zorro - Connect"), "themes": behind("CMD THEMES", "Zorro - Icon Themes"), "rename": behind("CMD RENAME", "Zorro - Rename", ("CMD SELALL",)),
         "palette": behind("CMD PALETTE", "Zorro - "), "compare": behind("CMD COMPARE", "Zorro - Compare", ("CMD SPLITV", "GO RAM:z 0", "GO Work:smp 1")), "delete": behind("CMD DELETE", "Zorro", ("SELECT readme.txt",)),
         "lone": lone, "programs": programs, "backdrop": backdrop}
if __name__ == "__main__":
    for x, r, h in sorted(run([(c + "#%d" % k, CASES[c]) for k, c in enumerate(sys.argv[1:] or CASES)] or [(c, CASES[c]) for c in sys.argv[1:] or CASES], sample, n=10, network_card="0")): print(x, "=>", r[:600], "\n     " + h[:500] if h else "", flush=True)
