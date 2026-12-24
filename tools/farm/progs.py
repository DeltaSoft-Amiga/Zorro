"""progs.py - the Programs menu on AmigaOS 3.2: made by Edit Programs Menu, used, changed while the desktop runs, and broken files"""
from speed import *
SPOT = (1270, 700)      # the desktop, never under a window here
def titles(a): return [w["t"] for w in a.wins() if w["t"]]
def items(a):
    a.click(*SPOT); time.sleep(.5); return [m for m in a.menus() if m["menu"] == "Programs"]
def pick(a, t, menu=None):
    a.click(*SPOT); time.sleep(.5); m = [m for m in a.menus() if m["t"] == t and (not menu or m["menu"] == menu)]
    if not m: return "NO " + t
    a.pick(m[0]["m"], m[0]["i"], m[0]["s"]); a.do("Wait 5", t=40); return t + " -> " + str(titles(a))
def write(a, s, enc="latin-1"):
    open(a.sys + "/Prefs/Env-Archive/Zorro/Programs", "wb").write(s.encode(enc)); a.do("Run >NIL: C:List >NIL:"); a.do("NewShell >NIL: CON:0/300/300/80/x", "Wait 2"); a.click(*SPOT); a.do("Wait 3")
def main():
    a = Amiga("pr0", 402); a.reset(); a.start(60); time.sleep(8); shutil.rmtree(a.sys + "/Prefs/Env-Archive/Zorro/Programs", ignore_errors=True)
    a.do("Run >NIL: <NIL: SYS:Utilities/Zorro DESKTOP", "Wait 8", t=40)
    print("before:", len(items(a))); print(pick(a, "Edit Programs Menu...")); a.shot(OUT + "/pr-edit.png")
    a.do("Wait 2"); m = items(a); a.do("Wait 2"); m = items(a); print("made:", [x["t"] for x in m])
    for t in ("Calculator", "All Settings", "Shell", "Fonts"): print(pick(a, t, "Programs"))
    m0 = a.mem()
    for name, s in (("one", "[A]\nX = WB SYS:Tools/Nothing\n"), ("empty", ""), ("junk", "\n[\n]\n=\n= x\nx =\n--\n[]\n[-]\n--\n[B]\n[C]\n--"), ("long", "[L]\n" + "Name%s = Echo %s\n" % ("n" * 300, "y" * 900)),
                    ("many", "[-]\n" + "".join("[S%d]\n" % i + "".join("p%d = Echo %d\n" % (j, j) for j in range(12)) for i in range(40))), ("no newline", "Say = Echo hello")):
        write(a, s); m = items(a); print(name, ":", len(m), [x["t"][:12] for x in m][:5]); a.shot(OUT + "/pr-%s.png" % name[:4])
    print(pick(a, "Say", "Programs")); a.shot(OUT + "/pr-say.png")
    write(a, "X = WB SYS:Tools/Nothing\nY = OPEN Nowhere:x\n"); print(pick(a, "X", "Programs")); a.shot(OUT + "/pr-x.png"); print("memory", (m0 - a.mem()) // 1024, "K"); a.stop()
main()
