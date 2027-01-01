"""net.py WORKERS [walk] - servers (FTP, SFTP, SMB) of this computer, seen from the test Amigas; each machine
has a folder of its own there. Copies both ways, moves, renames, deletes; walk: also every menu item"""
import hashlib, socket
from walk import *
SRV = FARM + "/srv"; PY = H + "/Amiga/tools/venv/bin/"
OFF = int(os.environ.get("FARM_PORTS", "0"))         # added to all ports: with folders of its own, next to somebody else's round
FP, TP, MP, SP = 2121 + OFF, 2222 + OFF, 4445 + OFF, 4446 + OFF
if OFF: SRV += str(OFF)
URL = {"ftp": "ftp://t:t@10.0.2.2:%d/" % FP, "sftp": "sftp://t:t@10.0.2.2:%d/" % TP, "smb": "smb://t:t@10.0.2.2:%d/share/" % MP, "samba": "smb://t:t@10.0.2.2:%d/share/" % SP,
       "guest": "smb://guest@10.0.2.2:%d/share/" % SP, "user": "smb://%s:test@10.0.2.2:%d/share/" % (os.environ["USER"], SP)}
def servers():
    os.makedirs(SRV, exist_ok=True)
    log = open(FARM + "/srv%d.log" % OFF, "w"); both = H + "/Amiga/tools/rig/both.py"
    if OFF:
        t = open(both).read().replace("2121", str(FP)).replace("2222", str(TP)).replace("range(40100,40120)", "range(%d,%d)" % (40100 + OFF, 40100 + OFF + 40)); both = FARM + "/both%d.py" % OFF; open(both, "w").write(t)
    ps = [subprocess.Popen([PY + "python", both, SRV], stdout=log, stderr=log),
          subprocess.Popen([PY + "python", "-u", PY + "smbserver.py", "-smb2support", "-debug", "-port", str(MP), "-username", "t", "-password", "t", "SHARE", SRV], stdout=open(FARM + "/imp%d.log" % OFF, "w"), stderr=subprocess.STDOUT)]
    T_ = H + "/Amiga/tools/samba"; c = open(T_ + "/smb.conf").read().replace(H + "/Amiga/tools/smbroot", SRV)
    if OFF:
        for d in ("run/ncalrpc", "lock", "state", "cache", "log"): os.makedirs(FARM + "/samba%d/" % OFF + d, exist_ok=True)
        shutil.copytree(T_ + "/private", FARM + "/samba%d/private" % OFF, dirs_exist_ok=True); c = c.replace(T_, FARM + "/samba%d" % OFF).replace("4446", str(SP))
    open(FARM + "/smb%d.conf" % OFF, "w").write(c)
    ps.append(subprocess.Popen(["/usr/sbin/smbd", "-F", "--no-process-group", "--debug-stdout", "-s", FARM + "/smb%d.conf" % OFF], start_new_session=True, stdin=subprocess.DEVNULL, stdout=open(FARM + "/samba%d.log" % OFF, "w"), stderr=subprocess.STDOUT))
    atexit.register(lambda: [p.terminate() for p in ps]); e = time.time() + 40
    for p in (FP, TP, MP, SP):
        while True:
            try: socket.create_connection(("127.0.0.1", p), 3).close(); break
            except OSError:
                if time.time() > e: raise
                time.sleep(.5)
def fill(a):
    d = SRV + "/" + a.name; shutil.rmtree(d, ignore_errors=True); shutil.copytree(a.work + "/smp", d, ignore=shutil.ignore_patterns("*.uaem")); return d
def tree(d):
    r = {}
    for p, _, fs in os.walk(d):
        for f in fs:
            if not f.endswith((".uaem", ".info")): r[os.path.relpath(p + "/" + f, d)] = hashlib.md5(open(p + "/" + f, "rb").read()).hexdigest()[:8]
    return r
def ram(a):
    n = "chk%d" % (time.time() * 10); a.do("Copy >NIL: RAM:z Work:%s ALL" % n, t=60); return tree(a.work + "/" + n)      # (a new one each time: the Amiga remembers a folder that was deleted here)
def wait(a, t=30):
    for _ in range(t * 2):
        time.sleep(.5); r = a.rx("STATUS")
        if "busy" not in r.lower(): break
    time.sleep(1)
