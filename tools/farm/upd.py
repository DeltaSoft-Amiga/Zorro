"""upd.py - ZorroUpdate from the package of an older version to the release on GitHub, and what can go wrong on the way
(upd.py OLD.lha NEW.lha [WORKERS]; NEW is what GitHub has)"""
import hashlib, os, re, shutil, subprocess, sys, time
from farm import *
OLD, NEW = [os.path.abspath(x) for x in sys.argv[1:3]]
NAMES = ["Zorro", "Zorro.sftp", "Zorro.smb", "Zorro.text", "Zorro.tools", "ZorroMeter", "ZorroNet", "ZorroTheme", "ZorroClip", "Zorro.guide"]
def unpack(f, d):
    shutil.rmtree(d, ignore_errors=True); os.makedirs(d); subprocess.run(["lha", "xqf", f], cwd=d, check=True); return d + "/" + os.listdir(d)[0]
P_OLD, P_NEW = unpack(OLD, FARM + "/pold"), unpack(NEW, FARM + "/pnew")
def md(p): return hashlib.md5(open(p, "rb").read()).hexdigest() if os.path.exists(p) else None
def state(a):
    """which version each file is"""
    r = {}
    for n in NAMES + ["C/" + c for c in ("zdel", "zdu", "zopen", "zps", "zsel")]:
        here = a.sys + "/" + (n if n[:2] == "C/" else "Utilities/" + n); m = md(here); o, w = md(P_OLD + "/" + n), md(P_NEW + "/" + n)
        r[n] = ("new" if m == w else "old" if m is None else "OTHER") if o is None else "none" if m is None else "same" if o == w == m else "new" if m == w else "old" if m == o else "OTHER"
    k = set(r.values()) - {"same"}; left = [f for f in os.listdir(a.sys + "/Utilities") + os.listdir(a.sys + "/C") if f.endswith((".new", ".lha")) or f == "swap"]
    left += ["swap"] if os.path.exists(a.sys + "/Utilities/Zorro-old/swap") else []
    return (k.pop() if len(k) == 1 else str(r)) + (" LEFT %s" % left if left else "")
def old(a):
    """the old version, and the ZorroUpdate of now next to it"""
    a.do("@break Zorro", "@break ZorroUpdate", "@break ZorroMeter"); time.sleep(1.5)
    shutil.rmtree(a.sys + "/Utilities/Zorro-old", ignore_errors=True)
    for n in NAMES:
        if os.path.exists(P_OLD + "/" + n): shutil.copy(P_OLD + "/" + n, a.sys + "/Utilities/" + n)
        elif os.path.exists(a.sys + "/Utilities/" + n): os.remove(a.sys + "/Utilities/" + n)       # a file of the new version only
    for c in os.listdir(P_OLD + "/C"): shutil.copy(P_OLD + "/C/" + c, a.sys + "/C/" + c)
    shutil.copy(ZORRO + "/ZorroUpdate", a.sys + "/Utilities/"); shutil.copy(NEW, a.work + "/n.lha")
def zu(a, args, t=200):
    b = time.time(); r = a.do("FailAt 99", "SYS:Utilities/ZorroUpdate " + args, 'Echo "RC=$RC"', t=t); return " ".join(l for l in r.split("\n") if l.strip())[-230:] + " (%.0f s)" % (time.time() - b)
def shell(a):
    old(a); return "\n   ".join([state(a), zu(a, "CHECK"), zu(a, "UPDATE", 300), state(a), zu(a, "CHECK"), zu(a, "RESTORE"), state(a)])
def file(a):
    old(a); r = [zu(a, "FILE Work:n.lha"), state(a), "restore " + zu(a, "RESTORE"), state(a)]
    d = bytearray(open(NEW, "rb").read()); d[300000] ^= 1; open(a.work + "/bad.lha", "wb").write(d); open(a.work + "/cut.lha", "wb").write(d[:200000]); open(a.work + "/txt.lha", "wb").write(b"hello" * 100)
    for n in ("bad", "cut", "txt", "none"): r += [n + ": " + zu(a, "FILE Work:%s.lha" % n), state(a)]
    return "\n   ".join(r)
def cut(a):
    """stopped in the middle of the change: half the files are in place"""
    old(a); u = a.sys + "/Utilities/"; os.makedirs(u + "Zorro-old"); l = []
    for i, n in enumerate(NAMES):
        l.append("PROGDIR:" + n)
        if i < 2: shutil.copy(P_NEW + "/" + n, u + n)
        else: shutil.copy(P_NEW + "/" + n, u + n + ".new")
        if i == 2: os.remove(u + n)
    for c in ("zdel", "zdu", "zopen", "zps", "zsel"): shutil.copy(P_NEW + "/C/" + c, a.sys + "/C/" + c + ".new"); l.append("C:" + c)
    open(u + "Zorro-old/swap", "w").write("\n".join(l) + "\nend\n"); r = [state(a), zu(a, "CHECK"), state(a)]
    old(a); os.makedirs(u + "Zorro-old"); open(u + "Zorro-old/swap", "w").write("PROGDIR:Zorro\nPROGDIR:Zor"); shutil.copy(P_NEW + "/Zorro", u + "Zorro.new"); r += ["list cut: " + zu(a, "CHECK"), state(a)]
    return "\n   ".join(r)
