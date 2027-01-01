"""inst.py OLD-small.lha [CASE...] - the package of now, made from an older one (release.sh needs more than a test machine has):
Install-Zorro with ZorroClip, which Zorro starts, and the older ZorroUpdate with it. Pictures in farm/out/inst-*.png"""
import shutil, subprocess, sys, time
from farm import *
P = FARM + "/pinst" + SET
CLIP = "WBStartup/ZorroClip"
def package():
    shutil.rmtree(P, ignore_errors=True); os.makedirs(P); subprocess.run(["lha", "xqf", os.path.abspath(sys.argv[1])], cwd=P, check=True)
    d = P + "/" + os.listdir(P)[0]; shutil.copytree(d, P + "/old"); os.rename(d, P + "/Zorro-new"); d = P + "/Zorro-new"
    for f in "Zorro Zorro.sftp Zorro.smb Zorro.text Zorro.tools ZorroMeter ZorroNet ZorroTheme ZorroUpdate ZorroClip ZorroDisk ZorroHistory ZorroShot ZorroKeys ZorroReport".split(): shutil.copy(ZORRO + "/" + f, d)
    for f in "Install-Zorro Zorro.guide Install-on-CaffeineOS".split(): shutil.copy(ZORRO + "/dist/" + f, d)
    for f in "ZorroClip ZorroDisk ZorroHistory ZorroShot ZorroKeys ZorroReport".split(): shutil.copy(ZORRO + "/dist/Zorro.info", d + "/" + f + ".info")
    for f in os.listdir(ZORRO + "/C"): shutil.copy(ZORRO + "/C/" + f, d + "/C/")
def same(x, y): return os.path.exists(x) and open(x, "rb").read() == open(y, "rb").read()
def need(what, got, want):
    if got != want: raise AssertionError("%s: %r, not %r" % (what, got, want))
def guard(f):
    def g(a):
        try: return f(a) or "PASS"
        except AssertionError as e: a.shot(OUT + "/inst-%s-fail.png" % f.__name__); return "FAIL " + str(e)
    return g
def samepic(a, n): return same(OUT + "/inst-%s-%02d.png" % (a.case, n), OUT + "/inst-%s-%02d.png" % (a.case, n - 1))
def runs(a): return "ZorroClip" in a.do("Status")
def installer(a, level="NOVICE"):
    """goes on with every page as it stands"""
    a.do("CD Work:Zorro-new", "Run >NIL: <NIL: SYS:System/Installer SCRIPT Install-Zorro APPNAME Zorro MINUSER %s DEFUSER %s" % (level, level)); time.sleep(4); n = 0; b = time.time()
    while time.time() - b < 60:
        if "installer" not in a.do("Status").lower(): return n
        w = [w for w in a.wins() if w["t"].startswith("Install-Zorro")]; n += 1; a.shot(OUT + "/inst-%s-%02d.png" % (a.case, n))
        if w: a.click(*((w[0]["x"] + 40, w[0]["y"] + w[0]["h"] - (37 if n == 3 and level != "NOVICE" else 23)) if n < 2 or not samepic(a, n) else (w[0]["x"] + 224, w[0]["y"] + w[0]["h"] - 9)))     # Proceed; alone it is in the middle, where Help is else
        time.sleep(1); a.do("@move 5 400")
    raise AssertionError("the installer did not end: %s" % a.wins())
def begin(a, name):
    a.case = name; shutil.rmtree(a.work + "/Zorro-new", ignore_errors=True); shutil.copytree(P + "/Zorro-new", a.work + "/Zorro-new")
    for f in ("Utilities/ZorroClip", "Utilities/ZorroClip.info", CLIP, CLIP + ".info"):
        if os.path.exists(a.sys + "/" + f): os.remove(a.sys + "/" + f)
