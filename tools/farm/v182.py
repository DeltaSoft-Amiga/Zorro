"""v182.py [CASE...] - what 1.82 added: the system report, SELECTED ALL and JOB INFO of ARexx, empty ADF files.
Pictures in farm/out/v182-*.png"""
from tools import *
import re
def pic(a, n): a.shot(OUT + "/v182-%s.png" % n)
def ready(a): prep(a); shutil.copy(ZORRO + "/ZorroReport", a.sys + "/Utilities/ZorroReport")
def look2(a):
    go(a, "ZorroDisk", "FLOPPY"); pic(a, "floppy"); w = win_of(a, "ZorroDisk"); a.key("ESC"); time.sleep(1)
    r = a.do("C:zreport", 'Echo "RC=$RC"', t=60); open(OUT + "/v182-report.txt", "w").write(r); return str(w) + "\n" + r
RX = ("address ZORRO; options results; options failat 99; parse arg f; call open 'i', f; n = 0; do while ~eof('i'); l = readln('i'); if l = '' then iterate; "
      "result = ''; (l); say '<' || rc || '>' || result || '</>'; end")
def rexx(a, *c, t=40):
    """[(RC, result)...] of the commands, also of results with many lines"""
    open(a.work + "/rxq.rexx", "w").write("/* */\n" + RX.replace("; ", "\n") + "\n"); open(a.work + "/rxq", "w", encoding="latin-1").write("\n".join(c) + "\n")
    r = re.findall(r"<(-?\d+)>(.*?)</>", a.do("rx Work:rxq.rexx Work:rxq", t=t), re.S); need("answers of %s" % (c,), len(r), len(c)); return [(int(x), y) for x, y in r]
def titles(a): return [w["t"] for w in a.wins() if w["t"]]
# --- ARexx
def rx_all(a):
    fresh(a, "GO RAM:z", "CMD VIEWLIST"); a.do('Copy RAM:z/readme.txt "RAM:z/two words *"q*".txt"')
    a.rx("CMD REFRESH"); time.sleep(1); out = rexx(a, "CMD SELNONE", "SELECTED ALL", "SELECTED", "SELECTED INDEX 1", "CMD SELALL", "SELECTED", "SELECTED ALL", "SELECTED ALL PANE 0", "SELECTED INDEX 2 ALL", "SELECTED TO RAM:sel1 ALL", "SELECTED ALL TO NoSuch:x", "ERROR", "SELECTED INDEX 999", "SELECTED INDEX 0", "SELECTED INDEX -1")
    n = int(out[5][1]); l = out[6][1].split("\n"); need("none: RC", out[1][0], 5); need("none: count", out[2], (0, "0")); need("none: 1st", out[3][0], 5)
    need("all", (out[6][0], len(l), n > 5), (0, n, True)); need("pane", out[7], out[6]); need("one wins", out[8][1], l[1]); need("odd name", any(x.endswith('two words "q".txt') for x in l), True)
    need("TO", out[9], (0, str(n))); need("file", a.do("Type RAM:sel1"), out[6][1] + "\n"); need("no device", out[10][0], 10); need("says why", "written" in out[11][1], True); need("999, 0, -1", [x[0] for x in out[12:]], [5, 5, 5])
    need("there", all(a.do('If EXISTS "%s"' % x.replace('"', '*"'), "Echo yes", "EndIf").strip() == "yes" for x in l), True); need("no requester", len(extra(a)), 0); return "%d names" % n
def rx_many(a):
    """3000 files: more than a result holds, not more than a file does"""
    d = a.work + "/many"; os.makedirs(d); [open(d + "/A file with a rather long name %04d" % i, "w").close() for i in range(3000)]
    fresh(a, "GO Work:many", "CMD VIEWLIST"); time.sleep(3); o = rexx(a, "CMD SELALL", "SELECTED", "SELECTED INDEX 2999", "SELECTED ALL", "ERROR", "SELECTED ALL TO RAM:m", "FILTER #?00#?", "CMD SELALL", "SELECTED", "SELECTED ALL", t=90)
    need("count", o[1], (0, "3000")); need("2999th", "name" in o[2][1], True); need("too many", o[3][0], 10); need("says so", "TO" in o[4][1], True); need("TO", o[5], (0, "3000")); need("lines", len(set(a.do("Type RAM:m", t=40).split("\n"))), 3001)
    k = int(o[8][1]); need("fewer", (o[9][0], len(o[9][1].split("\n"))), (0, k)); z = a.do("C:zsel LFORMAT %n", t=90).strip().split("\n"); need("zsel", len(z), k); return "%d, %d chars" % (k, len(o[9][1]))
