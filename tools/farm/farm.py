#!/usr/bin/env python3
"""farm.py - several test Amigas at once, each with disks, screen and pointer of its own.

An Amiga is a copy of ~/FS-UAE/Zorro-Test in ~/Amiga/farm/<name> (thrown away
and made again by reset()), run by FS-UAE in an Xvfb of its own.
"""
import atexit, os, shutil, signal, subprocess, sys, time
from Xlib import X, display
from PIL import Image

H = os.path.expanduser("~")
FARM = os.environ.get("FARM_DIR", H + "/Amiga/farm")       # another one: what two people do there does not meet
BASE = os.environ.get("FARM_BASE", H + "/FS-UAE/Zorro-Test")
ZORRO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))     # the tree this file is in
XVFB = H + "/Amiga/tools/xvfb/root/usr/bin/Xvfb"
if not os.path.exists(XVFB):
    XVFB = shutil.which("Xvfb") or XVFB
KEYS = dict(ESC=0x45, RET=0x44, TAB=0x42, DEL=0x46, BS=0x41, UP=0x4C, DOWN=0x4D, RIGHT=0x4E, LEFT=0x4F,
            HELP=0x5F, SPACE=0x40, F1=0x50, F2=0x51, F3=0x52, F4=0x53, F5=0x54, F6=0x55, F7=0x56, F8=0x57,
            F9=0x58, F10=0x59)
SHIFT, CTRL, ALT, AMIGA = 0x1, 0x8, 0x10, 0x80
CONF = dict(cpu="68040", chip_memory=2048, fast_memory=8192, motherboard_ram=65536, zorro_iii_memory=262144,
            accelerator_memory=262144, graphics_card="uaegfx", graphics_memory=16384, network_card="a2065",
            jit_compiler=1, jit_memory="indirect",
            kickstart_file=H + "/FS-UAE/kickstart/amiga-os-310-a4000.rom")

# FARM_68020=1: an A1200 as sold, with a 68020 at 14 MHz and 64 MB of fast RAM: every chip at its real
# speed, its own screen, AmigaOS 3.2 with a TCP/IP stack and AmiSSL (mkbase68.sh). No MMU: no watchers
REAL = os.environ.get("FARM_68020")
if REAL:
    BASE = H + "/Amiga/base68"
    CONF = dict(amiga_model="A1200", cpu="68020", chip_memory=1024, zorro_iii_memory=65536, accuracy=1,
                uae_cpu_speed="real", uae_cycle_exact="true", uae_cpu_24bit_addressing="false", jit_compiler=0,
                network_card="a2065", floppy_drive_speed=100,
                kickstart_file=H + "/FS-UAE/kickstart/Kickstart v3.1 rev 40.68 (1993)(Commodore)(A1200).rom")


SW, SH = (640, 256) if REAL else (1280, 720)        # the screen
if REAL:        # what takes a second there needs two here
    class _Slow:
        def __getattr__(self, n): return getattr(_time, n)
        def sleep(self, s): _time.sleep(s * 2.2 if .25 < s < 10 else s)
    _time = time; time = _Slow()


SET = os.environ.get("FARM_SET", "")        # a letter: a second round next to the first, with machines of its own
ALL = []        # the machines of this run: none is left behind when it is stopped


def _away(*a):
    for m in ALL: m.stop()
    if a: os._exit(1)


atexit.register(_away)
signal.signal(signal.SIGTERM, _away)


class Dead(Exception):
    pass


