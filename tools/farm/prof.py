"""prof.py [TASK...] - where the time of the tasks of speed.py goes: our functions, and what they wait for in the system.
Runs the programs with symbols (mksym.sh) on machines of their own"""
import bisect, collections, struct, sys, threading, time as _time
import speed
from speed import *
def symbols(prog):
    nm = subprocess.run([H + "/opt/amiga/bin/m68k-amigaos-nm", "-n", ZORRO + "/build/sym/" + prog], capture_output=True, text=True).stdout
    s = [(int(l.split()[0], 16), l.split()[2]) for l in nm.splitlines() if len(l.split()) == 3 and l.split()[1] in "tT" and not l.split()[2].startswith(("L", ".", "gcc"))]
    return s
def table(data, segs, syms, top=26):
    n = len(data) // 264; tasks = collections.Counter(); own, call, who = collections.Counter(), collections.Counter(), collections.Counter(); incl = collections.Counter()
    keys = [s[0] for s in syms]; lo, hi = segs[0]
    def fn(a):
        if not lo <= a < hi: return None
        i = bisect.bisect_right(keys, a - lo) - 1; return syms[i][1].lstrip("_") if i >= 0 else None
    tot = 0
    for k in range(n):
        v = struct.unpack(">62I", data[k * 264:k * 264 + 248]); nm = data[k * 264 + 248:k * 264 + 264].split(b"\0")[0].decode("latin-1"); tasks[("idle" if v[0] == 1 and 0 else nm)] += 1; f = fn(v[0]); st = [x for x in (fn(a) for a in v[2:]) if x]
        if not f and not st: who["other tasks / idle"] += 1; continue
        tot += 1
        for x in set(st + ([f] if f else [])): incl[x] += 1
        if f: own[f] += 1
        else: call[st[0]] += 1
    out = ["%d samples (%.1f s), %d of them in Zorro (%d in its own code, %d in the system for it)" % (n, n / 50, tot, sum(own.values()), sum(call.values()))]
    out.append("  tasks: " + ", ".join("%s %.1f%%" % (a, 100 * b / max(1, n)) for a, b in tasks.most_common(8)))
    for name, c in (("own code", own), ("system, called by", call), ("with all it calls", incl)): out.append("  %s: " % name + ", ".join("%s %.1f%%" % (a, 100 * b / max(1, tot)) for a, b in c.most_common(top)))
    return "\n".join(out)
def with_prof(name, fn, prog="Zorro"):
    syms = symbols(prog)
    def f(a):
        o = []
        def rexx(a2, body, t=280, real=_rexx):
            if a2 is not a or "time('R')" not in body: return real(a2, body, t)
            a.seg(prog); a.do("Run >NIL: <NIL: Work:zprof T:prof", "Wait 1"); r = real(a2, body.replace("do i = 1 to 3", "do i = 1 to 1"), t); a.do("@break zprof", "Wait 2", "Copy >NIL: T:prof Work:prof"); o.append(table(open(a.work + "/prof", "rb").read(), a.segs[prog], syms)); return r
        LOCAL[threading.get_ident()] = rexx
        try: r = str(fn(a)); print("##", name, r, "\n" + "\n".join(o), flush=True); return r
        finally: LOCAL.pop(threading.get_ident(), None)
    return name, f
speed.REPEAT = 1
LOCAL = {}; _rexx = speed.rexx; _nag = speed.rexx_nag
def _pick(a, body, t=280, real=None):
    f = LOCAL.pop(threading.get_ident(), None); real = real or _rexx
    if not f: return real(a, body, t)
    try: return f(a, body, t, real)
    finally: LOCAL[threading.get_ident()] = f
def running(prog, args="", secs=20, front=None):
    """a program left alone"""
    def f(a):
        shutil.copy(ZORRO + "/build/sym/" + prog, a.sys + "/Utilities/" + prog); a.do("Run >NIL: <NIL: SYS:Utilities/%s %s" % (prog, args), "Wait 12", t=60); a.seg(prog); a.shot(OUT + "/prof-%s.png" % prog)
        a.do("Run >NIL: <NIL: Work:zprof T:prof"); _time.sleep(secs); a.do("@break zprof", "Wait 2", "Copy >NIL: T:prof Work:prof"); a.do("@break " + prog)
        r = table(open(a.work + "/prof", "rb").read(), a.segs[prog], symbols(prog)); print("##", prog, "left alone\n" + r, flush=True); return ""
    return f
def starting(a):
    """from the command to the window with everything in it"""
    a.do("Run >NIL: <NIL: SYS:Utilities/Zorro RAM:zb/text", "Wait 6"); quit_zorro(a)       # its classes are in memory now
    a.do("Run >NIL: <NIL: Work:zprof T:prof", "Wait 1", "Run >NIL: <NIL: SYS:Utilities/Zorro RAM:zb/text"); _time.sleep(7); a.seg("Zorro"); a.do("@break zprof", "Wait 2", "Copy >NIL: T:prof Work:prof")
    r = table(open(a.work + "/prof", "rb").read(), a.segs["Zorro"], symbols("Zorro"), 40); print("## start\n" + r, flush=True); quit_zorro(a); return ""
def setup2(a):
    speed.setup(a); shutil.copy(ZORRO + "/build/sym/Zorro", a.sys + "/Utilities/Zorro"); shutil.copy(os.path.dirname(os.path.abspath(__file__)) + "/zprof", a.work + "/zprof")
if __name__ == "__main__":
    names = sys.argv[1:] or ["C list", "Prefs list", "Prefs icons", "500 files list"]; speed.rexx = _pick; speed.rexx_nag = lambda a, body, t=280: _pick(a, body, t, _nag)
    for n, r, h in run([(k, running(k)) if k in ("ZorroMeter", "ZorroNet") else ("start", starting) if k == "start" else with_prof(k, T[k]) for k in names], setup2, n=6):
        if "DEAD" in r or "ERROR" in r: print(n, r)
