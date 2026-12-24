"""viewers.py - MultiView and TextEdit opened and closed with Esc while they load, without Zorro (AmigaOS 3.2 itself stops at .guide files)"""
from speed import *
from walk import *
def mk(ms):
    def t(a):
        a.do("Copy >NIL: Work:smp RAM:z ALL")
        sn = []
        for i in range(24):
            f = ("pic.jpg", "man.guide", "readme.txt", "pic.png")[i & 3]; a.do("Run >NIL: <NIL: SYS:Utilities/%s RAM:z/%s" % ("TextEdit" if f[0] == "r" else "MultiView", f))
            for _ in range(300):
                w = [v for v in a.wins() if v["t"].startswith("Loading") or "pic." in v["t"] or "Edit" in v["t"] or v["t"] == "Zorro"]
                if w: break
                time.sleep(.1)
            time.sleep(ms / 1000 * (i // 4)); sn.append(w[0]["t"] if w else "-")
            a.key("ESC"); time.sleep(4)
        return "alive after 24, seen " + repr(sn)
    return "mv%d" % ms, t
if __name__ == "__main__":
    for r in run([mk(k) for k in (0, 20, 40, 70, 110, 160)], sample, n=6): print("##", r[0], r[1][:300])