def use(a):
    """a file held open; Zorro and its desktop running"""
    old(a); r = []
    a.do("Run >NIL: <NIL: Type SYS:Utilities/Zorro.guide TO CON:0/20/300/90/x/WAIT/AUTO", "Run >NIL: <NIL: SYS:Utilities/MultiView SYS:Utilities/Zorro.guide"); time.sleep(8)
    r += ["guide open: " + zu(a, "FILE Work:n.lha"), state(a)]; a.do("@break MultiView", "@break Type"); time.sleep(2)
    a.do("Run >NIL: <NIL: SYS:Utilities/Zorro DESKTOP"); time.sleep(12); a.do("Run >NIL: <NIL: SYS:Utilities/ZorroMeter"); time.sleep(5); w0 = [w["t"] for w in a.wins()]; r += [str(w0), "desktop on: " + zu(a, "FILE Work:n.lha"), state(a)]
    time.sleep(14); a.shot(OUT + "/upd-use.png"); r.append(str([w["t"] for w in a.wins()])); r.append(a.rx("VERSION")); a.do("Version SYS:Utilities/Zorro"); return "\n   ".join(r)
def nossl(a):
    old(a); r = []; a.do("Assign LIBS: AmiSSL:Libs REMOVE", "Avail FLUSH >NIL:"); r.append("no AmiSSL: " + zu(a, "CHECK"))
    a.do("Assign LIBS: AmiSSL:Libs ADD"); d = a.do("Date"); a.do("Date 01-Jan-04 10:00:00"); r.append("year 2004: " + zu(a, "CHECK"))
    a.do("SetDate >NIL: RAM:x", "Date 24-Dec-26 16:00:00", "Rename AmiSSL:Certs AmiSSL:Certx"); r.append("no certs: " + zu(a, "CHECK")); a.do("Rename AmiSSL:Certx AmiSSL:Certs")
    a.do("Run >NIL: <NIL: NetShutdown"); time.sleep(8); r.append("no net: " + zu(a, "CHECK")); r.append(state(a)); return "\n   ".join(r)
def gui(a):
    """with the mouse: Check Now, Update, Go Back"""
    old(a); a.do("Run >NIL: <NIL: SYS:Utilities/ZorroUpdate"); time.sleep(6); a.shot(OUT + "/upd-1.png"); r = []
    def but(k):
        w = next(w for w in a.wins() if w["t"] == "ZorroUpdate"); bw = (w["w"] - 16) / 5; a.click(int(w["x"] + 8 + bw * (k + .5)), w["y"] + w["h"] - 16)
    def until(f, t):
        b = time.time()
        while time.time() - b < t:
            time.sleep(1)
            if f(): break
        return "%.0f s" % (time.time() - b)
    ask = lambda: [w for w in a.wins() if w["t"] == "ZorroUpdate" and w["h"] < 130]
    but(0); time.sleep(5); a.shot(OUT + "/upd-2.png"); r.append("looked after " + until(lambda: "Latest" in a.do("Status") or True, 1)); time.sleep(40); a.shot(OUT + "/upd-3.png"); but(1); time.sleep(3); a.shot(OUT + "/upd-4.png"); q = ask()
    if not q: return "no question; " + str(a.wins())
    a.click(q[0]["x"] + 40, q[0]["y"] + q[0]["h"] - 12); time.sleep(20); a.shot(OUT + "/upd-5.png"); r.append("installed after " + until(lambda: state(a) == "new", 200)); time.sleep(5); a.shot(OUT + "/upd-6.png"); r.append(state(a))
    but(3); time.sleep(3); q = ask(); a.shot(OUT + "/upd-7.png")
    if q: a.click(q[0]["x"] + 40, q[0]["y"] + q[0]["h"] - 12); r.append("back after " + until(lambda: state(a) == "old", 90)); time.sleep(4); a.shot(OUT + "/upd-8.png")
    but(0); time.sleep(4); but(4); time.sleep(5); a.shot(OUT + "/upd-9.png"); r.append(state(a)); return "; ".join(r)
if __name__ == "__main__":
    t = time.time(); res = run([(f.__name__, f) for f in (shell, file, cut, use, nossl, gui)], lambda a: None, n=int(sys.argv[3]) if len(sys.argv) > 3 else 6)
    print("%d done in %d s" % (len(res), time.time() - t))
    for n, r, h in sorted(res): print("##", n, "\n  ", r, "\n     HIT " + h[:900] if h else "")