def fresh(a):
    """nobody asked for it: copied, not started"""
    begin(a, "fresh"); n = installer(a); need("program", same(a.sys + "/Utilities/ZorroClip", ZORRO + "/ZorroClip"), True); need("icon", os.path.exists(a.sys + "/Utilities/ZorroClip.info"), True); need("tools", [t for t in "ZorroDisk ZorroHistory ZorroShot ZorroKeys ZorroReport".split() if not same(a.sys + "/Utilities/" + t, ZORRO + "/" + t) or not os.path.exists(a.sys + "/Utilities/" + t + ".info")], [])
    need("start", os.path.exists(a.sys + "/" + CLIP), False); return "PASS %d pages" % n
def keep(a):
    """Zorro starts it, also after the machine starts again, and only once; the menu ends it, and it stays away"""
    begin(a, "keep"); installer(a); z = lambda: [l for l in a.do("Status").splitlines() if "ZorroClip" in l]; a.stop(); a.start(90); time.sleep(12); need("runs after the start", len(z()), 1); a.shot(OUT + "/inst-keep-boot.png")
    a.do("Run >NIL: <NIL: SYS:Utilities/Zorro SYS:"); time.sleep(4); need("a second Zorro", len(z()), 1); a.do("SYS:Utilities/ZorroClip KEEP"); time.sleep(1); need("KEEP", len(z()), 1)
    m = [m for m in a.menus() if m["t"].startswith("Copy, Paste in All")]; need("menu", len(m), 1); a.shot(OUT + "/inst-keep-zorro.png"); a.pick(m[0]["m"], m[0]["i"], m[0]["s"]); time.sleep(3); need("off", len(z()), 0)
    a.stop(); a.start(90); time.sleep(12); need("Zorro is there", a.rx("VERSION")[:2] != "", True); need("off after the start", len(z()), 0)
    a.rx("CMD CLIPKEYS"); time.sleep(3); need("on", len(z()), 1); a.do("SYS:Utilities/ZorroClip QUIT"); time.sleep(1); need("QUIT", len(z()), 0); a.do("SYS:Utilities/ZorroClip QUIT", "Wait 1"); need("QUIT with none", len(z()), 0)
def pages(a):
    """every question, as the user sees it"""
    begin(a, "pages"); n = installer(a, "AVERAGE"); return "PASS %d pages" % n
def update(a):
    """the ZorroUpdate of the older version puts it in, while one runs too"""
    begin(a, "update"); u = a.sys + "/Utilities/"
    for f in os.listdir(P + "/old"):
        if f.startswith("Zorro") and f != "Zorro-Startup.info": shutil.copy(P + "/old/" + f, u + f)
    r = a.do("CD Work:", "C:LhA -r -a -q a Work:Zorro-new.lha Zorro-new", t=120); f = lambda s: a.do("FailAt 99", "SYS:Utilities/ZorroUpdate " + s, t=200).strip()[-150:]
    r = f("FILE Work:Zorro-new.lha"); need("program: " + r, same(u + "ZorroClip", ZORRO + "/ZorroClip"), True); need("icon", os.path.exists(u + "ZorroClip.info"), True); need("Zorro", same(u + "Zorro", ZORRO + "/Zorro"), True)
    a.do("Run >NIL: <NIL: SYS:Utilities/ZorroClip", "Wait 2"); need("runs", runs(a), True); r2 = f("FILE Work:Zorro-new.lha"); need("again, while it runs: " + r2, same(u + "ZorroClip", ZORRO + "/ZorroClip"), True); need("still runs", runs(a), True)
    r3 = f("RESTORE"); need("left over", [x for x in os.listdir(u) if x.endswith(".new")], []); return "PASS %s | %s | %s" % (r, r2, r3)
if __name__ == "__main__":
    package(); c = [f for f in (fresh, keep, pages, update) if not sys.argv[2:] or f.__name__ in sys.argv[2:]]
    for x, r, h in sorted(run([(f.__name__, guard(f)) for f in c], lambda a: None, n=len(c), network_card="0")): print(x, "=>", r[:600], "\n     HITS " + h[:500] if h else "")
