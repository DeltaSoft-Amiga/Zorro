"""boot.py SYSTEM... - how long each system takes from power on to a desktop that answers and a screen that is still.
All on the same emulated A4000 (68040, JIT, uaegfx 1280x720). Times are host seconds from the start of FS-UAE."""
import os, sys, time, threading, shutil, statistics, json, re
FARMDIR = os.path.expanduser("~/Zorro/tools/farm")
sys.path.insert(0, FARMDIR)
import farm
from farm import Amiga, Dead, ZORRO
from cafp import zorro_only      # before farm.BASE is changed: caf reads it when imported
from caf import Caf
from PIL import Image, ImageChops
from Xlib import X, display
H = os.path.expanduser("~")
OUT = os.environ.get("OUT", os.path.dirname(os.path.abspath(__file__)) + "/out")
os.makedirs(OUT, exist_ok=True)

BASELOCK = threading.Lock()
ZSTART = 'Run >NIL: "SYS:Utilities/Zorro" DESKTOP\n; wait until it watches for AppIcons, before the other WBStartup programs\nSYS:Rexxc/WaitForPort ZORRO.DESKTOP\n'

def mark_startup(a):
    """markers the host sees: s0 = first line of the Startup-Sequence (twice when 3.2 reloads its ROM), s1 = just before the desktop"""
    for n in os.listdir(a.sys + "/S"):
        if n.lower() == "startup-sequence": p = a.sys + "/S/" + n
    s = open(p, encoding="latin-1").read().split("\n")
    out = ["Echo >>Work:m.s0 x", "Version >>Work:m.ver"]
    for l in s:
        low = l.strip().lower()
        if low.startswith(("loadwb", "c:loadwb")) or ("dopus" in low and low.startswith(("run", "c:run"))): out.append("Echo >Work:m.s1 x")
        out.append(l)
    open(p, "w", encoding="latin-1").write("\n".join(out))

class Sys32(Amiga):
    base = H + "/Amiga/bench/b32"; zorro = False
    def reset(self):
        with BASELOCK: farm.BASE = self.base; Amiga.reset(self)
        for n in os.listdir(self.work):
            if n.startswith("m."): os.remove(self.work + "/" + n)
        shutil.copy(ZORRO + "/ZorroClip", self.sys + "/Utilities/ZorroClip")
        if self.zorro:
            open(self.sys + "/WBStartup/Zorro", "w").write(ZSTART); shutil.copy(ZORRO + "/dist/Zorro-Startup.info", self.sys + "/WBStartup/Zorro.info")
        mark_startup(self)
    def mmu(self): pass
    def watch(self): pass
class Sys39(Sys32):
    base = H + "/Amiga/bench/b39"

def caf_kind(desk):
    class C(Caf):
        wbenv = "dopus" if desk == "magellan" else "workbench"
        stuffdir = H + "/Amiga/caffeine/stuff"
        def reset(self):
            Caf.reset(self)
            if desk == "zorro": zorro_only(self)
            else:   # the same screen as the others (zorro_only does this too): uaegfx 1280x720
                shutil.copy(H + "/FS-UAE/Zorro-Test/SYS/Prefs/Env-Archive/Sys/screenmode.prefs", self.sys + "/Prefs/Env-Archive/Sys/screenmode.prefs.UAE")
            shutil.copy(ZORRO + "/ZorroClip", self.sys + "/Utilities/ZorroClip")
            mark_startup(self)
    return C

READY = {   # ARexx that returns when the desktop has come up and answers
  "wb": "do while ~show('P','WORKBENCH'); call delay(1); end\naddress WORKBENCH\n'GETATTR application.version'",
  "zorro": "do while ~show('P','ZORRO'); call delay(1); end\naddress ZORRO\ndo forever; 'BUSY'; if result = 0 then leave; call delay(1); end",
  "magellan": "do while ~show('P','DOPUS.1'); call delay(1); end\naddress DOPUS.1\n'dopus version'",
}
def kinds(name):
    os_, desk = name.split("-")
    if os_ == "caf": return caf_kind(desk), desk
    k = type("K", (Sys32 if os_ == "32" else Sys39,), dict(zorro=desk == "zorro"))
    return k, desk

