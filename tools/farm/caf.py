"""caf.py - CaffeineOS as a test machine: its system partition as a drawer (~/Amiga/caffeine/sys, unpacked from the user's own
card), its second partition from a copy of the card (caffeine.hdf) that each machine only reads"""
from farm import *
import farm, subprocess
CAF = H + "/Amiga/caffeine"
class Caf(Amiga):
    rom, wbenv = CAF + "/fat/ROMS/caffeine_NOjingle.rom", "workbench"
    stuff = False       # Stuff: too, a copy that is written to: one machine at a time
    stuffdir = None     # or a drawer of the host as Stuff:, for many machines
    prep = None         # a function() that changes the system before it starts
    def reset(self):
        self.stop(); shutil.rmtree(self.dir, ignore_errors=True); os.makedirs(self.dir)
        subprocess.run(["cp", "-a", "--reflink=auto", CAF + "/sys", self.sys], check=True); os.makedirs(self.work)
        for f in ("zagent", "zwatch"): shutil.copy(os.path.dirname(os.path.abspath(__file__)) + "/" + f, self.work + "/" + f)
        shutil.copy(BASE + "/Work/zz.rexx", self.work + "/")
        open(self.sys + "/Prefs/Env-Archive/WBENV", "w").write(self.wbenv)
        with open(self.sys + "/S/User-Startup", "ab") as f: f.write(b"\nStack 32768\nAssign sdh1: Stuff:\nAssign Storage: Stuff:\nRun >NIL: <NIL: Work:zagent Work:\nRun >NIL: <NIL: Work:zwatch Work:\n")
        self.conf.update(kickstart_file=self.rom, hard_drive_0_label="CaffeineOS", hard_drive_1_label="Work")
        self.conf.pop("network_card", None)
        if self.stuff: self.conf["hard_drive_2"] = CAF + "/caffeine.hdf"
        elif self.stuffdir: self.conf.update(hard_drive_2=self.stuffdir, hard_drive_2_label="Stuff")
        else: os.makedirs(self.dir + "/Stuff/Developer"); self.conf.update(hard_drive_2=self.dir + "/Stuff", hard_drive_2_label="Stuff")
        if self.prep: self.prep()
    def mmu(self): pass
    def watch(self): time.sleep(8)
def caf(fn, no=0, name="cf", wait=150, **k):
    c = Caf(name + str(no), 20 * 22 + no)
    for a, b in k.items(): setattr(c, a, b if a != "prep" else (lambda b=b: b(c)))
    try: c.reset(); c.start(wait); c.watch(); return fn(c)
    except Dead as e: c.shot(OUT + "/caf-dead%d.png" % no); return "DEAD %s" % e
    finally: c.stop()
if __name__ == "__main__":
    def look(a):
        a.shot(OUT + "/caf-%s.png" % a.wbenv); return a.do("Version", "Version intuition.library", "Version workbench.library", "Version icon.library", "Info", "Status", "Echo $BOARDNAME $AMIGANAME $CHIPSET $WBENV", "List DEVS:Monitors", "version uaegfx.card file", "version LIBS:Picasso96API.library", "@wins", t=40)
    import threading
    ts = [threading.Thread(target=lambda i=i, w=w: print("==", w, "\n", caf(look, i, wbenv=w, stuff=i == 0), flush=True)) for i, w in enumerate(sys.argv[1:] or ["workbench", "dopus"])]
    [t.start() for t in ts]; [t.join() for t in ts]
