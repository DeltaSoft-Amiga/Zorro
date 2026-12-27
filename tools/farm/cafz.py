"""cafz.py - Zorro inside CaffeineOS (AmigaOS 3.9): does it start, and what does it look like"""
from caf import *
def put(a):
    for f in ("Zorro", "Zorro.sftp", "Zorro.smb", "Zorro.text", "Zorro.tools", "ZorroNet", "ZorroMeter", "ZorroTheme", "ZorroUpdate"): shutil.copy(ZORRO + "/" + f, a.sys + "/Utilities/" + f)
def put47(a):
    """the same with the ReAction classes and gadgets of AmigaOS 3.2"""
    put(a); n = 0
    for d, _, fs in os.walk(BASE + "/SYS/Classes"):
        for f in fs:
            if f.endswith((".gadget", ".image", ".class")): shutil.copy(d + "/" + f, a.sys + "/Classes/" + os.path.relpath(d, BASE + "/SYS/Classes") + "/" + f); n += 1
def go(tag):
    def f(a):
        o = [a.do("Stack 32768", "Run >Work:z.out *>Work:z.err <NIL: SYS:Utilities/Zorro SYS:", "Wait 8", "@wins", t=40)]
        a.shot(OUT + "/caf-%s-win.png" % tag); o.append("PATH " + a.rx("PATH", "COUNT", "STATUS"))
        a.rx("CMD VIEWICONS"); a.do("Wait 3"); a.shot(OUT + "/caf-%s-icons.png" % tag); a.rx("CMD VIEWLIST", "CMD SPLITV"); a.do("Wait 2"); a.shot(OUT + "/caf-%s-split.png" % tag)
        a.rx("QUIT"); o.append(a.do("Wait 2", "Type Work:z.out", "Run >NIL: <NIL: SYS:Utilities/Zorro DESKTOP", "Wait 8", "@wins", t=40)); a.shot(OUT + "/caf-%s-desk.png" % tag); return "\n".join(o)
    return f
import threading
def one(i, tag, ch): print("==", tag, "\n", caf(go(tag), i, wait=60, prep=ch), flush=True)
if __name__ == "__main__":
    ts = [threading.Thread(target=one, args=x) for x in ((0, "c45", put), (1, "c47", put47))]; [t.start() for t in ts]; [t.join() for t in ts]