class Watch(threading.Thread):
    """the host side: when each marker file appears or changes, and when the screen last changed"""
    def __init__(self, a, t0):
        super().__init__(daemon=True); self.a, self.t0, self.stop = a, t0, False
        self.marks = {}; self.changes = []
    def run(self):
        seen = {}; last = None; d = None
        while not self.stop:
            now = time.time() - self.t0
            try:
                for n in os.listdir(self.a.work):
                    if n.startswith("m.") and not n.endswith(".uaem"):
                        m = os.stat(self.a.work + "/" + n).st_mtime
                        if seen.get(n) != m: seen[n] = m; self.marks.setdefault(n[2:], []).append(round(m - self.t0, 2))
            except FileNotFoundError: pass
            try:
                if d is None: d = display.Display(self.a.disp)
                r = d.screen().root.get_image(0, 24, 1280, 576, X.ZPixmap, 0xffffffff)   # without the screen's title bar (clocks), and without the bottom, where FS-UAE shows its notices
                im = r.data
                if im != last: self.changes.append(round(now, 2)); last = im
            except Exception: d = None
            time.sleep(0.1)

def boot(name, no, wait_still=6, limit=150):
    k, desk = kinds(name)
    a = k("bt%d" % no, 60 + no)
    try:
        a.reset()
        t0 = time.time()
        w = Watch(a, t0); w.start()
        a.start(limit)                               # returns when zagent answers
        t_agent = time.time() - t0
        open(a.work + "/rdy.rexx", "w").write("/**/call addlib('rexxsupport.library', 0, -30, 0)\noptions results\n" + READY["wb" if desk == "wb" else desk] + "\naddress command 'Echo >Work:m.ready x'\n")
        a.do("Run >NIL: <NIL: SYS:Rexxc/RX Work:rdy.rexx")
        e = time.time() + limit
        while "ready" not in w.marks and time.time() < e: time.sleep(0.05)
        if "ready" not in w.marks: raise Dead("desktop never answered")
        while time.time() < e:                        # still for wait_still seconds
            if w.changes and time.time() - t0 - w.changes[-1] > wait_still and time.time() - t0 - w.marks["ready"][0] > wait_still: break
            time.sleep(0.2)
        w.stop = True; w.join()
        a.shot(OUT + "/boot-%s-%d.png" % (name, no))
        still = [c for c in w.changes]
        runs = open(a.work + "/m.s0").read().count("x"); ver = open(a.work + "/m.ver", encoding="latin-1").read().split("\n")
        return dict(name=name, agent=round(t_agent, 2), s0runs=runs, ver=[v for v in ver if v.strip()], marks=w.marks, still=still[-1] if still else None, nchanges=len(still))
    except Dead as e:
        try: a.shot(OUT + "/dead-%s-%d.png" % (name, no))
        except Exception: pass
        return dict(name=name, dead=str(e))
    finally:
        a.stop()

if __name__ == "__main__":
    names = sys.argv[1:]
    n = int(os.environ.get("N", 1))
    res = []
    lock = threading.Lock()
    def one(i, name):
        for tryno in range(3):
            r = boot(name, i); r["load"] = os.getloadavg()[0]
            if "dead" not in r: break
            print("RETRY", json.dumps(r), flush=True)
        with lock: res.append(r); print(json.dumps(r), flush=True)
    jobs = [(i, nm) for i, nm in enumerate([x for x in names for _ in range(n)])]
    par = int(os.environ.get("PAR", 1))
    for s in range(0, len(jobs), par):
        ts = [threading.Thread(target=one, args=j) for j in jobs[s:s + par]]
        [t.start() for t in ts]; [t.join() for t in ts]
    json.dump(res, open(OUT + "/boot-%d.json" % int(time.time()), "w"), indent=1)
