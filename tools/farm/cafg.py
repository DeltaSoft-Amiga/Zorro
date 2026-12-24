"""cafg.py DRAWER ICON - a WHDLoad game of CaffeineOS (unpacked into Stuff:) opened from Zorro, from the original Workbench
and from a Shell: the same?"""
from cafp import *
import threading
D, N = sys.argv[1:3]
def f(how):
    def g(a):
        if how == "zorro": print(a.do("CD SYS:", 'C:zopen "%s/%s"' % (D, N), "Echo RC=$RC", t=30))
        elif how.startswith("owo"):
            print(how, a.do('CD "%s"' % (D if how[3] == "r" else "SYS:"), {"owor": "C:owo " + N, "owof": 'C:owo "%s/%s"' % (D, N), "owot": 'C:owo C:WHDLoad "%s" %s' % (D, N), "owop": 'C:owo WHDLoad "%s" %s' % (D, N)}[how], "Echo RC=$RC", t=30))
        elif how == "menu":
            a.click(1200, 660); a.do("Wait 2"); m = [m for m in a.menus() if m["t"] == "Game"]; a.pick(m[0]["m"], m[0]["i"], m[0]["s"])
        elif how == "pane":
            a.rx("GO " + D); a.rx("CMD VIEWICONS"); a.do("Wait 3"); a.shot(OUT + "/caf-g-pane.png"); a.rx("CMD VIEWLIST"); print(a.rx("SELECT %s.info" % N)); a.do("Run >NIL: <NIL: rx \"address ZORRO; 'CMD OPEN'\"", t=30)
        elif how == "shell": a.do('CD "%s"' % D, "Run >Work:g.out C:WHDLoad SLAVE=%s.Slave PRELOAD" % N, t=30)
        else:
            open(a.work + "/o.rexx", "w").write("/**/\naddress WORKBENCH\n'WINDOW \"%s\" OPEN'\naddress command 'Wait 3'\n'ICON WINDOW \"%s\" NAMES \"%s\" SELECT'\n'MENU INVOKE ICONS.OPEN'\n" % (D, D, N))
            a.do("Run >NIL: Rx Work:o.rexx", t=30)
        for i in range(3): time.sleep(7); a.shot(OUT + "/caf-g-%s%d.png" % (how, i))
        return open(a.work + "/g.out").read() if how == "shell" else ""
    return g
def prep(a):
    zorro_only(a); open(a.sys + "/Prefs/Env-Archive/Zorro/Programs", "a").write("Game = WB %s/%s\n" % (D, N)); shutil.copy(ZORRO + "/C/zopen", a.sys + "/C/"); shutil.copy(CAF + "/t/owo", a.sys + "/C/")
def go(i, h): print(h, caf(f(h), i, wait=70, wbenv="workbench", stuffdir=CAF + "/stuff", prep=prep if h != "wb" else pack), flush=True)
ts = [threading.Thread(target=go, args=x) for x in enumerate((sys.argv[3:] or ("zorro", "wb", "shell")))]
for t in ts: t.start(); time.sleep(.5)
for t in ts: t.join()