def rx_mem(a):
    fresh(a, "GO Work:smp", "CMD VIEWLIST", "CMD SELALL"); time.sleep(2); rexx(a, *["SELECTED ALL", "JOB INFO"] * 5); m = a.mem(); rexx(a, *["SELECTED ALL", "JOB INFO", "SELECTED ALL TO RAM:m"] * 60, t=90); d = m - a.mem(); need("memory lost: %d" % d, d < 3000, True); return "%d bytes" % d
def rx_desk(a):
    """only the desktop, no window"""
    quit_zorro(a); a.do("Run >NIL: <NIL: SYS:Utilities/Zorro DESKTOP", "Wait 4"); o = rexx(a, "SELECTED", "SELECTED ALL", "JOB", "JOB INFO"); need("RC", [x[0] for x in o], [0, 5, 0, 0]); need("idle", [x[1] for x in o[2:]], ["0", "NONE IDLE 0 0 0 0 0"]); return ""
def job(a):
    """JOB INFO while files are copied, deleted, stopped. With the memory watched a folder of the PC stops the machine: RAM:"""
    V = "Work:" if os.environ.get("FARM_NOMMU") else "RAM:"; count = lambda: int((a.do("List >T:n %sto FILES LFORMAT %%n" % V, "Type T:n").strip().count("\n") + 1) if a.do("List %sto FILES LFORMAT %%n" % V).strip() else 0)
    d = a.work + "/big"; os.makedirs(d); [open(d + "/b %d" % i, "wb").write(os.urandom(6000000)) for i in range(8)]; os.makedirs(a.work + "/to")
    if V == "RAM:": a.do("Delete >NIL: RAM:to RAM:big ALL QUIET", "MakeDir RAM:to RAM:big", "Copy Work:big RAM:big QUIET", t=60)
    fresh(a, "GO %sbig" % V, "CMD SPLITV", "GO %sto 1" % V, "CMD VIEWLIST"); time.sleep(1); seen = []
    def poll(t=60):
        e = time.time() + t
        while time.time() < e:
            i, j = [x[1] for x in rexx(a, "JOB INFO", "JOB")]; w = i.split(" ", 7); need("words of %r" % i, len(w) >= 7 and all(x.isdigit() for x in w[2:7]) and 0 <= int(w[2]) <= 100, True); seen.append(w)
            if w[0] == "NONE": return
        raise AssertionError("no end: %s" % seen[-1])
    rexx(a, "ACTIVATE", "CMD SELALL", "CMD COPYOTHER"); poll(); k = [w for w in seen if w[0] == "COPY"]; need("seen", len(k) > 0, True); need("grows", [int(w[2]) for w in k] == sorted(int(w[2]) for w in k), True); p = k[-1]; need("totals", [(w[4], w[6]) for w in k if w[1] == "WORKING"][-1:], [("8", "48000000")])
    need("copied", count(), 8); rexx(a, "CMD SELALL", "CMD COPYOTHER"); time.sleep(.8); n = len(seen)
    if extra(a): a.key("ESC"); time.sleep(1)
    poll(); a.do("Delete >NIL: %sto/#? QUIET" % V); rexx(a, "CMD SELALL", "CMD COPYOTHER", "CMD ABORT"); poll(20); need("stopped", count() < 8, True)
    return "%d looks, %s" % (len(seen), sorted({(w[0], w[1]) for w in seen}))
def rx_icons(a):
    """a window that begins with icons: SELECT, and letters typed (1.79 to 1.81 chose nothing, and read wrong memory)"""
    fresh(a, "CMD VIEWICONS", "GO Work:smp"); time.sleep(1); rexx(a, "CMD CLOSE"); quit_zorro(a); a.do("Run >NIL: <NIL: SYS:Utilities/Zorro Work:smp", "Wait 3"); o = rexx(a, "SELECT empty", "SELECTED", "SELECTED 1", "CMD SELALL", "SELECT pic.png", "SELECTED", "SELECTED 1")
    need("one", (o[1][1], o[2][1][-5:]), ("1", "empty")); need("only", (o[5][1], o[6][1][-7:]), ("1", "pic.png")); front(a); a.do("@text read"); time.sleep(.5); o = rexx(a, "SELECTED", "SELECTED 1"); pic(a, "icons"); need("typed", (o[0][1], o[1][1][-10:]), ("1", "readme.txt")); a.key("RIGHT"); a.key("LEFT"); return ""