class Amiga:
    def __init__(self, name, no, **conf):
        self.name, self.disp = name, ":%d" % (int(os.environ.get("FARM_DISPLAY", 100)) + no)
        self.dir = os.path.join(FARM, name)
        self.work, self.sys = self.dir + "/Work", self.dir + "/SYS"
        self.conf = dict(CONF, **conf)
        self.p = self.x = self.d = None
        self.trace = []
        ALL.append(self)

    # --- life ---------------------------------------------------------
    def reset(self):
        self.stop()
        os.makedirs(self.dir, exist_ok=True)               # (only what differs is written, by contents: many machines at once are too much for a disk)
        subprocess.run(["rsync", "-a", "--checksum", "--delete", BASE + "/SYS", BASE + "/Work", self.dir + "/"], check=True)
        for f in os.listdir(self.work):
            if f.split(".")[0] in ("cmd", "kmd", "job"):
                os.remove(os.path.join(self.work, f))
        self.install()
        shutil.copy(os.path.dirname(os.path.abspath(__file__)) + "/zagent", self.work + "/zagent")
        shutil.copy(os.path.dirname(os.path.abspath(__file__)) + "/zwatch", self.work + "/zwatch")
        for f in os.listdir(self.sys + "/WBStartup"):      # Zorro is started by the tests
            if f.startswith("Zorro"):
                os.remove(self.sys + "/WBStartup/" + f)
        with open(self.work + "/autorun", "w") as f:
            f.write("Run >NIL: SYS:System/RexxMast\nStack 32768\nRun >NIL: <NIL: Work:zagent Work:\nRun >NIL: <NIL: Work:zwatch Work:\n")

    def mmu(self):
        """a machine that watches every access to memory (MuForce, MuGuardianAngel)"""
        if REAL or os.environ.get("FARM_NOMMU"): return
        mu = H + "/Amiga/third_party/mu/"
        self.conf.update(jit_compiler=0, uae_mmu_model="68040")
        for f in ("mmu", "68040", "680x0", "disassembler"):
            shutil.copy(mu + "MMULib/MMULib/Libs/%s.library" % f, self.sys + "/Libs/")
        for f in ("MuForce/MuForce/Contributions/SegTracker/SegTracker", "MuForce/MuForce/MuTools/MuForce",
                  "MuGuardianAngel/MuGuardianAngel/MuTools/MuGuardianAngel"):
            shutil.copy(mu + f, self.sys + "/C/")

    def watch(self):
        for _ in range(60):             # not while Workbench is still starting
            if "Workbench" in self.do("Status"): break
            time.sleep(.5)
        time.sleep(3)
        if REAL or os.environ.get("FARM_NOMMU"): return
        self.do("Run >NIL: <NIL: C:SegTracker", "Run >NIL: <NIL: C:MuForce STACKLINES=24 FILE=Work:mf.log", "Wait 2",
                "Run >NIL: <NIL: C:MuGuardianAngel TOMUFORCE SHOWHUNK NAMETAG", "Wait 2")

    def hits(self):
        try:
            return open(self.work + "/mf.log", encoding="latin-1").read()
        except FileNotFoundError:
            return ""

    def seg(self, prog="Zorro"):
        """remember where the running program is (its first hunk)"""
        self.segs = getattr(self, "segs", {})
        t = self.do("@seg " + prog)
        self.segs[prog] = [(int(l.split()[1], 16), int(l.split()[1], 16) + int(l.split()[2])) for l in t.splitlines() if l.startswith("SEG")]

    def where(self, text, prog="Zorro"):
        """the places in our own programs (function+offset) among the numbers of a MuForce report"""
        nm = subprocess.run([H + "/opt/amiga/bin/m68k-amigaos-nm", "-n", ZORRO + "/build/sym/" + prog],
                            capture_output=True, text=True).stdout
        syms = [(int(l.split()[0], 16), l.split()[2]) for l in nm.splitlines() if len(l.split()) == 3 and l.split()[1] in "tT" and not l.split()[2].startswith(("L", ".", "gcc"))]
        import re
        nums = []
        for n in re.findall(r"\b[0-9A-Fa-f]{8}\b", text):
            if n not in nums and int(n, 16) > 0x4100000: nums.append(n)
        out = []
        base = self.segs.get(prog)
        sz = [int(subprocess.run([H + "/opt/amiga/bin/m68k-amigaos-size", ZORRO + d + prog], capture_output=True,
                                 text=True).stdout.split("\n")[1].split()[0]) for d in ("/", "/build/sym/")]
        syms = [(o + sz[0] - sz[1], n) for o, n in syms]      # crt0 differs a little
        for n in nums:
            for lo, hi in base or []:
                o = int(n, 16) - lo
                if 0 <= o < min(hi - lo, syms[-1][0] + 9999):
                    c = [s for s in syms if s[0] <= o]
                    if c: out.append("%s+%x" % (c[-1][1], o - c[-1][0]))
        return out

    def tasks(self, names="zorro zagent input.device workbench".split()):
        """what the tasks wait for, also when nothing else answers (after seg())"""
        o = self.work + "/dump.out"
        if os.path.exists(o): os.remove(o)
        open(self.work + "/dump", "w").close()
        for _ in range(40):
            time.sleep(.25)
            if os.path.exists(o) and os.path.getsize(o): break
        else: return "(no answer from zwatch either)"
        time.sleep(.5)
        out = []
        for b in ("\n" + open(o, encoding="latin-1").read()).split("\nTASK ")[1:]:
            head, _, st = b.partition("\n")
            mine = any(x in head.split("|")[1].lower() for x in names)
            if mine or "READY" in head:
                out.append(head + "\n      " + " ".join(self.where(st)[:24] if getattr(self, "segs", {}).get("Zorro") else []) + ("" if "orro" in head else "\n" + st[:300]))
        return "\n".join(out)

    def frozen(self):
        """the same from outside, out of the emulator's memory, when the machine answers nothing"""
        import struct
        pid, mem, base = self.p.pid, None, None
        for l in open("/proc/%d/maps" % pid):
            p = l.split(); lo, hi = [int(x, 16) for x in p[0].split("-")]
            if "rw" not in p[1] or not 0x100000 <= hi - lo <= 0x50000000: continue
            with open("/proc/%d/mem" % pid, "rb", 0) as m:
                for at in range(lo, hi, 1 << 24):
                    try: m.seek(at); b = m.read(min(hi, at + (1 << 24) + 64) - at)
                    except OSError: break
                    i = b.find(b"ZwAtChMegIc!")
                    while i >= 0:
                        me, = struct.unpack(">I", b[i + 12:i + 16])
                        if 0x1000 < me < 0x60000000 and not me & 1: base = at + i - me; break
                        i = b.find(b"ZwAtChMegIc!", i + 1)
                    if base is not None: break
            if base is not None: break
        if base is None: return "(no zwatch in its memory)"
        f = open("/proc/%d/mem" % pid, "rb", 0)
        def rd(a, n):
            f.seek(base + a); return f.read(n)
        def L(a, n=1):
            v = struct.unpack(">%dI" % n, rd(a, 4 * n)); return v if n > 1 else v[0]
        self.rd = rd        # the frozen machine's memory, for whoever asks
        def name(a):
            try: return rd(a, 60).split(b"\0")[0].decode("latin-1")
            except Exception: return "?"
        sb = L(me + 16); n0 = L(me + 20); time.sleep(1); n1 = L(me + 20)
        this = L(sb + 276)
        out = ["interrupts in a second: %d  ThisTask %08x %s  IDNest %d TDNest %d" % (n1 - n0, this, name(L(this + 10)),
               *struct.unpack("bb", rd(sb + 294, 2)))]
        for k in range(12):
            r = L(me + 24 + 192 * ((n1 - 1 - k) & 63), 48)
            out.append("INT " + (" ".join(self.where(" ".join("%08x" % x for x in r[8:30]))) if getattr(self, "segs", {}).get("Zorro") else "") + " " + " ".join("%08x" % x for x in r[8:24]))
        al, at, asp = L(me + 24 + 192 * 64, 3)
        if al:
            b = rd(asp, 4000); v = " ".join("%08x" % struct.unpack(">I", b[i:i + 4]) for i in range(0, len(b) - 3, 2))
            out.append("ALERT %08x task %08x %s, regs %s\n   in %s\n   stack %s" % (al, at, name(L(at + 10)), " ".join("%08x" % x for x in L(asp, 15)), " ".join(self.where(v)[:60]) if getattr(self, "segs", {}).get("Zorro") else "", b[60:900].hex(" ", 4)))
        if al == 0xDEADB007:            # the kernel was starting the machine again
            up, *la = L(me + 24 + 192 * 64 + 12, 5)
            sg = lambda b: " ".join(self.where(" ".join("%08x" % struct.unpack(">I", b[i:i + 4]) for i in range(0, len(b) - 3, 2)))[:60]) if getattr(self, "segs", {}).get("Zorro") else ""
            out.append("RESET last alert %s, user stack %08x\n   in %s\n   %s" % (" ".join("%08x" % x for x in la), up, sg(rd(up, 3000)), rd(up, 600).hex(" ", 4)))
            out.append("BELOW %08x: %s\n   user below: in %s\n   %s" % (asp + 60, rd(asp - 700, 700).hex(" ", 4), sg(rd(up - 1200, 1200)), rd(up - 300, 300).hex(" ", 4)))
        def task(t, st):
            sp, up = L(t + 54), L(t + 62); n = max(0, min(200, (up - sp) // 4))
            s = " ".join("%08x" % x for x in L(sp, n)) if n > 1 else ""
            nm = name(L(t + 10))
            if rd(t + 8, 1) == b"\x0d" and L(t + 172):
                c = L(L(t + 172) * 4 + 16) * 4
                if c: q = rd(c, 60); nm = q[1:1 + q[0]].decode("latin-1")
            if L(t + 22) & 0x10 and up > sp:        # which semaphore it waits for, and who has that
                lib = {}
                for q in range(sp, min(up, sp + 400), 2):
                    if L(q + 8) == t and 0x1000 < L(q) < 0x60000000:
                        v = q
                        for _ in range(20):
                            x = L(v)
                            if not 0x1000 < x < 0x60000000: break
                            if L(x) == 0:
                                sem = x - 20; ow = L(sem + 40); nm += "\n      semaphore %08x of %08x %s, nest %d; the longs before it %s" % (sem, ow, name(L(ow + 10)) if ow else "-", struct.unpack(">h", rd(sem + 14, 2))[0], " ".join("%08x" % y for y in L(sem - 72, 18))); break
                            v = x
                        else: continue
                        break
            w = []
            if n > 1 and "Zorro" in nm and getattr(self, "segs", {}).get("Zorro"):      # longs may lie on odd words
                b = rd(sp, min(6000, up - sp)); w = self.where(" ".join("%08x" % struct.unpack(">I", b[i:i + 4]) for i in range(0, len(b) - 3, 2)))
            out.append("%s %08x pri %d wait %08x has %08x | %s\n      %s" % (st, t, struct.unpack("b", rd(t + 9, 1))[0], L(t + 22), L(t + 26), nm, " ".join(w[:60]) + "\n      " + s[:900]))
        task(this, "THIS")
        for off, st in ((406, "READY"), (420, "WAITS")):
            t = L(sb + off)
            for _ in range(70):
                nx = L(t)
                if not nx: break
                task(t, st); t = nx
        return "\n".join(out)

    def install(self):
        for f in ("Zorro", "Zorro.sftp", "Zorro.smb", "Zorro.text", "Zorro.tools", "ZorroNet", "ZorroMeter", "ZorroTheme", "ZorroUpdate"):
            b = os.environ.get("ZORRO_BIN", ZORRO)      # another build of them
            shutil.copy((b if os.path.exists(b + "/" + f) else ZORRO) + "/" + f, self.sys + "/Utilities/" + f)
        for f in os.listdir(ZORRO + "/C"):
            shutil.copy(ZORRO + "/C/" + f, self.sys + "/C/" + f)

    def start(self, wait=60):
        c = dict(self.conf, title=self.name, hard_drive_0=self.sys, hard_drive_0_label=self.conf.get("hard_drive_0_label", "WorkBenchP32"),
                 hard_drive_1=self.work, hard_drive_1_label="Work", fullscreen=0, window_width=1280,
                 window_height=720, initial_input_grab=0, automatic_input_grab=0, joystick_port_0="mouse",
                 joystick_port_1="none", base_dir=self.dir + "/fs", volume=0, floppy_drive_volume=0)
        cfg = self.dir + "/a.fs-uae"
        with open(cfg, "w") as f:
            f.write("[fs-uae]\n" + "".join("%s = %s\n" % kv for kv in c.items()))
        if not self.x or self.x.poll() is not None:
            self.x = subprocess.Popen([XVFB, self.disp, "-screen", "0", "1280x720x24", "+extension", "GLX",
                                       "-nolisten", "tcp"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                                      start_new_session=True)
            time.sleep(1)
        env = dict(os.environ, DISPLAY=self.disp, LP_NUM_THREADS="1", LD_PRELOAD=H + "/.local/lib/fsuae-netfix.so")
        env.pop("WAYLAND_DISPLAY", None)
        self.p = subprocess.Popen((["gdb", "-batch", "-ex", "handle SIGUSR1 SIGUSR2 SIGPIPE nostop noprint", "-ex", "run", "-ex", "bt 30", "--args"] if os.environ.get("FARM_GDB") else []) + ["/usr/bin/fs-uae", cfg], env=env, stdout=open(self.dir + "/log", "w"),
                                  stderr=subprocess.STDOUT, start_new_session=True)
        self.d = display.Display(self.disp)
        t = time.time() + wait
        while time.time() < t:
            try:
                if "ok" in self.do("Echo ok", t=3):
                    return self
            except Dead:
                pass
        raise Dead(self.name + " did not start")

    def stop(self):
        for p in (self.p, self.x):
            if p and p.poll() is None:
                os.killpg(p.pid, signal.SIGTERM)
                try:
                    p.wait(5)
                except subprocess.TimeoutExpired:
                    os.killpg(p.pid, signal.SIGKILL)
        self.p = self.x = self.d = None

    # --- talk ---------------------------------------------------------
    def do(self, *lines, t=20):
        w = self.work + "/job"
        for f in (w + ".done", w + ".out"):
            if os.path.exists(f):
                os.remove(f)
        self.trace.append(lines)
        with open(w + ".tmp", "wb") as f:
            f.write("\n".join(lines).encode("latin-1") + b"\n")
        os.rename(w + ".tmp", w)
        end = time.time() + t
        while time.time() < end:
            if os.path.exists(w + ".done"):
                try:
                    return open(w + ".out", encoding="latin-1").read()
                except FileNotFoundError:
                    return ""
            if self.p.poll() is not None:
                raise Dead(self.name + ": fs-uae ended")
            time.sleep(0.02)
        more = time.time() + (40 if t >= 10 else 0)         # late, or never? (not while it starts)
        while time.time() < more:
            if os.path.exists(w + ".done"): raise Dead("%s: answer to %s %d s late" % (self.name, lines[:3], time.time() - end))
            time.sleep(.1)
        raise Dead("%s: no answer to %s (job %s, out %s)" % (self.name, lines[:3], "not taken" if os.path.exists(w) else "taken", os.path.exists(w + ".out")))

    def rx(self, *cmds, t=20):
        with open(self.work + "/s1", "w", encoding="latin-1") as f:
            f.write("\n".join(cmds) + "\n")
        return self.do("rx Work:zz.rexx Work:s1", t=t)

    def click(self, x, y, how=""): return self.do("@click %d %d %s" % (x, y, how))
    def key(self, *ks):
        def one(k):
            if isinstance(k, tuple): return "@key %x %x" % (KEYS.get(k[0], k[0]) if not isinstance(k[0], int) else k[0], k[1])
            return "@key %x" % KEYS[k]
        return self.do(*[one(k) for k in ks])
    def text(self, s): return self.do("@text " + s)
    def pick(self, m, i, s=-1): return self.do("@pick %d %d %d" % (m, i, s))

    def drag(self, x, y, x2, y2, how=""):
        n = 5
        return self.do("@down %d %d %s" % (x, y, how), "@wait 2",
                       *["@move %d %d %s" % (x + (x2 - x) * k // n, y + (y2 - y) * k // n, how) for k in range(1, n + 1)],
                       "@wait 3", "@up %d %d %s" % (x2, y2, how))

    def wins(self):
        r = []
        for l in self.do("@wins").splitlines():
            if l.startswith("WIN "):
                a, t = l.split("|", 1)
                p = a.split()
                r.append(dict(x=int(p[1]), y=int(p[2]), w=int(p[3]), h=int(p[4]), f=p[5], t=t))
        return r

    def active(self):
        for w in self.wins():
            if "A" in w["f"]:
                return w

    def menus(self):
        r, title = [], ""
        for l in self.do("@menus").splitlines():
            if "|" not in l: continue
            a, t = l.split("|", 1)
            p = a.split()
            if p[0] == "MENU": title = t
            else: r.append(dict(m=int(p[0]), i=int(p[1]), s=int(p[2]), f=p[3], t=t, menu=title))
        return r

    def shot(self, path=None):
        r = self.d.screen().root.get_image(0, 0, 1280, 720, X.ZPixmap, 0xffffffff)
        im = Image.frombytes("RGB", (1280, 720), r.data, "raw", "BGRX")
        if path: im.save(path)
        return im

    def mem(self):
        if REAL or os.environ.get("FARM_NOMMU"): return int(self.do("@wait 10", "@mem").split()[1])     # (FLUSH never comes back there, also when nothing ran before)
        return int(self.do("Avail FLUSH >NIL:", "@wait 10", "@mem").split()[1])


def brief(a, h):
    """the faults of a report in one line each, without those of the watchers themselves"""
    out, head = [], None
    import re
    for b in re.split(r"\n(?=\n\n)", h):
        if not b.strip() or "MuGuardianAngel" in b or "MuForce" in b or 'CLI: "Status"' in b or ('Name: "RAM"' in b and 'Zorro' not in b): continue
        who = re.search(r'CLI: "([^"]*)"', b) or re.search(r'Name: *(.*)', b)
        w = ""
        if a and "Zorro" in b:
            prog = next((p for p in ("ZorroMeter", "ZorroNet", "ZorroTheme") if p in b), "Zorro")
            try: a.seg(prog); w = " ".join(a.where(b, prog)[:9])
            except Exception as e: w = "?" + str(e)[:40]
        first = b.strip().splitlines()[0]
        at = re.search(r"----> (.*)", b)
        out.append("%s [%s] %s {%s}" % (first[:70], who.group(1)[-40:] if who else "?", at.group(1)[11:75] if at else "", w))
    return "\n".join(out)


def run(tests, setup, n=16, **conf):
    """tests: functions of an Amiga; each worker has one, setup(a) after its start"""
    import fcntl, queue, threading, traceback
    global LOCK
    LOCK = open(FARM + "/lock" + SET, "w"); fcntl.flock(LOCK, fcntl.LOCK_EX)     # one round at a time: they share the machines
    kind = Amiga
    if os.environ.get("FARM_CAF"):      # CaffeineOS (AmigaOS 3.9, 68040 with JIT) in the place of AmigaOS 3.2
        from cafp import CafZ as kind
    q, res, lock = queue.Queue(), [], threading.Lock()
    for t in tests: q.put(t)

    def worker(k):
        a = kind((SET or "w") + str(k), k + (0 if not SET else 20 * (ord(SET) - 96)), **conf)
        up = False
        while True:
            try: name, fn = q.get_nowait()
            except queue.Empty: break
            for attempt in (1, 2):
                try:
                    for go in range(4):
                        if up: break
                        try: a.reset(); a.mmu(); a.start(300 if REAL else 90); a.watch(); setup(a); up = True
                        except Dead as e: print("start again:", str(e)[:60])
                    n0 = len(a.hits())
                    a.trace = []
                    r = fn(a) or ""
                    time.sleep(0.3)
                    h = brief(a, a.hits()[n0:])
                    with lock: res.append((name, r, h)); print("done:", name, r[:160], h[:200], flush=True) if VERBOSE else None
                    break
                except Dead as e:
                    try: open(OUT + "/dead-%s-%s.txt" % (name.replace("/", "_"), a.name), "w").write(a.frozen())
                    except Exception as x: print("no task list:", x)
                    try: a.shot(OUT + "/dead-%s-%s.png" % (name.replace("/", "_"), a.name))
                    except Exception: pass
                    print("DEAD", name, a.name, e, "trace:", a.trace[-14:], flush=True)
                    with lock: res.append((name, "DEAD %s (last: %s)" % (e, a.trace[-3:]), brief(None, a.hits()[-6000:])))
                    up = False; break
                except Exception:
                    if attempt == 2 or up:
                        with lock: res.append((name, "ERROR " + traceback.format_exc()[-700:], ""))
                        up = False; break
        a.stop()
    ts = [threading.Thread(target=worker, args=(k,)) for k in range(min(n, len(tests)))]
    for t in ts: t.start(); time.sleep(0.5)
    for t in ts: t.join()
    return res


VERBOSE = os.environ.get("FARM_VERBOSE")
OUT = FARM + "/out" + SET
os.makedirs(OUT, exist_ok=True)
