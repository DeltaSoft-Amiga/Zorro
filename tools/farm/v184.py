"""v184.py [CASE...] - what 1.84 added: saved connections and the settings of SSH, windows on screens of other sizes,
the preview of guides and archives. Pictures in farm/out/v184-*.png"""
from v183 import *
import v182, net, zipfile, io, struct
def pic(a, n): a.shot(OUT + "/v184-%s.png" % n)
CW = "Zorro - Connect to Server"; ENV = "/Prefs/Env-Archive/Zorro/"; SSHP = 2600 + net.OFF; KD = FARM + "/sshd%d" % net.OFF
def conf(a, n):
    p = a.sys + ENV + n; return open(p, encoding="latin-1").read() if os.path.exists(p) else None
def put(a, n, t):
    """written by the Amiga: it may still have the old one in its cache"""
    open(a.work + "/put", "wb").write(t if isinstance(t, bytes) else t.encode("latin-1")); a.do("MakeDir >NIL: ENVARC:Zorro/ssh ALL" if 0 else "FailAt 30", "MakeDir >NIL: ENVARC:Zorro/ssh", 'Copy Work:put "ENVARC:Zorro/%s"' % n)
def opened(a):
    front(a); a.do("Run >NIL: <NIL: rx \"address ZORRO; 'CMD CONNECT'\""); time.sleep(1.5); w = a.active(); need("window", w["t"], CW); return w
def field(a, w, k, t):
    """k: 0 address, 1 name, 2 key (from below); what is in it goes"""
    h = H_[0]; a.click(w["x"] + 130, w["y"] + w["h"] - h[k]); time.sleep(.3); a.do("@key 20 80", "@key 46"); t and a.do("@text " + t); time.sleep(.3)
