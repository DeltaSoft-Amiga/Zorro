"""cafp.py - every program of the Programs menu started from the Zorro desktop of CaffeineOS, with the real Stuff: disk
(cafp.py [SECTION|NAME...]); Stuff: is ~/Amiga/caffeine/stuff, the drawers of the programs unpacked with pfs3"""
from cafi import *
import re
SKIP = ("X-Copy", "Restart...", "Back to Magellan...")
def entries():
    r = []; sec = ""
    for l in open(ZORRO + "/dist/caffeine/Programs"):
        l = l.strip()
        if l.startswith("["): sec = l[1:-1]
        elif "=" in l and l[0] != ";": r.append((sec, *[x.strip() for x in l.split("=", 1)]))
    return r
def zorro_only(a):
    pack(a)
    for f in ("Zorro", "ZorroNet", "ZorroMeter"): shutil.copy(ZORRO + "/" + f, a.sys + "/Utilities/")
    os.makedirs(a.sys + "/Prefs/Env-Archive/Zorro", exist_ok=True); shutil.copy(ZORRO + "/dist/caffeine/Programs", a.sys + "/Prefs/Env-Archive/Zorro/")
    shutil.copy(ZORRO + "/dist/caffeine/Startup", a.sys + "/WBStartup/Zorro"); shutil.copy(ZORRO + "/dist/caffeine/Startup.info", a.sys + "/WBStartup/Zorro.info")
class CafZ(Caf):
    """for the tests made for AmigaOS 3.2: Zorro installed, not started; the programs' drawers in Stuff:"""
    stuffdir = CAF + "/stuff"
    def mmu(self): self.conf["jit_compiler"] = int(os.environ.get("CAF_JIT", 1))     # with it FS-UAE loses an answer of its host disks now and then; without it CaffeineOS does not start
    def prep(self):
        zorro_only(self); shutil.rmtree(self.work + "/Z")
        for f in ("Zorro", "Zorro.info"): os.remove(self.sys + "/WBStartup/" + f)
        self.install()
        for r, _, fs in os.walk(self.sys):              # the owner's Wi-Fi and server passwords: not for pictures
            for f in fs:
                if f.lower().startswith(("wireless.prefs", "smbfs_password")) or f.lower().endswith("password"): os.remove(r + "/" + f)
        f = self.sys + "/WBStartup/Finish"; b = open(f, "rb").read()        # no dock: random clicks would start its programs
        assert b"WBDock2/WBDock" in b; open(f, "wb").write(b"\n".join(l for l in b.split(b"\n") if b"WBDock2/WBDock" not in l))
    def watch(self):
        time.sleep(8); d = self.sys + "/WBStartup"      # nor its patches a second time
        for f in os.listdir(d):
            if not f.startswith("Disabled"): shutil.rmtree(d + "/" + f) if os.path.isdir(d + "/" + f) else os.remove(d + "/" + f)
def each(todo):
    def f(a):
        while todo:
            sec, name, cmd = todo[0]; todo.pop(0)
            if name in SKIP: continue
            m = a.menus(); x = [x for x in m if x["t"] == name and x["menu"] == "Programs"]
            if not x: a.click(900, 690); time.sleep(.5); m = a.menus(); x = [x for x in m if x["t"] == name and x["menu"] == "Programs"]
            if not x: todo.insert(0, (sec, name, cmd)); print("no menu; screen", a.do("@wins")[:300]); return "again"
            w0 = [(w["t"], w["w"]) for w in a.wins()]; tk0 = a.do("Status").count("\n"); a.pick(x[0]["m"], x[0]["i"], x[0]["s"]); a.do("Wait 7", t=40)
            s = a.do("@wins"); w = [(y["t"], y["w"]) for y in a.wins()]; new = [t for t, k in w if (t, k) not in w0]
            print("%-12s %-24s %s" % (sec, name, "; ".join(new)[:120] or "(no new window) " + s.split("\n")[0]), flush=True)
            a.shot(OUT + "/caf-p-%s.png" % re.sub(r"\W+", "_", sec + "_" + name))
            return "next"
    return f
def one(k, q, lock):
    while True:
        with lock:
            if not q: return
            e = q.pop(0)
        for go in range(2):
            r = caf(each([e]), k, wait=70, wbenv="workbench", prep=zorro_only, name="cp", stuffdir=CAF + "/stuff")
            if r == "next": break
        else: print("== %s %s: %s" % (e[0], e[1], r), flush=True)
if __name__ == "__main__":
    import threading
    q = [e for e in entries() if not sys.argv[1:] or e[0] in sys.argv[1:] or e[1] in sys.argv[1:]]; lock = threading.Lock()
    ts = [threading.Thread(target=one, args=(k, q, lock)) for k in range(14)]
    for t in ts: t.start(); time.sleep(.4)
    for t in ts: t.join()