# --- the report
def rep(a):
    r = a.do("C:zreport", 'Echo "RC=$RC"', t=60); need("RC", "RC=0" in r, True)
    for x in ("System", "Memory", "Screen", "Boards", "Zorro", "Libraries", "Programs"): need(x, "\n" + x in r, True)
    need("private", [x for x in ("WorkBenchP32", "Work:", "blackman", "10.0.") if x in r], [])
    need("TO", a.do("C:zreport TO RAM:r1", 'Echo "RC=$RC"', t=60).strip(), "RC=0"); need("the same file", a.do("Type RAM:r1").split("Memory")[0], r.split("Memory")[0]); need("TO nowhere", "RC=20" in a.do("FailAt 99", "C:zreport TO NoSuch:r", 'Echo "RC=$RC"', t=60), True); need("no requester", len([w for w in a.wins() if w["t"] == ""and "B" not in w["f"]]), 0)
    need("bad word", "RC=20" in a.do("FailAt 99", "C:zreport ONE TWO THREE", 'Echo "RC=$RC"'), True); m = a.mem(); [a.do("C:zreport >NIL:", t=60) for _ in range(6)]; d = m - a.mem(); need("memory lost %d" % d, d < 3000, True); return "%d chars" % len(r)
def rep_menu(a):
    """Zorro's menu and the desktop's, twice: the first one is still open"""
    fresh(a); out = []
    for k in range(2):
        front(a); m = [m for m in a.menus() if m["t"].startswith("System Report")]; need("menu", len(m), 1); a.pick(m[0]["m"], m[0]["i"], m[0]["s"]); time.sleep(6); out = [t for t in titles(a) if "Zorro-Report" in t]; need("windows", len(out), k + 1)
    pic(a, "menu"); [a.do("Break >NIL: `Status COMMAND SYS:Utilities/MultiView` C") for _ in range(2)]; time.sleep(1); rexx(a, "CMD SYSREPORT"); time.sleep(6); need("ARexx", any("Zorro-Report" in t for t in titles(a)), True)
    w = next(w for w in a.wins() if "Zorro-Report" in w["t"]); a.click(w["x"] + 50, w["y"] + 60); a.key("ESC"); time.sleep(1); quit_zorro(a); a.do("Run >NIL: <NIL: SYS:Utilities/Zorro DESKTOP", "Wait 4"); d = [w for w in a.wins() if "B" in w["f"]]; a.click(400, 600); time.sleep(.5)
    m = [m for m in a.menus() if m["t"].startswith("System Report")]; need("desktop menu", len(m), 1); a.pick(m[0]["m"], m[0]["i"], m[0]["s"]); time.sleep(6); need("desktop", any("Zorro-Report" in t for t in titles(a)), True); pic(a, "desk"); return str(out)
def rep_nomv(a):
    """without MultiView, and from an icon"""
    os.rename(a.sys + "/Utilities/MultiView", a.sys + "/Utilities/MV"); a.do("Run >NIL: <NIL: C:zreport SHOW"); time.sleep(4); pic(a, "nomv"); need("says where", "Zorro - System Report" in titles(a), True); a.key("RET"); time.sleep(.5); a.do("@key 34 40"); time.sleep(.5); need("gone", "Zorro - System Report" in titles(a), False)
    os.rename(a.sys + "/Utilities/MV", a.sys + "/Utilities/MultiView"); shutil.copy(ZORRO + "/dist/Zorro.info", a.sys + "/Utilities/ZorroReport.info"); a.do("Delete >NIL: RAM:Zorro-Report#? QUIET")
    fresh(a, "GO SYS:Utilities", "SELECT ZorroReport", args="SYS:Utilities"); a.rx("SELECT ZorroReport", "CMD OPEN"); time.sleep(7); pic(a, "icon"); need("from its icon", any("Zorro-Report" in t for t in titles(a)), True); return ""
