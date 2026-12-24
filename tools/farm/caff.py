"""caff.py - the same things started by CaffeineOS's own WBRun and by Zorro, from another drawer: do they behave alike?"""
from cafp import *
T = sys.argv[1:] or ["SYS:Prefs/Font", "Stuff:Tools/ImageMount/VirtualCD"]
def f(cmd, tag):
    def g(a): a.do("CD SYS:", cmd, "Wait 8", t=40); a.shot(OUT + "/caf-f-%s.png" % tag); return "; ".join(w["t"] for w in a.wins())
    return g
import threading
def go(i, t, z):
    tag = "%d%s" % (i, "zw"[z]); c = ('C:WBRun "%s"' % t) if z else 'C:zopen "%s"' % t
    print(tag, t, "->", caf(f(c, tag), i * 2 + z, wait=70, wbenv="workbench", prep=(lambda a: (zorro_only(a), [shutil.copy(ZORRO + "/C/" + x, a.sys + "/C/") for x in os.listdir(ZORRO + "/C")])), name="cp", stuffdir=CAF + "/stuff")[:200], flush=True)
ts = [threading.Thread(target=go, args=(i, t, z)) for i, t in enumerate(T) for z in (0, 1)]
for t in ts: t.start(); time.sleep(.4)
for t in ts: t.join()