def job(a, t=150):
    """until the copying ends"""
    time.sleep(1.5); e = time.time() + t
    while time.time() < e and not a.rx("JOB").strip().endswith("0"): time.sleep(.5)
    time.sleep(1)
def online(a):
    for _ in range(40):
        if "10.0.2" in a.do("ShowNetStatus", t=30): return True
        time.sleep(1)
    return False
def go(a, proto, sub=""):
    front(a); a.do("Run >NIL: <NIL: rx \"address ZORRO; 'GO %s%s/%s'\"" % (URL[proto], a.name, sub))
    for _ in range(40):
        time.sleep(.5)
        ws = [w for w in a.wins() if "B" not in w["f"]]
        if ws and not ws[0]["t"].endswith("- Zorro"): a.shot(OUT + "/net-%s-ask.png" % proto); a.click(ws[0]["x"] + 45, ws[0]["y"] + ws[0]["h"] - 13); time.sleep(2)      # the server's key: Trust
        elif zwin(a) and zwin(a)["t"].startswith(sub.rstrip("/") or a.name): return True
    return False
def copies(proto):
    def fn(a):
        d = fill(a); src = tree(d); o = []
        a.do("Delete >NIL: ENVARC:Zorro/known_hosts ENV:Zorro/known_hosts"); fresh(a, "CMD SPLITV", "GO RAM:z 1")
        if not online(a): return "no network"
        up = go(a, proto); a.shot(OUT + "/net-%s-list.png" % proto)
        if not up: return "did not open: " + repr(a.wins()[:2])
        a.do("Delete >NIL: RAM:z/#? ALL FORCE")
        def cmd(c, w=6): a.do("Run >NIL: <NIL: rx \"address ZORRO; '%s'\"" % c); time.sleep(w)
        cmd("CMD SELALL", 1); cmd("CMD COPYOTHER", 1); job(a); got = ram(a); a.shot(OUT + "/net-%s-down.png" % proto)
        o.append("down " + ("ok" if got == src else "WRONG %s" % sorted(set(got.items()) ^ set(src.items()))))
        cmd("CMD SELNONE", 1)
        for n in os.listdir(d): p = d + "/" + n; shutil.rmtree(p) if os.path.isdir(p) else os.remove(p)
        a.key("TAB"); time.sleep(1); cmd("CMD SELALL", 1); cmd("CMD COPYOTHER", 1); job(a); got = tree(d); a.shot(OUT + "/net-%s-up.png" % proto)
        o.append("up " + ("ok" if got == src else "WRONG %s" % sorted(set(got.items()) ^ set(src.items()))))
        a.key("TAB"); time.sleep(1); cmd("CMD RELOAD", 2); cmd("SELECT readme.txt", 1); cmd("CMD RENAME", 2); a.do("@key 32 80", "@text new name.txt", "@key 44"); time.sleep(3)
        o.append("rename " + ("ok" if os.path.exists(d + "/new name.txt") and not os.path.exists(d + "/readme.txt") else "WRONG %s" % os.listdir(d)))
        cmd("CMD MKDIR", 2); a.do("@key 32 80", "@text made here", "@key 44"); time.sleep(3)
        o.append("mkdir " + ("ok" if os.path.isdir(d + "/made here") else "WRONG %s" % os.listdir(d)))
        cmd("CMD RELOAD", 2); cmd("SELECT Drawer", 1); cmd("CMD DELETE", 2); a.shot(OUT + "/net-%s-del.png" % proto)
        w = a.wins()[0]; a.click(w["x"] + 45, w["y"] + w["h"] - 13); job(a)
        o.append("delete " + ("ok" if not os.path.exists(d + "/Drawer") else "WRONG %s" % os.listdir(d)))
        cmd("CMD RELOAD", 2); a.shot(OUT + "/net-%s-end.png" % proto)
        return "; ".join(o) + " " + quit_zorro(a)
    return ("copies." + proto, fn)
