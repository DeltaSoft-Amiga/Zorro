"""copy.py SYSTEM... - copying in RAM: on each system: with C:Copy (the Shell) and with its desktop (Workbench by
dragging icons with the mouse from the Work: window to a RAM: window, Zorro and Magellan with their ARexx commands). Seconds, median of REPS."""
import struct, statistics
from boot import *

REPS = int(os.environ.get("REPS", 3))
NSMALL, BIG, TREE = int(os.environ.get("NSMALL", 10000)), int(os.environ.get("BIG", 64)), int(os.environ.get("TREE", 60))
SETS = [    # name, drawer icon x in RAM:zb, files, bytes
    ("small", 20), ("big", 110), ("tree", 200), ("empty", 290)]
X0, Y0 = 20, 200            # RAM:zb window (Workbench); RAM:o is at 660,200; both 560x400

def make_sets(a):
    """the sets on the host, in Work:zb: every program copies them from there (the same disk, given by FS-UAE, on every system) to RAM:o"""
    import random
    rnd = random.Random(7); d = a.work + "/zb"
    os.makedirs(d + "/small"); os.makedirs(d + "/big"); os.makedirs(d + "/empty")
    for i in range(NSMALL):     # about 1 KB each, 1000 to a drawer (RAM: slows down with many files in one drawer)
        sub = d + "/small/d%02d" % (i // 1000); os.makedirs(sub, exist_ok=True); open(sub + "/f%05d.txt" % i, "w").write(("small file %d\n" % i) * 64)
    with open(d + "/big/big.bin", "wb") as f: f.write(rnd.randbytes(BIG << 20))
    for i in range(TREE):
        os.makedirs(d + "/tree/dir%02d/sub" % i)
        for j in range(30):
            sz = rnd.choice((300, 2000, 9000, 40000, 150000))
            open(d + "/tree/dir%02d/%sf%02d.dat" % (i, "sub/" if j % 3 == 0 else "", j), "wb").write(rnd.randbytes(sz))
    want = {}
    for s, _ in SETS:
        n = b = 0
        for r, _, fs in os.walk(d + "/" + s):
            for f in fs: n += 1; b += os.path.getsize(os.path.join(r, f))
        want[s] = (n, b)
    di = None
    for p in ("/Prefs/Env-Archive/Sys/def_drawer.info", "/Prefs/Env-Archive/Sys/def_Drawer.info"):
        if os.path.exists(a.sys + p): di = a.sys + p
    if di:
        ic = bytearray(open(di, "rb").read())
        for s, x in SETS:
            struct.pack_into(">ii", ic, 0x3A, x, 10); open(d + "/%s.info" % s, "wb").write(ic)
        shutil.copy(di, a.work + "/o.info")
    a.do("MakeDir RAM:o", t=60)
    if di: a.do("Copy >NIL: Work:o.info RAM:o.info"); shutil.copy(di, a.work + "/zb.info")
    return want

WAIT = """/**/
call addlib('rexxsupport.library', 0, -30, 0)
parse arg dir n b
options results
address command
do k=1 to 3000
  'List >ENV:cnt "'dir'" ALL FILES NOHEAD QUICK LFORMAT "%l"'
  c=0; s=0
  if open('f','ENV:cnt') then do; do while ~eof('f'); l=readln('f'); if datatype(l,'W') then do; c=c+1; s=s+l; end; end; call close('f'); end
  if c>=n & s>=b then leave
  call delay(5)
end
say 'got' c s 'checks' k
'Delete >NIL: ENV:cnt QUIET'
"""
RAMWAIT = """/**/
call addlib('rexxsupport.library', 0, -30, 0)
parse arg target
address command
do k=1 to 100000
  'Info >ENV:inf RAM:'
  u=0
  if open('f','ENV:inf') then do; do while ~eof('f'); l=readln('f'); if left(l,3)='RAM' then do; do p=1 to words(l); if right(word(l,p),1)='%' then leave; end; u=word(l,p-2); x=right(u,1); if ~datatype(x,'W') then do; u=left(u,length(u)-1); if x='M' then u=u*1024; if x='G' then u=u*1048576; u=trunc(u); end; end; end; call close('f'); end
  if u>=target then leave
  call delay(5)
end
say 'used' u 'polls' k
"""
def ram_used(a):
    for l in a.do("Delete >NIL: ENV:cnt QUIET", "Info RAM:").splitlines():
        if l.startswith("RAM"):
            w = l.split(); p = [i for i, x in enumerate(w) if x.endswith("%")][0]; u = w[p - 2]     # the column before Free
            k = {"K": 1, "M": 1024, "G": 1048576}.get(u[-1])       # CaffeineOS's Info: 9K, 77.1M (in KB here)
            return int(float(u[:-1]) * k) if k else int(u)
def timed(a, *lines, t=600):
    t0 = time.time(); r = a.do(*lines, t=t); return time.time() - t0, r
def verify(a, s, want, who):
    r = a.do("rx Work:wait.rexx RAM:o/%s %d %d" % ((s,) + want[s]), t=420)
    if "got %d %d" % want[s] not in r: a.shot(OUT + "/fail-%s-%s-%s.png" % (who, a.name, s)); raise Dead("%s copy of %s: %s" % (who, s, r.strip()))
    return int(r.split("checks")[1])

def clear(a): a.do("Delete >NIL: RAM:o/#? ALL FORCE QUIET", t=300)

def shell_copy(a, s, want):
    open(a.work + "/dt.rexx", "w").write("/**/address command\ndo i=1 to %d\n'Delete >NIL: RAM:o/#? ALL FORCE QUIET'\ncall time('R')\n'Copy >NIL: Work:zb/%s RAM:o/%s ALL'\nsay 'T' time('E')\nend\n" % (REPS, s, s))
    v = [float(x) for x in re.findall(r"^T ([\d.]+)", a.do("rx Work:dt.rexx", t=900), re.M)]
    verify(a, s, want, "shell"); a.target[s] = ram_used(a); clear(a); a.rawshell = v; return statistics.median(v)


def wb_prep(a):
    open(a.work + "/w.rexx", "w").write("/**/\noptions results\naddress WORKBENCH\n'WINDOW Work:zb OPEN'\n'WINDOW RAM:o OPEN'\n"
        "'CHANGEWINDOW Work:zb %d %d 560 400'\n'CHANGEWINDOW RAM:o 660 200 560 400'\n" % (X0, Y0))
    open(a.work + "/wbclose.rexx", "w").write("/**/\naddress WORKBENCH\n'WINDOW Work:zb CLOSE'\n'WINDOW RAM:o CLOSE'\n")
    open(a.work + "/wbsync.rexx", "w").write("/**/\noptions results\naddress WORKBENCH\n'GETATTR application.version'\n")
    a.do("rx Work:w.rexx", t=60); time.sleep(2)
def wb_one(a, s, want):
    x = dict(SETS)[s]; a.do("rx Work:wbclose.rexx", "rx Work:w.rexx", t=60); time.sleep(1)     # opened again: it shows the icon the Shell put there
    sx, sy = X0 + 4 + x + 24, Y0 + 20 + 10 + 20
    n = 5; x2, y2 = 1060, 520       # an empty place in RAM:o, opened again after it was emptied
    drag = ["@down %d %d" % (sx, sy), "@wait 2"] + ["@move %d %d" % (sx + (x2 - sx) * k // n, sy + (y2 - sy) * k // n) for k in range(1, n + 1)] + ["@wait 3", "@up %d %d" % (x2, y2)]
    dt, res = timed(a, *drag, "rx Work:ramwait.rexx %d" % a.target[s])     # Workbench copies in the background: done when RAM: holds it all
    return dt, verify(a, s, want, "wb")
def zorro_prep(a):
    a.do("Run >NIL: <NIL: SYS:Utilities/Zorro Work:zb", "Wait 4", t=40)
    a.rx("CMD SPLITV", "WAIT"); a.rx("GO RAM:o 1", "WAIT", "GO Work:zb 0", "WAIT")
    open(a.work + "/zc.rexx", "w").write("/**/\noptions results\naddress ZORRO\n'CMD COPYOTHER'\ncall delay(1)\ndo forever; 'JOB'; if result = 0 then leave; call delay(1); end\n")
def zorro_one(a, s, want):
    a.rx("GO RAM:o 1", "WAIT", "GO Work:zb 0", "WAIT", "SELECT %s" % s); time.sleep(1)
    dt, res = timed(a, "rx Work:zc.rexx")
    return dt, verify(a, s, want, "zorro")
def magellan_prep(a): pass
def magellan_one(a, s, want):
    open(a.work + "/mc.rexx", "w").write("/**/\noptions results\naddress DOPUS.1\n'command wait Copy Work:zb/%s TO RAM:o'\n" % s)
    time.sleep(1); dt, res = timed(a, "rx Work:mc.rexx")
    return dt, verify(a, s, want, "magellan")

def bench(name, no):
    k, desk = kinds(name)
    a = k("cp%d" % no, 70 + no)
    try:
        a.reset()
        if not os.path.exists(a.work + "/zz.rexx"): shutil.copy(H + "/FS-UAE/Zorro-Test/Work/zz.rexx", a.work + "/zz.rexx")
        open(a.work + "/wait.rexx", "w").write(WAIT); open(a.work + "/ramwait.rexx", "w").write(RAMWAIT)
        a.start(150); time.sleep(8)
        want = make_sets(a)
        r = dict(name=name, want=want, shell={}, desk={}, checks={})
        prep, one = globals()[desk + "_prep"], globals()[desk + "_one"]
        prep(a); a.shot(OUT + "/desk-%s.png" % name); a.target = {"empty": ram_used(a) + 1}
        for s, _ in SETS:
            if s != "empty":
                a.do("Copy >NIL: Work:zb/%s RAM:o/%s ALL" % (s, s), t=600); clear(a)      # once before: the host's cache is warm for all
                r["shell"][s] = shell_copy(a, s, want); r.setdefault("raw", {})["shell_" + s] = a.rawshell
            v = []; ch = []
            for i in range(REPS):
                clear(a); time.sleep(1); dt, c = one(a, s, want); v.append(dt); ch.append(c)
            r["desk"][s] = round(statistics.median(v), 3); r["checks"][s] = ch; r.setdefault("raw", {})["desk_" + s] = [round(x, 3) for x in v]
            clear(a)
            print(name, s, r["shell"].get(s), r["desk"][s], ch, flush=True)
        return r
    except Dead as e:
        try: a.shot(OUT + "/cdead-%s.png" % name)
        except Exception: pass
        return dict(name=name, dead=str(e))
    finally:
        a.stop()

if __name__ == "__main__":
    res = []
    lock = threading.Lock()
    def one(i, nm):
        for tryno in range(3):      # CaffeineOS with JIT loses an answer of the host's disks now and then
            r = bench(nm, i); r["load"] = os.getloadavg()[0]
            if "dead" not in r: break
            print("RETRY", json.dumps(r), flush=True)
        with lock: res.append(r); print(json.dumps(r), flush=True)
    names = sys.argv[1:]; par = int(os.environ.get("PAR", 1))
    jobs = list(enumerate(names))
    for s in range(0, len(jobs), par):
        ts = [threading.Thread(target=one, args=j) for j in jobs[s:s + par]]
        [t.start() for t in ts]; [t.join() for t in ts]
    json.dump(res, open(OUT + "/copy-%d.json" % int(time.time()), "w"), indent=1)
