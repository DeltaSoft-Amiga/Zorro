"""speed.py [WORKERS] [TASK...] - how long the work of Zorro takes, and its memory, next to the commands of AmigaDOS (FARM_68020=1: at the
speed of a real 68020). ZORRO_BIN=dir: the programs of another build. Seconds measured in the Amiga: median of 3"""
import re, sys
from walk import *
BIN = os.environ.get("ZORRO_BIN")
REXX = r"""
call addlib('rexxsupport.library', 0, -30, 0)
options results
parse arg what
do while ~show('P', 'ZORRO')
  call delay(2)
end
address ZORRO
"""
END = """
exit
idle: procedure
do forever
  'BUSY'
  if result = 0 then return
  call delay(1)
end
job: procedure
call delay(1)
do forever
  'JOB'
  if result = 0 then return
  if time('E') < 2 then call delay(1)   /* asking takes time too */
  else call delay(10)
end
"""
def rexx_nag(a, body, t=280):
    """the same while XAD, when it is not registered, asks for that in a window: its button is pressed"""
    open(a.work + "/sp.rexx", "w", encoding="latin-1").write("/**/" + REXX + body + END + "\n")
    a.do("Delete >NIL: Work:sp.out Work:sp.end QUIET"); open(a.work + "/spx", "w").write("rx >Work:sp.out Work:sp.rexx\nEcho >Work:sp.end x\n"); a.do("Run >NIL: <NIL: Execute Work:spx"); e = time.time() + t
    while time.time() < e and not os.path.exists(a.work + "/sp.end"):
        for w in a.wins():
            if w["t"].startswith("xadmaster"): a.click(w["x"] + w["w"] // 2, w["y"] + w["h"] - 13)
        time.sleep(.2)
    return [x.strip() for x in open(a.work + "/sp.out").read().split("\n") if x.strip()]
def rexx(a, body, t=280):
    open(a.work + "/sp.rexx", "w", encoding="latin-1").write("/**/" + REXX + body + END)
    r = a.do("rx Work:sp.rexx", t=t).split("\n"); return [x.strip() for x in r if x.strip()]
def disks(a):
    d = a.work + "/zb"; os.makedirs(d + "/p500", exist_ok=True); os.makedirs(d + "/i100", exist_ok=True); os.makedirs(d + "/big", exist_ok=True)
    for i in range(500): open(d + "/p500/file%03d.txt" % i, "w").write("test file %d\n" % i)
    for i in range(100): open(d + "/i100/doc%03d.txt" % i, "w").write("x\n"); shutil.copy(ZORRO + "/dist/Zorro.info", d + "/i100/doc%03d.txt.info" % i)
    open(d + "/big/big.bin", "wb").write(os.urandom(4 << 20))
    text = "".join("line %d of a text, with some words in it\n" % i for i in range(3000)); os.makedirs(d + "/text", exist_ok=True)
    for i in range(20): open(d + "/text/t%02d.txt" % i, "w").write(text)
    with zipfile.ZipFile(d + "/a.zip", "w", zipfile.ZIP_DEFLATED) as z:
        for i in range(200): z.writestr("in/f%03d.txt" % i, "some text %d\n" % i * 200)
    os.makedirs(d + "/src/in", exist_ok=True)
    for i in range(200): open(d + "/src/in/f%03d.txt" % i, "w").write("some text %d\n" % i * 200)
def setup(a):
    if BIN:
        for f in ("Zorro", "Zorro.sftp", "Zorro.smb", "Zorro.text", "Zorro.tools", "ZorroMeter", "ZorroNet", "ZorroTheme", "ZorroUpdate"):
            if os.path.exists(BIN + "/" + f): shutil.copy(BIN + "/" + f, a.sys + "/Utilities/" + f)
    disks(a); a.do("CD Work:zb/src", "C:LhA >NIL: -r a Work:zb/a.lha in", t=280); os.makedirs(a.sys + "/Prefs/Env-Archive/Zorro", exist_ok=True); a.do("Echo >ENVARC:Zorro/Zorro.prefs IconTheme=", "Copy >NIL: Work:zb RAM:zb ALL", t=280)
    if "p500" not in a.do("List RAM:zb"): raise Dead("no test files in RAM:")
def on(a, arg="RAM:", what="Run >NIL: <NIL: SYS:Utilities/Zorro DESKTOP"):
    a.do(what, "Wait 6", "Run >NIL: <NIL: SYS:Utilities/Zorro " + arg, "Wait 5", t=40)
def off(a): quit_zorro(a)
def med(v): v = sorted(float(x) for x in v); return "%.2f" % v[len(v) // 2]
def three(a, prep, act, wait, rexx=None):
    return med((rexx or globals()["rexx"])(a, "do i = 1 to 3\n%s\ncall time('R')\n%s\n%s\nsay time('E')\nend" % (prep, act, wait)))
def folder(path, view):
    def f(a):
        on(a); r = rexx(a, "'CMD %s'\ndo i = 1 to 3\n'GO RAM:T'\ncall idle\ncall time('R')\n'GO \"%s\"'\nsay time('E')\ncall idle\nsay time('E')\nend" % (view, path)); off(a)
        return "%s / %s" % (med(r[0::2]), med(r[1::2]))
    return f
def start(a):
    v = []
    for i in range(3):
        open(a.work + "/sp.rexx", "w").write("/**/call addlib('rexxsupport.library', 0, -30, 0)\noptions results\ncall time('R')\naddress command 'Run >NIL: <NIL: SYS:Utilities/Zorro RAM:zb/text'\ndo while ~show('P','ZORRO')\ncall delay(1)\nend\naddress ZORRO\n'COUNT'\ndo while result<20\ncall delay(1)\n'COUNT'\nend\nsay time('E')\ncall idle\nsay time('E')\n" + END)
        v.append(a.do("rx Work:sp.rexx", t=60).split()); off(a)
    return "%s / %s" % (med(x[0] for x in v), med(x[1] for x in v))
REPEAT = 3
def dos(a, prep, cmd):
    open(a.work + "/dt.rexx", "w").write("/**/address command\ndo i=1 to %d\n%s\ncall time('R')\n'%s'\nsay 'T' time('E')\nend\n" % (REPEAT, prep, cmd))
    return med(re.findall(r"^T ([\d.]+)", a.do("rx Work:dt.rexx", t=280), re.M))
def copy(path):
    def f(a):
        on(a); a.rx("CMD SPLITV")
        r = three(a, "address command 'Delete >NIL: RAM:o ALL FORCE QUIET'; address command 'MakeDir RAM:o'; 'GO RAM:o 1'; call idle; 'GO RAM:zb 0'; call idle; 'SELECT %s'" % path, "'CMD COPYOTHER'", "call job")
        off(a); return r + "   C:Copy " + dos(a, "'Delete >NIL: RAM:o ALL FORCE QUIET'; 'MakeDir RAM:o RAM:o/%s'" % path, "Copy >NIL: RAM:zb/%s RAM:o/%s ALL CLONE" % (path, path))
    return f
def search(text):
    def f(a):
        on(a); r = three(a, "'GO RAM:zb'; call idle", "'SEARCH %s RAM:zb %s'" % (("#?", 'TEXT "zebra crossing"') if text else ("file4", "")), "call idle"); off(a); return r
    return f
def sync(a):
    a.do("Copy >NIL: RAM:zb/p500 RAM:q500 ALL CLONE", t=100); on(a); a.rx("CMD SPLITV"); r = three(a, "'GO RAM:zb/p500 0'; 'GO RAM:q500 1'; call idle", "'SYNC 0'", ""); off(a); return r
def arc(name):
    def f(a): on(a); r = three(a, "'GO RAM:T'; call idle", "'GO RAM:zb/%s/in'" % name, "call idle"); off(a); return r
    return f
def extract(name):
    def f(a):
        on(a); r = three(a, "address command 'Delete >NIL: RAM:zb/a RAM:zb/in ALL FORCE QUIET'; 'GO RAM:zb'; call idle; 'SELECT %s'" % name, "'CMD EXTRACT'", "call job", globals()["rexx_nag"]); n = a.do("List RAM:zb/a#? ALL FILES NOHEAD LFORMAT %n").count(".txt"); off(a); return r + " (%d files)" % n
    return f
def sort(a): on(a); r = three(a, "'CMD VIEWLIST'; 'GO RAM:zb/p500'; call idle; 'CMD SORTNAME'; call idle", "'CMD SORTSIZE'", "call idle"); off(a); return r
def selall(a): on(a); r = three(a, "'CMD VIEWLIST'; 'GO RAM:zb/p500'; call idle; 'CMD SELNONE'", "'CMD SELALL'", "'STATUS'"); off(a); return r
def memory(a):
    off(a); a.do("Avail FLUSH >NIL:"); m0 = a.mem(); o = []
    a.do("Run >NIL: <NIL: SYS:Utilities/Zorro DESKTOP", "Wait 8", t=40); m1 = a.mem(); o.append("desktop %d" % ((m0 - m1) // 1024))
    a.do("Run >NIL: <NIL: SYS:Utilities/Zorro RAM:zb/text", "Wait 6", t=40); m2 = a.mem(); o.append("+ a window %d" % ((m1 - m2) // 1024))
    a.rx("GO RAM:zb/p500"); a.do("Wait 6"); m3 = a.mem(); o.append("+ 500 files %d" % ((m2 - m3) // 1024))
    a.rx("CMD VIEWICONS", "GO RAM:zb/i100"); a.do("Wait 8"); m4 = a.mem(); o.append("100 icons instead %d" % ((m2 - m4) // 1024)); off(a); time.sleep(2); o.append("not given back %d" % ((m0 - a.mem()) // 1024)); return "KB: " + ", ".join(o)
def others(a):
    o = []
    for p in ("ZorroMeter", "ZorroNet", "ZorroTheme", "ZorroUpdate"):
        m = a.mem(); a.do("Run >NIL: <NIL: SYS:Utilities/" + p, "Wait 8", t=40); n = a.mem()
        a.do("@break " + p); time.sleep(3); o.append("%s %d KB (not given back %d)" % (p, (m - n) // 1024, (m - a.mem()) // 1024))
    return ", ".join(o)
def leak(a):
    """each opened and closed five times: the free memory after each"""
    o = []
    for p in ("ZorroMeter", "ZorroNet", "ZorroUpdate", "Zorro"):
        m = []
        for i in range(6):
            a.do("Run >NIL: <NIL: SYS:Utilities/" + p, "Wait 7", t=40)
            if p == "Zorro": quit_zorro(a)
            else: a.do("@break " + p)
            time.sleep(2); m.append(a.mem())
        o.append(p + " " + " ".join("%+d" % (y - m[1]) for y in m[2:]))
    return "bytes: " + ", ".join(o)
def meter(a):
    """turns of a loop in 10 seconds, with and without ZorroMeter and the desktop"""
    open(a.work + "/lp.rexx", "w").write("/**/call time('R')\nn=0\ndo while time('E')<10\nn=n+1\nend\nsay n\n")
    n = lambda: int(a.do("rx Work:lp.rexx", t=60).split()[0]); f = max(n(), n()); o = []
    for p, w in (("ZorroMeter", 12), ("Zorro DESKTOP", 12), ("ZorroNet", 10)):
        a.do("Run >NIL: <NIL: SYS:Utilities/" + p, "Wait %d" % w, t=60); k = n(); o.append("%s %.1f%%" % (p, 100 - 100 * k / f)); a.do("@break " + p.split()[0]); time.sleep(3)
    return "of the processor while nothing is done: " + ", ".join(o)
T = {"start": start, "C list": folder("SYS:C", "VIEWLIST"), "C icons": folder("SYS:C", "VIEWICONS"), "Prefs list": folder("SYS:Prefs", "VIEWLIST"), "Prefs icons": folder("SYS:Prefs", "VIEWICONS"),
     "500 files list": folder("RAM:zb/p500", "VIEWLIST"), "500 files icons": folder("RAM:zb/p500", "VIEWICONS"), "100 with .info list": folder("RAM:zb/i100", "VIEWLIST"), "100 with .info icons": folder("RAM:zb/i100", "VIEWICONS"),
     "copy 500 files": copy("p500"), "copy 4 MB": copy("big"), "search name": search(0), "search text 2.5 MB": search(1), "sync 500": sync, "zip open": arc("a.zip"), "lha open": arc("a.lha"),
     "zip extract 200": extract("a.zip"), "lha extract 200": extract("a.lha"), "sort 500": sort, "select 500": selall, "memory": memory, "memory others": others, "idle": meter, "leak": leak}
if __name__ == "__main__":
    a = sys.argv[1:]; n = int(a.pop(0)) if a and a[0].isdigit() else 8; names = a or list(T); t = time.time()
    res = dict((x, (r, h)) for x, r, h in run([(k, T[k]) for k in names], setup, n=n))
    print("%d done in %d s" % (len(res), time.time() - t))
    for k in names: print("%-22s %s" % (k, res[k][0]), res[k][1][:200])