H_ = [(63, 48, 33)]
def button(a, w, k): a.click(w["x"] + w["w"] * (2 * k + 1) // 8, w["y"] + w["h"] - 14); time.sleep(.8)
def ok(a): w = a.active(); need("a message", w["h"] < 200, True); a.click(w["x"] + w["w"] // 2, w["y"] + w["h"] - 14); time.sleep(.5)
# --- the window
def c_save(a):
    """save, again with the same name, delete, and what is no address"""
    a.do("Delete >NIL: ENVARC:Zorro/Servers ENVARC:Zorro/ssh/config"); fresh(a, "GO RAM:"); w = opened(a); pic(a, "conn0"); field(a, w, 0, "ftp://bob:secret@my.host:2100/pub/"); field(a, w, 1, "Zeta"); pic(a, "conn1"); button(a, w, 1)
    need("saved", conf(a, "Servers").split("\n")[1:], ["Zeta\t\tftp://bob@my.host:2100/pub", ""]); field(a, w, 0, "sftp://x/"); field(a, w, 1, ""); field(a, w, 2, "id_work"); button(a, w, 1); need("two, sorted", conf(a, "Servers").split("\n")[1:], ["x\tid_work\tsftp://x/", "Zeta\t\tftp://bob@my.host:2100/pub", ""]); pic(a, "conn2")
    field(a, w, 1, "ZETA"); field(a, w, 2, ""); button(a, w, 1); need("the same name", conf(a, "Servers").split("\n")[1:], ["x\tid_work\tsftp://x/", "ZETA\t\tsftp://x/", ""])
    field(a, w, 0, "http://bob:secret@x"); button(a, w, 1); pic(a, "conn3"); need("says so", a.active()["h"] < 200, True); ok(a); time.sleep(.5)
    a.click(w["x"] + 60, w["y"] + 42); time.sleep(.5); pic(a, "conn4"); k = len(conf(a, "Servers")); a.click(w["x"] + 300, w["y"] + w["h"] - 63); a.do("@key 20 80", "@key 46", "@text ftp://ftp:x//bob:secret@y/"); time.sleep(.3); button(a, w, 1); ok(a); field(a, w, 0, "ftp://bob:12/secret@y/"); button(a, w, 1); ok(a); need("no password", "secret" in conf(a, "Servers"), False); button(a, w, 2); pic(a, "conn5"); k = conf(a, "Servers").split("\n")[1:]; need("one gone", len(k), 2)
    button(a, w, 2); button(a, w, 2); need("none", conf(a, "Servers").split("\n")[1:], [""]); button(a, w, 2); a.key("ESC"); time.sleep(.5)
    if CW in titles(a): a.key("ESC"); time.sleep(.5)
    need("closed", CW in titles(a), False); return ""
def c_list(a):
    """many, with the SSH names; double click goes there (nobody answers: that is said)"""
    put(a, "ssh/config", "Host one two *.x\n HostName 127.0.0.1\n Port 9\nHost three\n"); put(a, "Servers", "# x\nbroken line\n" + "".join("Name %03d\t\tftp://127.0.0.1:9/%d\n" % (i, i) for i in range(199, 0, -1))); fresh(a, "GO RAM:"); w = opened(a); pic(a, "many0")
    a.click(w["x"] + 60, w["y"] + 42); time.sleep(.4); pic(a, "many1"); m = a.mem(); a.key("ESC"); time.sleep(.5)
    if CW in titles(a): a.key("ESC"); time.sleep(.5)
    need("closed", CW in titles(a), False)
    for _ in range(6): w = opened(a); a.key("ESC", "ESC"); time.sleep(.5)
    m = a.mem()
    for _ in range(6): w = opened(a); a.key("ESC", "ESC"); time.sleep(.5)
    d = m - a.mem(); need("memory lost %d" % d, d < 4000, True); w = opened(a); field(a, w, 0, "sftp://new/"); field(a, w, 1, "AAA"); button(a, w, 1); k = conf(a, "Servers").split("\n"); need("200", (len(k), k[1]), (202, "AAA\t\tsftp://new/")); field(a, w, 1, "AAB"); button(a, w, 1); time.sleep(.5); pic(a, "many2"); need("full: as it was", conf(a, "Servers").split("\n"), k); ok(a); a.key("ESC", "ESC"); return "%d bytes" % d
def c_old(a):
    """an address typed, Return: as before"""
    a.do("Delete >NIL: ENVARC:Zorro/Servers"); fresh(a, "GO RAM:"); need("net", net.online(a), True); w = opened(a); a.do("@key 32 80", "@text " + net.URL["ftp"], "@key 44"); time.sleep(5); need("there", a.rx("PATH").split("->")[-1].strip().startswith("0 ftp://"), True); need("no file", conf(a, "Servers"), None); w = opened(a); pic(a, "old"); a.key("ESC", "ESC"); return ""
# --- SSH
def sshd():
    shutil.rmtree(KD, ignore_errors=True); os.makedirs(KD + "/data/sub", mode=0o700); k = lambda n, *o: subprocess.run(["ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-f", KD + "/" + n, "-C", "test", *o], check=True); k("host"); k("good"); k("other")
    shutil.copy(KD + "/good.pub", KD + "/auth"); open(KD + "/data/it is here.txt", "w").write("yes")
    open(KD + "/conf", "w").write("Port %d\nListenAddress 127.0.0.1\nHostKey %s/host\nAuthorizedKeysFile %s/auth\nPasswordAuthentication no\nKbdInteractiveAuthentication no\nUsePAM no\nStrictModes no\nPidFile none\nSubsystem sftp internal-sftp -d %s/data\n" % (SSHP, KD, KD, KD))
    p = subprocess.Popen(["/usr/sbin/sshd", "-D", "-e", "-f", KD + "/conf"], stdout=subprocess.DEVNULL, stderr=open(KD + "/log", "w")); atexit.register(p.terminate); time.sleep(1); need("sshd", p.poll(), None)
def gone(a): a.do("Delete >NIL: ENVARC:Zorro/known_hosts ENVARC:Zorro/Servers ENVARC:Zorro/ssh/#? QUIET")
def to(a, url, go=True):
    """(Zorro answers nobody while it connects: only the windows are looked at)"""
    if go: a.do("Run >NIL: <NIL: rx \"address ZORRO; 'GO %s'\"" % url)
    for _ in range(120):
        time.sleep(.5); w = a.active()
        if w and w["t"].startswith("Zorro - Server"): pic(a, "trust"); a.click(w["x"] + 45, w["y"] + w["h"] - 13); time.sleep(1); continue
        if w and w["t"].startswith("Connect to "): return "asks"
        if zwin(a) and zwin(a)["t"].startswith("data"): return a.rx("PATH").split("->")[-1].strip()[2:]
    pic(a, "nothing"); return "nothing " + str(titles(a))
DATA = lambda: "" + KD + "/data"
def s_conf(a):
    """the name, user, port and key of the settings; a file both ways"""
    gone(a); put(a, "ssh/config", "# settings\r\nHost work wk\r\n\tHostName 10.0.2.2\r\n\tPort %d\r\n\tUser %s\r\n\tIdentityFile ~/.ssh/my_key\r\n" % (SSHP, os.environ["USER"])); put(a, "ssh/my_key", open(KD + "/good", "rb").read()); fresh(a, "CMD SPLITV", "GO RAM:z 1"); need("net", net.online(a), True); r = to(a, "sftp://work" + DATA()); need("there", r, "sftp://%s@work%s" % (os.environ["USER"], DATA())); pic(a, "ssh")
    need("known as", "[10.0.2.2]:%d" % SSHP in conf(a, "known_hosts"), True); rexx(a, "GO RAM:z 1", "GO sftp://work%s 0" % DATA(), "CMD SELALL", "CMD COPYOTHER"); until(a); time.sleep(.5); need("copied", a.do('Type "RAM:z/it is here.txt"').strip(), "yes"); return r
def s_key(a):
    """a key of its own, chosen in the window: kept with the server"""
    gone(a); put(a, "ssh/mine", open(KD + "/good", "rb").read()); put(a, "ssh/id_ed25519", open(KD + "/other", "rb").read()); fresh(a, "GO RAM:"); need("net", net.online(a), True); u = "sftp://%s@10.0.2.2:%d%s" % (os.environ["USER"], SSHP, DATA()); need("the usual one is no good", to(a, u), "asks"); a.key("ESC", "ESC"); time.sleep(1)
    w = opened(a); field(a, w, 0, u); field(a, w, 2, "mine"); pic(a, "key"); button(a, w, 0); p = to(a, u, False)
    need("there", p, u); need("kept", conf(a, "Servers").split("\n")[1:], ["10.0.2.2\tmine\t%s" % u, ""]); return ""
def s_bad(a):
    """settings that are damaged, or name what is not there"""
    gone(a); r = []; fresh(a, "GO RAM:"); need("net", net.online(a), True)
    for n, t in (("noise", bytes(random.randrange(256) for _ in range(9000))), ("long", b"Host " + b"a" * 30000), ("nokey", b"Host q\nHostName 10.0.2.2\nPort %d\nUser u\nIdentityFile nosuch\nIdentityFile Work:\nIdentityFile /\n" % SSHP)):
        put(a, "ssh/config", t); w = opened(a); pic(a, "bad-" + n); a.key("ESC", "ESC"); time.sleep(.5)
    r = to(a, "sftp://q/"); need("no way in", r, "asks"); a.key("ESC", "ESC"); time.sleep(1); return ""
# --- the windows
BOX = lambda a: [(w["x"], w["y"], w["w"], w["h"]) for w in a.wins() if w["t"].endswith("- Zorro")]
def scr(a): w = next(w for w in a.wins() if "B" in w["f"]); return w["w"], w["h"]
def prefs(a, **k):
    t = conf(a, "Zorro.prefs")
    for n, v in k.items(): t = re.sub(r"(?m)^%s=.*\n" % n, "", t) + "%s=%s\n" % (n, v)
    put(a, "Zorro.prefs", t); a.do("Delete >NIL: ENV:Zorro/Zorro.prefs")
def again(a): quit_zorro(a); a.do("Run >NIL: <NIL: SYS:Utilities/Zorro", "Wait 4")
def l_size(a):
    """the settings are of a bigger screen: made smaller; then back to what was there on this one"""
    fresh(a, "GO RAM:"); quit_zorro(a); W = int(re.search(r"ScreenWidth=(\d+)", conf(a, "Zorro.prefs"))[1]); HH = int(re.search(r"ScreenHeight=(\d+)", conf(a, "Zorro.prefs"))[1]); need("its line", "%dx%d/0=" % (W, HH) in conf(a, "Layouts"), True)
    a.do("Delete >NIL: ENVARC:Zorro/Layouts"); prefs(a, ScreenWidth=W * 2, ScreenHeight=HH * 2, WindowLeft=W // 2, WindowTop=HH // 2, WindowWidth=W, WindowHeight=HH); a.do("Run >NIL: <NIL: SYS:Utilities/Zorro", "Wait 4"); b = BOX(a)[0]; pic(a, "half"); ww, wh = max(W // 2, 400), max(HH // 2, 250); need("half %s" % (b,), all(abs(x - y) < 16 for x, y in zip(b, (min(W // 4, W - ww), min(HH // 4, HH - wh), ww, wh))), True)      # (never smaller than 400x250)
    quit_zorro(a); put(a, "Layouts", conf(a, "Layouts") + "1x1/0=1,1,1,1,0,0\n%dx%d/0=7,40,420,260,0,0\n" % (W * 2, HH * 2)); prefs(a, ScreenWidth=W * 2, ScreenHeight=HH * 2, WindowLeft=0, WindowTop=11, WindowWidth=W, WindowHeight=HH); a.do("Run >NIL: <NIL: SYS:Utilities/Zorro", "Wait 4"); need("as it was here", BOX(a)[0], b); quit_zorro(a); k = conf(a, "Layouts"); need("the others stay", ("1x1/0=" in k, "%dx%d/0=7,40,420,260" % (W * 2, HH * 2) in k, k.count("%dx%d/0=" % (W, HH))), (True, True, 1))
    for t in ("", "x" * 9000, "\n\n,,,x/=\n1x\n%dx%d/0=\n%dx%d/0=1,2,3\n" % (W, HH, W, HH), "%dx%d/0=99999,-99999,99999,1,7,7\n" % (W, HH)):
        put(a, "Layouts", t); prefs(a, ScreenWidth=W * 2, ScreenHeight=HH * 2); a.do("Run >NIL: <NIL: SYS:Utilities/Zorro", "Wait 4"); x = BOX(a); need("damaged %r" % t[:20], len(x) == 1 and x[0][0] >= 0 and x[0][0] + x[0][2] <= W and x[0][1] + x[0][3] <= HH, True); quit_zorro(a)
    return str(b)
def l_sess(a):
    """windows that open again: three of them, on another screen and back"""
    a.do("Delete >NIL: ENVARC:Zorro/Layouts ENVARC:Zorro/Session"); fresh(a, "GO RAM:"); m = [m for m in a.menus() if m["t"].startswith("Reopen Windows")]; need("menu", len(m), 1); a.pick(m[0]["m"], m[0]["i"], m[0]["s"]); rexx(a, "CMD NEWWINDOW", "GO RAM:"); time.sleep(1); rexx(a, "CMD NEWWINDOW", "GO SYS:"); time.sleep(13); b = BOX(a); need("three", len(b), 3); s = conf(a, "Session"); W, HH = [int(x) for x in re.search(r"Screen=(\d+),(\d+)", s).groups()]; k = conf(a, "Layouts"); need("places", [k.count("%dx%d/%d=" % (W, HH, i)) for i in (1, 2, 3, 4)], [1, 1, 1, 0]); again(a); time.sleep(2); need("the same", sorted(BOX(a)), sorted(b)); quit_zorro(a)
    s2 = re.sub(r"Window=(\d+),(\d+),(\d+),(\d+)", lambda m: "Window=%d,%d,%d,%d" % tuple(2 * int(x) for x in m.groups()), conf(a, "Session")).replace("Screen=%d,%d" % (W, HH), "Screen=%d,%d" % (2 * W, 2 * HH)); put(a, "Session", s2); a.do("Run >NIL: <NIL: SYS:Utilities/Zorro", "Wait 6"); need("as they were here", sorted(BOX(a)), sorted(b)); pic(a, "sess"); quit_zorro(a)
    put(a, "Session", s2); a.do("Delete >NIL: ENVARC:Zorro/Layouts"); a.do("Run >NIL: <NIL: SYS:Utilities/Zorro", "Wait 6"); c = sorted(BOX(a)); need("made smaller %s %s" % (c, sorted(b)), len(c) == 3 and all(abs(x - y) < 24 for p, q in zip(c, sorted(b)) for x, y in zip(p, q)), True); quit_zorro(a); put(a, "Session", re.sub("Screen=.*\n", "", s2)); a.do("Run >NIL: <NIL: SYS:Utilities/Zorro", "Wait 6"); need("one of 1.83", len(BOX(a)), 3); return str(b)
# --- the preview
def pv(a, n, t=1.2): rexx(a, "CMD SELNONE", 'SELECT "%s"' % n if 0 else "SELECT " + n); time.sleep(t); pic(a, "pv-" + re.sub(r"\W", "_", n))
def p_files(a):
    d = a.work + "/pv"; os.makedirs(d + "/src/sub"); [open(d + "/src/file %d.txt" % i, "w").write("line\n" * 400 * i) for i in range(1, 40)]; open(d + "/src/sub/deep", "w").write("x" * 9000)
    a.do("CD Work:pv/src", "C:LhA >NIL: -r a Work:pv/a.lha #?", t=90); subprocess.run(["tar", "czf", "../t.tgz", "."], cwd=d + "/src"); subprocess.run(["tar", "cf", "../t.tar", "."], cwd=d + "/src")
    with zipfile.ZipFile(d + "/z.zip", "w", zipfile.ZIP_DEFLATED) as z: z.write(d + "/src/file 30.txt", "caf\u00e9 \u03b1\u03b2/one.txt"); z.writestr("dir/", ""); z.writestr("big", b"\0" * 5000000)
    zipfile.ZipFile(d + "/empty.zip", "w").close(); b = open(d + "/a.lha", "rb").read(); z = open(d + "/z.zip", "rb").read(); open(d + "/cut.lha", "wb").write(b[:len(b) // 3]); open(d + "/cut.zip", "wb").write(z[:len(z) // 2]); open(d + "/none.lha", "wb").write(b"no archive at all"); open(d + "/zero.zip", "wb").close(); open(d + "/noise.zip", "wb").write(os.urandom(30000))
    with zipfile.ZipFile(d + "/many.zip", "w") as m: [m.writestr("folder/a file with a name %05d" % i, "") for i in range(6000)]
    x = os.path.expanduser("~/.local/bin/xdftool"); q = d + "/disk.adf"; subprocess.run([x, q, "create", "+", "format", "My Disk", "+", "makedir", "Dir", "+", "write", d + "/src/file 3.txt", "Dir/three", "+", "write", d + "/src/file 1.txt", "one"], check=True); shutil.copy(d + "/disk.adf", d + "/hurt.adf"); f = open(d + "/hurt.adf", "r+b"); f.seek(880 * 512); f.write(os.urandom(1024)); f.close(); subprocess.run([x, d + "/blank.adf", "create"], check=True)
    subprocess.run(["7z", "a", "-bso0", d + "/s.7z", d + "/src/sub"]); subprocess.run(["7z", "a", "-bso0", "-ppw", d + "/locked.zip", d + "/src/sub/deep"]); open(d + "/big.hdf", "wb").truncate(3000000)
    shutil.copy(ZORRO + "/dist/Zorro.guide", d + "/help.guide"); open(d + "/cut.guide", "wb").write(open(d + "/help.guide", "rb").read()[:777]); open(d + "/onlyhead.guide", "w").write("@database x\n"); open(d + "/odd.guide", "wb").write(b"@DATABASE\n@node main \"\xc1 title\"\n@{b}bold@{ub} @{\"Link\" link x} \\@ @{\"cut\n@{\n@\n@endnode\n")
    a.do("C:zmkadf" if 0 else "Copy Work:pv RAM:pv ALL QUIET", t=40); rexx_ = [f for f in sorted(os.listdir(d)) if f != "src"]; fresh(a, "GO RAM:pv", "CMD VIEWLIST", "CMD PREVIEW"); time.sleep(1); m = a.mem()
    for f in rexx_: pv(a, f)
    m = a.mem()
    for _ in range(3):
        for f in rexx_: rexx(a, "CMD SELNONE", "SELECT " + f); time.sleep(.5)
    rexx(a, "CMD SELNONE", "SELECT " + rexx_[-1]); time.sleep(1); d = m - a.mem(); need("memory lost %d" % d, d < 60000, True); return "%d files, %d bytes" % (len(rexx_), d)
def p_walk(a):
    """the cursor runs over archives: nothing waits behind"""
    d = a.work + "/pv"; os.makedirs(d); b = io.BytesIO()
    with zipfile.ZipFile(b, "w") as m: [m.writestr("folder/a file with a name %05d" % i, "") for i in range(3000)]
    [open(d + "/n%02d.zip" % i, "wb").write(b.getvalue()) for i in range(25)]; fresh(a, "GO Work:pv", "CMD VIEWLIST", "CMD PREVIEW"); front(a); time.sleep(1); t = time.time(); a.key(*["DOWN"] * 20); rexx(a, "STATUS"); t = time.time() - t; need("took %.1f s" % t, t < 15, True); time.sleep(1); pic(a, "walk"); rexx(a, "CMD PREVIEW", "CMD PREVIEW"); return "%.1f s" % t
Q = [c_save, c_list, l_size, l_sess, p_files, p_walk]; N = [c_old, s_conf, s_key, s_bad]
def ready4(a): ready(a); [os.makedirs(a.sys + ENV + "ssh", exist_ok=True)]
if __name__ == "__main__":
    w = sys.argv[1:]; c = [f for f in Q + N if not w or f.__name__ in w or f.__name__.split("_")[0] in w]; anynet = any(f in N for f in c)
    if anynet: net.servers(); sshd()
    for x, r, h in sorted(run([(f.__name__, guard(f)) for f in c], ready4, n=min(len(c), int(os.environ.get("JOBS", "6"))), **({} if anynet else dict(network_card="0")))): print("##", x, "=>", r[:900], "\n     HITS " + h[:600] if h else "")