def rep_ver(a):
    """versions: wherever in the file, damaged files, which one is older"""
    d = a.work + "/v"; os.makedirs(d); pad = bytes(40000); out = []
    def w(n, b): open(d + "/" + n, "wb").write(b)
    w("t.rexx", b"/* */\n")
    names = []
    for i, off in enumerate([0, 1, 7] + list(range(16384 - 60, 16384 + 4)) + list(range(32608 - 60, 32608 + 4))): w("f%03d" % i, pad[:off] + b"$VER: Some.thing 47.%d (1.1.2027) x\0" % i + bytes(30)); names.append(i)
    r = a.do(*["C:zreport VERSION Work:v/f%03d" % i for i in names], t=120).split(); need("places", r, ["47.%d" % i for i in names])
    w("empty", b""); w("none", os.urandom(50000).replace(b"$", b"x").replace(b"\x4a\xfc", b"ab")); w("cut", bytes(20000) + b"$VER:"); w("cut2", bytes(20000) + b"$VER: Name"); w("long", b"$VER: " + b"n" * 40000 + b" 3.4 "); w("noname", b"$VER: 3.4 (x) "); w("my.library", bytes(300) + b"my.library 12.34 (x)\r\n\0"); w("big", b"$VER: big 1." + b"9" * 300 + b" ")
    g = lambda n: a.do("FailAt 99", "C:zreport VERSION Work:v/" + n, 'Echo "RC=$RC"').split()
    need("empty", g("empty"), ["?", "RC=5"]); need("none", g("none"), ["?", "RC=5"]); need("cut", g("cut"), ["?", "RC=5"]); need("cut2", g("cut2"), ["?", "RC=5"]); need("library", g("my.library"), ["12.34", "RC=0"]); need("not there", g("nofile"), ["RC=10"]); need("a drawer", g(""), ["RC=10"]); out = [g("long"), g("noname"), g("big")]
    vs = ["0.9", "0.17.0", "0.17.0.1-beta-zorro", "0.17.0.2-beta", "0.17.1", "1.0", "1.10", "2"]
    for v in vs: w("v" + v, b"$VER: T " + v.encode() + b" (1.1.2027)\0")
    l = [(i, j) for i in range(len(vs)) for j in range(len(vs))]; r = re.findall(r"RC=(\d+)", a.do("FailAt 99", *[x for i, j in l for x in ("C:zreport OLDER Work:v/v%s THAN Work:v/v%s" % (vs[i], vs[j]), 'Echo "RC=$RC"')], t=120)); need("older", [x == "5" for x in r], [i < j for i, j in l]); need("gone", "RC=10" in a.do("FailAt 99", "C:zreport OLDER Work:v/no THAN Work:v/v2", 'Echo "RC=$RC"'), True); return str(out)
# --- empty ADF files
def xdf(*a): return subprocess.run([*a], capture_output=True, text=True)
def make(a, file, name, size=0, kind=0):
    fill(a, "ZorroDisk", 320, 52, file); fill(a, "ZorroDisk", 279, 105, name); at(a, "ZorroDisk", 544, 120); time.sleep(.8)
def adf(a):
    go(a, "ZorroDisk", "FLOPPY"); out = []
    for i, (hd, ofs) in enumerate(((0, 0), (0, 1), (1, 1), (1, 0))):          # one chooser changes each time
        if i: w = win_of(a, "ZorroDisk"); x, y = (344, 120) if i in (1, 3) else (149, 120); x += w["x"]; y += w["y"]; a.do("@down %d %d" % (x, y), "@wait 20"); pic(a, "pop%d" % i); a.do("@move %d %d" % (x, y + (-11 if i == 3 else 11)), "@wait 10", "@up %d %d" % (x, y + (-11 if i == 3 else 11))); time.sleep(.6)
        make(a, "Work:n%d.adf" % i, "Disk %d" % i); idle(a, "ZorroDisk"); pic(a, "made%d" % i); f = a.work + "/n%d.adf" % i; b = open(f, "rb").read(); out.append((len(b), b[:4])); need("kind %d" % i, out[-1], (1802240 if hd else 901120, b"DOS" + bytes([1 - ofs])))
        r = xdf("xdfscan", f).stdout; need("xdfscan " + r, " ok " in r, True); need("name", ("Disk %d" % i) in xdf("xdftool", f, "list").stdout, True)
    a.key("ESC"); time.sleep(1); need("ended", runs(a, "ZorroDisk"), False); return str(out)
