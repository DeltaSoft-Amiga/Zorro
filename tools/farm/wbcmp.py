"""wbcmp.py - Workbench and Zorro at the same work, each on a machine of its own: a drawer opened in a new window, 500 files
copied, memory. FARM_68020=1 for a 68020 at its real speed. wbcmp.py [WORD...]: only the tests with these words"""
from speed import *
LIB = "/**/call addlib('rexxsupport.library', 0, -30, 0)\noptions results\n"
def rx(a, body, t=280):
    open(a.work + "/wc.rexx", "w").write(LIB + body); return a.do("rx Work:wc.rexx", t=t).split()
DIRS = {"p500": "RAM:zb/p500", "i100": "RAM:zb/i100", "C": "RAM:zb/C", "Prefs": "RAM:zb/Prefs"}
def need(a):
    """the four drawers in RAM:, nothing else"""
    if BIN: raise Exception("ZORRO_BIN is for speed.py")
    d = a.work + "/zb"; os.makedirs(d + "/p500"); os.makedirs(d + "/i100")
    for i in range(500): open(d + "/p500/file%03d.txt" % i, "w").write("test file %d\n" % i)
    for i in range(100): open(d + "/i100/doc%03d.txt" % i, "w").write("x\n"); shutil.copy(ZORRO + "/dist/Zorro.info", d + "/i100/doc%03d.txt.info" % i)
    os.makedirs(a.sys + "/Prefs/Env-Archive/Zorro", exist_ok=True)
    a.do("Echo >ENVARC:Zorro/Zorro.prefs IconTheme=", "Copy >NIL: Work:zb RAM:zb ALL", "Copy >NIL: SYS:C RAM:zb/C ALL", "Copy >NIL: SYS:Prefs/~(Env-Archive) RAM:zb/Prefs", t=280)
def wbopen(n, view):
    def f(a):
        d = DIRS[n]
        rx(a, """address WORKBENCH
'WINDOW "%s" OPEN'
'MENU WINDOW "%s" INVOKE WINDOW.SHOW.ALLFILES'
%s
'MENU WINDOW "%s" INVOKE WINDOW.SNAPSHOT.WINDOW'
'GETATTR APPLICATION.VERSION'
'WINDOW "%s" CLOSE'""" % (d, d, "'MENU WINDOW \"%s\" INVOKE WINDOW.VIEWBY.NAME'" % d if view == "list" else "", d, d), 400)
        a.do("Wait 3"); m = a.mem()
        r = rx(a, """address WORKBENCH
do i = 1 to 3
  call time('R')
  'WINDOW "%s" OPEN'
  'GETATTR APPLICATION.VERSION'
  say time('E')
  if i < 3 then 'WINDOW "%s" CLOSE'
  call delay(100)
end""" % (d, d), 400)
        k = a.mem(); a.shot(OUT + "/wbc-%s-%s.png" % (view, n)); rx(a, "address WORKBENCH\n'WINDOW \"%s\" CLOSE'" % d); a.do("Wait 3")
        return "%s of %s, memory %d KB, kept after closing %d" % (med(r[-3:]), r, (m - k) // 1024, (m - a.mem()) // 1024)
    return f
def zopen(n, view):
    def f(a):
        d = DIRS[n]; a.do("Echo >ENVARC:Zorro/Zorro.prefs \"IconTheme=*NPane0View=%d\"" % (view == "icons")); on(a, "RAM:T"); v = "VIEWLIST" if view == "list" else "VIEWICONS"
        r = rexx(a, "'CMD %s'\ndo i = 1 to 3\n'GO RAM:T'\ncall idle\ncall time('R')\n'GO \"%s\"'\nsay time('E')\ncall idle\nsay time('E')\nend" % (v, d))
        go = "%s / %s" % (med(r[0::2]), med(r[1::2])); a.do("Wait 3"); m = a.mem()
        r = rexx(a, "do i = 1 to 3\ncall time('R')\n'CMD NEWWINDOW'\n'COUNT'\nsay time('E')\ncall idle\nsay time('E')\nif i < 3 then 'CMD CLOSE'\ncall delay(100)\nend")
        k = a.mem(); a.shot(OUT + "/wbz-%s-%s.png" % (view, n)); a.rx("CMD CLOSE"); a.do("Wait 3"); x = "new window %s / %s, memory %d KB, kept after closing %d; same window %s" % (med(r[0::2]), med(r[1::2]), (m - k) // 1024, (m - a.mem()) // 1024, go); off(a); return x
    return f
def count(a, p): return len([l for l in a.do("List %s FILES NOHEAD LFORMAT %%n" % p, t=100).split("\n") if ".txt" in l])
def wbcopy(a):
    """Copy of the Icons menu, until its progress window is gone"""
    a.do("MakeDir RAM:b", "Copy >NIL: RAM:zb/p500 RAM:b/p500 ALL", t=200)
    rx(a, "address WORKBENCH\n'WINDOW \"RAM:b\" OPEN'\n'MENU WINDOW \"RAM:b\" INVOKE WINDOW.SHOW.ALLFILES'\n'ICON WINDOW \"RAM:b\" NAMES \"p500\" SELECT'"); b = _t(); rx(a, "address WORKBENCH\n'MENU WINDOW \"RAM:b\" INVOKE ICONS.COPY'")
    seen = 0
    while _t() - b < 250:
        w = str(a.do("@wins")); up = "Copying" in w
        if seen and not up: break
        if up and not seen: a.shot(OUT + "/wbc-copy.png"); q = rx(a, "address WORKBENCH\ncall time('R')\n'WINDOW \"SYS:Utilities\" OPEN'\n'GETATTR APPLICATION.VERSION'\nsay time('E')")
        seen |= up
    return "%.1f s, files %d; a drawer opened meanwhile in %s" % (_t() - b, count(a, 'RAM:b/Copy_of_p500') or count(a, 'RAM:b/#?/#?'), q if seen else "-")
import farm; _t = (farm._time if REAL else time).time
def zmem(a):
    a.do("Avail FLUSH >NIL:"); m0 = a.mem(); a.do("Run >NIL: <NIL: SYS:Utilities/Zorro DESKTOP", "Wait 9", t=40); m1 = a.mem(); a.do("Run >NIL: <NIL: SYS:Utilities/Zorro RAM:T", "Wait 6", t=40); m2 = a.mem(); off(a); a.do("Avail FLUSH >NIL:"); return "desktop %d KB, first window %d, not given back %d" % ((m0 - m1) // 1024, (m1 - m2) // 1024, (m0 - a.mem()) // 1024)
W = {"%s %s %s" % (p, n, v): f(n, v) for p, f in (("WB", wbopen), ("Zorro", zopen)) for n in DIRS for v in ("icons", "list")}
W.update({"WB copy": wbcopy, "Zorro copy": copy("p500"), "Zorro memory": zmem})
if __name__ == "__main__":
    for x, r, h in run([(k, W[k]) for k in W if all(w in k for w in sys.argv[1:])], need, n=16): print("##", x, "|", r)