def refused(proto):
    """moving to a folder of the server that cannot be written: nothing may get lost here"""
    def fn(a):
        d = fill(a); shutil.rmtree(d); os.makedirs(d); os.chmod(d, 0o555)
        try:
            a.do("Delete >NIL: ENVARC:Zorro/known_hosts ENV:Zorro/known_hosts"); fresh(a, "CMD SPLITV")
            if not online(a): return "no network"
            a.do("Delete >NIL: RAM:q ALL FORCE", "MakeDir RAM:q RAM:q/hollow", "Echo >RAM:q/file text"); a.rx("GO RAM:q 1")
            if not go(a, proto): return "did not open: " + repr(a.wins()[:2])
            def cmd(c, w=1): a.do("Run >NIL: <NIL: rx \"address ZORRO; '%s'\"" % c); time.sleep(w)
            a.key("TAB"); time.sleep(1); cmd("CMD SELALL"); cmd("CMD MOVEOTHER", 5); n = 0
            while n < 8:
                w = a.wins()[0]
                if w["t"].endswith("- Zorro") or not w["t"].startswith("Zorro"): break
                a.shot(OUT + "/net-%s-refused%d.png" % (proto, n)); a.click(w["x"] + 45, w["y"] + w["h"] - 13); time.sleep(3); n += 1
            left = sorted(a.do("List RAM:q LFORMAT %n").split())
            return "%s, %d questions, %s" % ("ok" if left == ["file", "hollow"] else "LOST: only %s left" % left, n, quit_zorro(a))
        finally: os.chmod(d, 0o755)
    return ("refused." + proto, fn)
def search(proto):
    """names and words found below the first folder too"""
    def fn(a):
        d = SRV + "/" + a.name; shutil.rmtree(d, ignore_errors=True); os.makedirs(d + "/one/two"); want = ["needle.txt", "one/needle.txt", "one/two/needle.txt"]
        for f in want: open(d + "/" + f, "w").write("some magicword here\n")
        open(d + "/one/other", "w").write("nothing\n"); a.do("Delete >NIL: ENVARC:Zorro/known_hosts ENV:Zorro/known_hosts"); fresh(a)
        if not online(a): return "no network"
        if not go(a, proto): return "did not open: " + repr(a.wins()[:2])
        u = URL[proto] + a.name; o = []
        for how, cmd in (("name", "SEARCH needle " + u), ("words", 'SEARCH "" %s TEXT magicword' % u)):
            t = a.rx(cmd, "SLEEP 50", "WAIT", "CMD SELALL", "SELECTED 1", "SELECTED 2", "SELECTED 3", "SELECTED 4", t=90)
            got = sorted(l.split("/" + a.name + "/")[1] for l in t.splitlines() if l.startswith("SELECTED") and "-> 0 " in l)
            o.append(how + (" ok" if got == want else " WRONG %s | %s" % (got, t[-400:])))
        return "; ".join(o) + " " + quit_zorro(a)
    return ("search." + proto, fn)
def item(proto, it):
    def fn(a):
        fill(a); a.do("Delete >NIL: ENVARC:Zorro/known_hosts"); fresh(a)
        if not online(a): return "no network"
        if not go(a, proto): return "did not open " + repr(a.wins()[:2])
        a.rx("SELECT readme.txt"); front(a); w0 = [(v["t"], v["w"]) for v in a.wins()]
        r = a.pick(it["m"], it["i"], it["s"]); time.sleep(2.5)
        a.shot(OUT + "/net-%s-%02d-%02d-%02d.png" % (proto, it["m"], it["i"], it["s"] + 1))
        return "%s new=%s %s" % (r.strip(), [w["t"] for w in a.wins() if (w["t"], w["w"]) not in w0], quit_zorro(a))
    return ("%s|%d.%d.%d|%s" % (proto, it["m"], it["i"], it["s"], it["t"].split("  ")[0]), fn)
if __name__ == "__main__":
    servers(); jobs = [copies(p) for p in URL] + [search(p) for p in URL] + [refused(p) for p in ("ftp", "sftp", "samba")]
    if len(sys.argv) > 2 and sys.argv[2] != "walk": jobs = [j for j in jobs if j[0] in sys.argv[2:]]
    elif len(sys.argv) > 2: jobs = [item(p, i) for p in ("ftp", "sftp", "samba") for i in json.load(open(FARM + "/items.json"))]
    t = time.time(); res = run(jobs, sample, n=int(sys.argv[1]))
    print("%d done in %d s" % (len(res), time.time() - t))
    for x, r, h in sorted(res): print(x, "=>", r[:900], "\n     " + h[:600] if h else "")