def adf_os(a):
    """AmigaOS mounts it, writes on it, and finds it right"""
    go(a, "ZorroDisk", "FLOPPY"); make(a, "Work:os.adf", "My Empty"); idle(a, "ZorroDisk"); a.key("ESC"); time.sleep(1); r = a.do("C:DAControl LOAD DEVICE=DA0: PROTECT=NO Work:os.adf", "Wait 3", "Info DA0:", "Copy Work:smp DA0: ALL", "Wait 3", "List DA0: ALL", "C:DAControl EJECT DEVICE=DA0:", "Wait 2", t=90)
    f = a.work + "/os.adf"; s = xdf("xdfscan", f).stdout; need("mounted: " + r[:600], "My Empty" in r, True); l = xdf("xdftool", f, "list").stdout; need("written: " + l + r[-500:], "readme.txt" in l and "b.txt" in l, True); need(s, " ok " in s, True); return r.split("\n")[3] if r.count("\n") > 3 else r
def adf_ask(a):
    """is there already, bad names, places that cannot be written"""
    wrt(a, "old.adf", b"precious"); go(a, "ZorroDisk", "FLOPPY"); make(a, "Work:old.adf", "X"); pic(a, "ask"); a.do("@key 35 40"); time.sleep(1); need("Cancel keeps it", open(a.work + "/old.adf", "rb").read(), b"precious")
    at(a, "ZorroDisk", 544, 120); time.sleep(.8); a.do("@key 34 40"); idle(a, "ZorroDisk"); need("Replace", os.path.getsize(a.work + "/old.adf"), 901120); out = []
    for i, n in enumerate(("", "a:b", "a/b", " x")): make(a, "Work:bad%d.adf" % i, n); pic(a, "bad%d" % i); out.append(there(a, "bad%d.adf" % i)); a.do("@key 34 40"); time.sleep(.6)
    need("bad names", out, [False] * 4); make(a, "Work:ok.adf", "n" * 30); idle(a, "ZorroDisk"); need("30 characters", "n" * 30 in xdf("xdftool", a.work + "/ok.adf", "list").stdout, True)
    make(a, "NoSuch:x.adf", "X"); time.sleep(1); pic(a, "nodev"); need("only ours asks", len([w for w in a.wins() if "B" not in w["f"] and w["w"] > 160]), 2); a.do("@key 34 40"); time.sleep(.6); make(a, "Work:no/such/x.adf", "X"); pic(a, "nodir"); a.do("@key 34 40"); time.sleep(.6)
    a.do("C:DAControl LOAD DEVICE=DA0: PROTECT=NO Work:ok.adf", "Wait 3", t=60); make(a, "DA0:x.adf", "X"); idle(a, "ZorroDisk"); pic(a, "full"); l = a.do("List DA0:"); need("nothing left on the full disk: " + l, "x.adf" in l, False); need("still runs", runs(a, "ZorroDisk"), True)
    [a.do("@key 35 40", "@wait 20") for _ in range(2)]; a.key("ESC"); time.sleep(.6); a.key("ESC"); time.sleep(1); need("ended", runs(a, "ZorroDisk"), False); return "PASS"
def adf_pick(a):
    """no file named: it asks; Cancel; then with the keyboard"""
    go(a, "ZorroDisk", "FLOPPY"); at(a, "ZorroDisk", 544, 120); time.sleep(2); pic(a, "pick1"); n = len([w for w in a.wins() if "B" not in w["f"] and w["w"] > 160]); need("asks for a file", n, 2); w = [w for w in a.wins() if "A" in w["f"]][0]; a.click(w["x"] + 8, w["y"] + 5); time.sleep(1); need("Cancel", len([w for w in a.wins() if "B" not in w["f"] and w["w"] > 160]), 1)
    a.do("@key 37"); time.sleep(2); need("key M", len([w for w in a.wins() if "B" not in w["f"] and w["w"] > 160]), 2); a.key("RET"); time.sleep(1); idle(a, "ZorroDisk"); pic(a, "pick2"); need("RAM:Disk.adf", "901120" in a.do("List RAM:Disk.adf"), True); return ""
CASES = (rx_all, rx_icons, rx_many, rx_mem, rx_desk, job, rep, rep_menu, rep_nomv, rep_ver, adf, adf_os, adf_ask, adf_pick)
if __name__ == "__main__":
    import subprocess
    c = [f for f in CASES + (look2,) if f.__name__ in sys.argv[1:] or not sys.argv[1:] and f is not look2]
    for x, r, h in sorted(run([(f.__name__, guard(f)) for f in c], ready, n=len(c), network_card="0")): print("##", x, "=>", r[:900], "\n     HITS " + h[:1500] if h else "")
