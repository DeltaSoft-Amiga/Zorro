"""hang2.py - the steps that stop FS-UAE in the sync scene of monkey.py, a few at a time"""
from monkey import *
T = {
 "last": ["@click 382 568"], "opt+last": ["@click 331 183 CTRL", "@click 382 568"], "seg+last": ["SEG", "@click 382 568"],
 "wait+last": ["Wait 15", "@click 382 568"], "copy": ["Run >NIL: C:Copy RAM:z/link Work:smp CLONE", "Wait 2"],
 "menus+last": ["@menus", "@wins", "Status", "@click 382 568"], "ctx": ["@click 937 403 RIGHT", "@wait 8", "@click 979 492", "Wait 3", "@click 382 568"],
}
def ep(n, l):
    def fn(a):
        scene(a, "sync")
        try:
            for c in l: a.seg() if c == "SEG" else a.do(c, t=30)
            a.shot(OUT + "/h2-%s.png" % n)
            for _ in range(8): a.do("@wins", t=20)
            return "fine, smp: " + a.do("List Work:smp/l#? LFORMAT %n", t=20).strip()[:60]
        finally: pass
    return (n, fn)
T2 = {"copy": T["copy"], "last": T["last"], "copy-file": ["Run >NIL: C:Copy RAM:z/readme.txt Work:smp/lnew CLONE", "Wait 2"], "copy-noclone": ["Run >NIL: C:Copy RAM:z/readme.txt Work:smp/lnew", "Wait 2"], "echo": ["Echo >Work:smp/lnew x", "Wait 2"]}
if os.environ.get("NOMMU"): Amiga.mmu = lambda self: None
if len(sys.argv) > 1: T = T2
if __name__ == "__main__":
    for x, r, h in run([ep(n, l) for n, l in T.items()], setup, n=7, network_card="0"): print(x, "=>", r[:110])
