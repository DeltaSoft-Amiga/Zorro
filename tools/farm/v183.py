"""v183.py [CASE...] - what 1.83 added: file operations that wait for each other, pause, the speed limit, and a server's
connection that breaks (Cut: between the Amigas and the servers of net.py). Pictures in farm/out/v183-*.png"""
from v182 import *
import v182, net, socket, threading, hashlib
def pic(a, n): a.shot(OUT + "/v183-%s.png" % n)
OPS = "Zorro - File Operations"
AL = {"a": 0x20, "c": 0x33, "e": 0x12, "l": 0x28, "r": 0x13, "p": 0x19, "s": 0x21}
def al(a, k): a.do("@key %x" % AL[k])
class Cut:
    """a port that passes on to one of the servers, breaks off after so many bytes (cuts), lets nobody in (shut) or stands still (hold)"""
    def __init__(self, port, ftp=False):
        self.to, self.ftp, self.cuts, self.shut, self.hold, self.n, self.conns, self.log, self.live = port, ftp, [], False, False, 0, 0, b"", []; self.port = self.listen(port)
    def listen(self, to, once=False):
        s = socket.socket(); s.bind(("127.0.0.1", 0)); s.listen(8)
        def go():
            while True:
                c, _ = s.accept()
                if self.shut: c.close(); continue
                try: u = socket.create_connection(("127.0.0.1", to), 5)
                except OSError: c.close(); continue
                u.settimeout(None); c.setsockopt(socket.SOL_SOCKET, socket.SO_SNDBUF, 16384); self.conns += not once; self.live += [c, u]
                for x, y, up in ((c, u, True), (u, c, False)): threading.Thread(target=self.pipe, args=(x, y, up, to == self.to and self.ftp), daemon=True).start()
                if once: s.close(); return
        threading.Thread(target=go, daemon=True).start(); return s.getsockname()[1]
    def pipe(self, x, y, up, ctrl):
        try:
            while True:
                b = x.recv(8192)
                while self.hold: time.sleep(.1)
                if not b: break
                if ctrl and up: self.log += b
                if ctrl and not up and b.startswith(b"229"): b = re.sub(rb"\|\|\|(\d+)\|", lambda m: b"|||%d|" % self.listen(int(m[1]), True), b)
                y.sendall(b); self.n += len(b)
                if self.cuts and self.n >= self.cuts[0]: self.cuts.pop(0); self.n = 0; self.drop(); return
        except OSError: pass
        for s in (x, y):
            try: s.shutdown(socket.SHUT_RDWR)
            except OSError: pass
    def drop(self):
        for s in self.live:
            try: s.shutdown(socket.SHUT_RDWR)
            except OSError: pass
        self.live = []
PORT = {"ftp": net.FP, "sftp": net.TP, "smb": net.MP, "samba": net.SP}
md5 = lambda p: hashlib.md5(open(p, "rb").read()).hexdigest()
def info(a): return rexx(a, "JOB INFO", "JOB WAITING", "JOB")
def until(a, want="NONE IDLE", t=60):
    """until JOB INFO starts so; what was seen"""
    global LINE
    seen = []; t0 = time.time(); e = t0 + t; line = LINE = []
    while time.time() < e:
        seen.append(rexx(a, "JOB INFO")[0][1]); w = seen[-1].split()
        if not line or line[-1][1:] != (w[1], w[5]) or time.time() - t0 - line[-1][0] > 5: line.append((round(time.time() - t0, 1), w[1], w[5]))
        if re.match(want, seen[-1]): return seen
        time.sleep(.3)
    pic(a, "late"); raise Bad("waited for %r: %s %s" % (want, seen[-1:], line[-25:]))
def files(a, d): return sorted(a.do("FailAt 30", "List >T:n %s FILES LFORMAT %%n" % d, "Type T:n").split())
def base(a, n=8, kb=3000):
    d = a.work + "/big"; a.do("Delete >NIL: Work:big ALL QUIET", t=40); os.makedirs(d, exist_ok=True); [open(d + "/b%d" % i, "wb").write(os.urandom(kb * 1000)) for i in range(n)]
    a.do("Delete >NIL: RAM:to RAM:big RAM:t2 ALL QUIET", "MakeDir RAM:to RAM:big RAM:t2", "Copy Work:big RAM:big QUIET", "Echo >RAM:one one", "Echo >RAM:two two", t=60)
    fresh(a, "GO RAM:big", "CMD SPLITV", "GO RAM:to 1", "CMD VIEWLIST"); time.sleep(1)
def copying(a): rexx(a, "ACTIVATE", "CMD SELALL", "CMD COPYOTHER", "JOB PAUSE"); time.sleep(.5); i = info(a); need("it runs, paused", i[0][1].split()[:2], ["COPY", "PAUSED"]); return i
def same_files(a, n=8):
    c = "chk%d" % (time.time() * 10); a.do("Copy >NIL: RAM:to Work:%s ALL" % c, t=60); c = a.work + "/" + c; need("files", sum(1 for i in range(n) if os.path.exists(c + "/b%d" % i) and md5(c + "/b%d" % i) == md5(a.work + "/big/b%d" % i)), n)
# --- the queue
def q_order(a):
    """two wait for a paused one, and are done in their order"""
    base(a); copying(a); rexx(a, "GO RAM:to 0", "GO RAM:t2 1"); rexx(a, "GO RAM: 0", "CMD SELNONE", "SELECT one", "CMD COPYOTHER"); time.sleep(.5); need("one waits", info(a)[1:], [(0, "1"), (0, "1")])
    rexx(a, "CMD SELNONE", "SELECT two", "CMD MOVEOTHER"); time.sleep(.5); need("two wait", info(a)[1][1], "2"); k = info(a)[0][1]; time.sleep(1.5); need("stands still", info(a)[0][1], k); need("not yet", files(a, "RAM:t2"), []); pic(a, "order")
    rexx(a, "JOB CONTINUE"); until(a); need("none waits", info(a)[1:], [(0, "0"), (0, "0")]); need("done", files(a, "RAM:t2"), ["one", "two"]); need("moved", "two" in files(a, "RAM:"), False); same_files(a); return ""
def q_stop(a):
    """the running one is stopped: what waits does not start by itself; the window says so"""
    base(a); copying(a); rexx(a, "GO RAM: 0", "GO RAM:t2 1"); rexx(a, "CMD SELNONE", "SELECT one", "CMD MOVEOTHER"); time.sleep(.3); rexx(a, "JOB CONTINUE"); rexx(a, "CMD ABORT"); time.sleep(2); i = info(a)
    need("held", (i[0][1], i[1][1], i[2][1]), ("NONE PAUSED 0 0 0 0 0", "1", "1")); need("not moved", "one" in files(a, "RAM:"), True); need("the window", OPS in titles(a), True); pic(a, "stop"); rexx(a, "JOB CONTINUE"); until(a); need("moved now", files(a, "RAM:t2"), ["one"]); rexx(a, "JOB PAUSE"); need("nothing to pause", info(a)[0][1], "NONE IDLE 0 0 0 0 0"); return ""
def q_skip(a):
    """something is skipped: a delete after it waits, a copy does not"""
    base(a, 3); a.do("Echo >RAM:to/b1 old"); rexx(a, "ACTIVATE", "CMD SELALL", "CMD COPYOTHER"); time.sleep(1.5); need("asks", any("exists" in t for t in titles(a)), True); rexx(a, "GO RAM: 0", "GO RAM:t2 1"); rexx(a, "CMD SELNONE", "SELECT one", "CMD COPYOTHER"); time.sleep(.3); rexx(a, "CMD SELNONE", "SELECT two", "CMD MOVEOTHER"); time.sleep(.3); need("two wait", info(a)[1][1], "2"); pic(a, "skip-ask")
    w = next(w for w in a.wins() if "exists" in w["t"]); a.click(w["x"] + w["w"] // 2, w["y"] + w["h"] - 13); time.sleep(3); i = info(a); pic(a, "skip"); need("the copy is done, the move held", (i[0][1].split()[1], i[1][1], files(a, "RAM:t2")), ("PAUSED", "1", ["one"])); need("skipped", a.do("Type RAM:to/b1").strip(), "old"); return ""
def q_skip2(a):
    """the delete right after a skipped one: held"""
    base(a, 3); a.do("Echo >RAM:to/b1 old"); rexx(a, "ACTIVATE", "CMD SELALL", "CMD COPYOTHER"); time.sleep(1.5); rexx(a, "GO RAM: 0", "GO RAM:t2 1"); rexx(a, "CMD SELNONE", "SELECT two", "CMD MOVEOTHER"); time.sleep(.3); w = next(w for w in a.wins() if "exists" in w["t"]); a.click(w["x"] + w["w"] // 2, w["y"] + w["h"] - 13); time.sleep(3); i = info(a); pic(a, "skip2")
    need("held", (i[0][1].split()[1], i[1][1]), ("PAUSED", "1")); need("window", OPS in titles(a), True); rexx(a, "JOB CANCEL ALL"); time.sleep(.5); i = info(a); need("gone", (i[0][1].split()[1], i[2][1]), ("IDLE", "0")); need("two stays", "two" in files(a, "RAM:"), True); return ""
def q_skip3(a):
    """something is skipped, a copy comes between, then a delete: held too"""
    base(a, 3); a.do("Echo >RAM:to/b1 old"); rexx(a, "ACTIVATE", "CMD SELALL", "CMD COPYOTHER"); time.sleep(1.5); need("asks", any("exists" in t for t in titles(a)), True); rexx(a, "GO RAM: 0", "GO RAM:t2 1"); rexx(a, "CMD SELNONE", "SELECT one", "CMD COPYOTHER"); time.sleep(.3); rexx(a, "CMD SELNONE", "SELECT two", "CMD MOVEOTHER"); time.sleep(.3); need("two wait", info(a)[1][1], "2")
    w = next(w for w in a.wins() if "exists" in w["t"]); a.click(w["x"] + w["w"] // 2, w["y"] + w["h"] - 13); time.sleep(3); i = info(a); need("the copy is done, the move held", (i[0][1].split()[1], i[1][1], files(a, "RAM:t2")), ("PAUSED", "1", ["one"])); rexx(a, "JOB CONTINUE"); until(a); need("moved now", files(a, "RAM:t2"), ["one", "two"]); return ""
def q_cut(a):
    """cut, and pasted twice"""
    base(a); copying(a); rexx(a, "GO RAM: 0", "GO RAM:t2 1"); rexx(a, "CMD SELNONE", "SELECT one", "CMD CUT"); rexx(a, "CMD SWITCH", "CMD PASTE", "CMD PASTE", "CMD PASTE"); time.sleep(.3); need("once", info(a)[1][1], "1"); rexx(a, "JOB CONTINUE"); until(a); need("moved", files(a, "RAM:t2"), ["one"]); rexx(a, "CMD PASTE"); need("empty now", info(a)[2][1], "0")
    rexx(a, "CMD COPY"); need("undo", rexx(a, "CMD UNDO")[0][0], 0); until(a); need("back", "one" in files(a, "RAM:"), True); return ""
def q_win(a):
    """the window with the mouse: order, remove, pause, all"""
    base(a); copying(a); rexx(a, "GO RAM: 0", "GO RAM:t2 1")
    a.do("Echo >RAM:thr 3", "Echo >RAM:fou 4"); rexx(a, "CMD REFRESH"); time.sleep(.5)
    for f in ("one", "two", "thr", "fou"): rexx(a, "CMD SELNONE", "SELECT " + f, "CMD COPYOTHER"); time.sleep(.2)
    need("four", info(a)[1][1], "4"); front(a); m = [m for m in a.menus() if m["t"].startswith("File Operations")]; need("menu", len(m), 1); a.pick(m[0]["m"], m[0]["i"], m[0]["s"]); time.sleep(1.5); need("window", a.active()["t"], OPS); pic(a, "win1")
    w = a.active(); row = lambda n: (w["x"] + 200, w["y"] + 90 + n * 8)
    a.click(*row(1)); time.sleep(.4); pic(a, "win2"); al(a, "e"); time.sleep(.4); pic(a, "win3"); al(a, "l"); time.sleep(.3); al(a, "r"); time.sleep(.5); need("three", info(a)[1][1], "3"); pic(a, "win4"); al(a, "r"); need("nothing chosen", info(a)[1][1], "3")
    al(a, "c"); until(a); pic(a, "win5"); need("t2", files(a, "RAM:t2")[:1] != [], True); a.key("ESC"); time.sleep(.4); need("closed", OPS in titles(a), False); return ""
def q_speed(a):
    """the speed limit chosen in the window, with the mouse: what it shows is what counts (the texts and values need nothing of AmigaOS 4)"""
    base(a, 1, 10); got = []; rexx(a, "JOB LIMIT 0"); lim = lambda: int(re.search(r"NetworkLimit=(\d+)", open(a.sys + "/Prefs/Env-Archive/Zorro/Zorro.prefs").read())[1])
    for k, v in ((0, 0), (0, 70), (3, None), (1, None), (0, 2000)):
        if v is not None: rexx(a, "JOB LIMIT %d" % v)
        rexx(a, "CMD OPERATIONS"); time.sleep(1); w = a.active(); need("window", w["t"], OPS); x, y = w["x"] + 300, w["y"] + w["h"] - 18; a.shot(OUT + "/v183-speed%d.png" % len(got))
        if v is None: a.drag(x, y, x, y - 12 * k); time.sleep(.6); a.shot(OUT + "/v183-speed%db.png" % len(got))
        got.append(lim()); a.key("ESC"); time.sleep(.5)
    need("chosen one by one", got[2] != got[1] and got[2] in (0, 10, 25, 50, 100, 250, 500, 1000, 2000) and got[3] != got[2], True); return str(got)
def q_all(a):
    base(a); copying(a); rexx(a, "GO RAM: 0", "GO RAM:t2 1"); rexx(a, "CMD SELNONE", "SELECT one", "CMD MOVEOTHER"); rexx(a, "CMD OPERATIONS"); time.sleep(1); al(a, "a"); time.sleep(1); pic(a, "all");
    w = a.active(); a.click(w["x"] + 45, w["y"] + w["h"] - 13); time.sleep(1.5); i = info(a); need("none", (i[0][1].split()[1], i[1][1]), ("IDLE", "0")); need("one stays", "one" in files(a, "RAM:"), True); need("no half", len(files(a, "RAM:to")) < 8, True); m = a.mem()
    for _ in range(8): rexx(a, "JOB", "CMD OPERATIONS"); time.sleep(.6); a.key("ESC"); time.sleep(.3)
    time.sleep(1); d = m - a.mem(); need("memory lost %d" % d, d < 12000, True); return "%d bytes" % d
def q_quit(a):
    """without the desktop: quitting asks; yes ends it all"""
    base(a); quit_zorro(a); a.do("Run >NIL: <NIL: SYS:Utilities/Zorro RAM:big", "Wait 3"); rexx(a, "CMD SPLITV", "GO RAM:to 1", "GO RAM:big 0"); copying(a); rexx(a, "CMD SELNONE", "SELECT b1", "CMD MOVEOTHER"); need("waits", info(a)[1][1], "1"); front(a); m = [m for m in a.menus() if m["t"] == "Quit"]; a.pick(m[0]["m"], m[0]["i"], m[0]["s"]); time.sleep(1); pic(a, "quit")
    w = a.active(); need("asks", w["t"], "Zorro"); a.key("ESC"); a.click(w["x"] + w["w"] - 40, w["y"] + w["h"] - 13); time.sleep(.6); need("stays", info(a)[1][1], "1"); w = zwin(a); a.click(w["x"] + 8, w["y"] + 5); time.sleep(1); w = a.active(); need("closing asks", w["t"], "Zorro"); a.click(w["x"] + 40, w["y"] + w["h"] - 13); time.sleep(3); need("gone", "ZORRO" in a.do("Status"), False); need("no window", [t for t in titles(a) if "Zorro" in t], []); need("b1", "b1" in files(a, "RAM:big"), True); return ""
def q_mem(a):
    """forty of them, and the memory"""
    base(a, 2, 300); m = None
    for k in range(2):
        rexx(a, "ACTIVATE", "CMD SELALL", "CMD COPYOTHER", "JOB PAUSE"); rexx(a, *["GO RAM: 0", "GO RAM:t2 1", "CMD SELNONE", "SELECT one"] + ["CMD COPYOTHER"] * 40); i = info(a); need("wait", int(i[1][1]) >= 39, True); rexx(a, "JOB CANCEL ALL"); until(a); time.sleep(2); rexx(a, "GO RAM:big 0", "GO RAM:to 1"); a.do("Delete >NIL: RAM:to/#? RAM:t2/#? QUIET"); time.sleep(1.5)
        if k == 0: m = a.mem()
    d = m - a.mem(); need("memory lost %d" % d, d < 4000, True); return "%d bytes" % d
def q_rx(a):
    base(a, 2); o = rexx(a, "JOB LIMIT 70000", "JOB LIMIT -1", "JOB LIMIT 123", "JOB CANCEL", "JOB CANCEL ALL", "JOB CONTINUE", "JOB PAUSE", "JOB WAITING", "JOB PAUSE CONTINUE"); need("RC", [x[0] for x in o], [10, 10, 0, 0, 0, 0, 0, 0, 0]); need("kept", "NetworkLimit=123" in a.do("Type ENVARC:Zorro/Zorro.prefs"), True); a.rx("JOB LIMIT 250"); rexx(a, "CMD OPERATIONS"); time.sleep(1); pic(a, "limit250"); a.key("ESC"); rexx(a, "JOB LIMIT 123", "CMD OPERATIONS"); time.sleep(1); pic(a, "limit123"); rexx(a, "JOB LIMIT 0"); need("off", "NetworkLimit=0" in a.do("Type ENVARC:Zorro/Zorro.prefs"), True); return ""
def q_desk(a):
    """from the desktop's menu, with no window of Zorro"""
    quit_zorro(a); a.do("Run >NIL: <NIL: SYS:Utilities/Zorro DESKTOP", "Wait 4"); a.click(400, 600); time.sleep(.5); m = [m for m in a.menus() if m["t"].startswith("File Operations")]; need("menu", len(m), 1); a.pick(m[0]["m"], m[0]["i"], m[0]["s"]); time.sleep(2); need("window", OPS in titles(a), True); pic(a, "desk"); rexx(a, "QUIT"); time.sleep(2); need("closed with it", OPS in titles(a), False); return ""
# --- the network
def netgo(a, proto, up=False, kb=1500, n=1, small=0):
    d = net.SRV + "/" + a.name; shutil.rmtree(d, ignore_errors=True); os.makedirs(d); src = a.work + "/nsrc"; shutil.rmtree(src, ignore_errors=True); os.makedirs(src); t = src if up else d
    for i in range(n): open(t + "/f%d.bin" % i, "wb").write(os.urandom(kb * 1000))
    for i in range(small): os.makedirs(t + "/dir", exist_ok=True); open(t + "/dir/s%03d" % i, "wb").write(os.urandom(900))
    a.do("Delete >NIL: ENVARC:Zorro/known_hosts ENV:Zorro/known_hosts"); c = Cut(PORT[proto], proto == "ftp"); a.do("Delete >NIL: RAM:net ALL QUIET", "MakeDir RAM:net"); up and a.do("Copy Work:nsrc RAM:net ALL QUIET", t=60)
    fresh(a, "CMD SPLITV", "GO RAM:net 1", "JOB LIMIT 0"); need("network", net.online(a), True); url = net.URL[proto]; net.URL = dict(net.URL); key = "%s-%s" % (proto, a.name); net.URL[key] = re.sub(r":(\d+)/", ":%d/" % (PORT[proto] if os.environ.get("DIRECT") else c.port), url, count=1); need("opens", net.go(a, key), True); return d, c
def start(a, up):
    if up: rexx(a, "CMD SWITCH")
    rexx(a, "CMD SELALL"); a.do("Run >NIL: <NIL: rx \"address ZORRO; 'CMD COPYOTHER'\""); e = time.time() + 5
    while time.time() < e and rexx(a, "JOB")[0][1] == "0": time.sleep(.1)
def check(a, d, up):
    chk = "chk%d" % (time.time() * 10)      # (a new one each time: see net.ram)
    if not up: a.do("Copy >NIL: RAM:net Work:%s ALL" % chk, t=90)
    x, y = (net.tree(a.work + "/nsrc"), net.tree(d)) if up else (net.tree(d), net.tree(a.work + "/" + chk)); need("the same %d files" % len(x), sorted(set(x.items()) ^ set(y.items()))[:6], [])
def limit(proto, up):
    def fn(a):
        d, c = netgo(a, proto, up, 1000); rexx(a, "JOB LIMIT " + os.environ.get("LIM", "100")); t = time.time(); start(a, up); until(a, "COPY WORKING", 20); t = time.time(); until(a, r"COPY WORKING [1-9]\d ", 20); pic(a, "limit-" + proto); until(a, t=40); s = time.time() - t; check(a, d, up); k = 100 / int(os.environ.get("LIM", "100")); need("seconds: %.1f" % s, 8 * k < s < 12 * k + 8, True); return "%.1f s" % s
    fn.__name__ = "limit_%s_%s" % (proto, "up" if up else "down"); return fn
def slow(proto, up, silent=False):
    """with a speed limit: breaks in the middle, or (silent) nothing moves any more until Zorro gives that connection up"""
    def fn(a):
        d, c = netgo(a, proto, up, 5000 if silent and not up else 1000); rexx(a, "JOB LIMIT 100"); start(a, up); until(a, r"COPY WORKING ([5-9]|\d\d) " if silent and not up else r"COPY WORKING [34]\d ", 30); n = c.conns; t = time.time()
        if silent: c.hold = True
        else: c.drop()
        e = time.time() + 50
        while c.conns == n and time.time() < e and not (silent and "RECONN" in rexx(a, "JOB INFO")[0][1]): time.sleep(.2)
        s = time.time() - t; c.hold = False; rexx(a, "JOB LIMIT 0"); until(a, t=60); check(a, d, up); need("connections", c.conns - n >= 1, True); need("noticed after %.1f s" % s, s < (45 if silent else 12), True); return "noticed after %.1f s" % s
    fn.__name__ = "%s_%s_%s" % ("silent" if silent else "slow", proto, "up" if up else "down"); return fn
def cut(proto, up):
    """breaks three times; gone on with (down), or sent again from the start of the file (up)"""
    def fn(a):
        d, c = netgo(a, proto, up, 3000, 2, 30); c.n = 0; c.cuts = [1200000, 900000, 700000] if not up else [3200000, 1000000, 1500000]; n = c.conns; start(a, up); seen = until(a, t=150); check(a, d, up); need("cuts left", c.cuts, []); need("connections", c.conns - n >= 3, True)
        need("asked nothing", [t for t in titles(a) if t == "Zorro"], []); need("gone on", up or proto != "ftp" or c.log.count(b"REST "), up or proto != "ftp" or 3); return "%d connections, %s" % (c.conns - n, "said so" if any("RECONN" in s for s in seen) else "quick")
    fn.__name__ = "cut_%s_%s" % (proto, "up" if up else "down"); return fn
def away(proto):
    """the server is gone for long: a question; Try Again after it is back"""
    def fn(a):
        d, c = netgo(a, proto, False, 2000, 1, 5); c.n = 0; c.cuts = [900000]; c_ = c; start(a, False)
        e = time.time() + 20
        while c.cuts and time.time() < e: time.sleep(.05)
        c.shut = True; until(a, "COPY RECONNECTING", 20); pic(a, "away-" + proto); e = time.time() + 110
        while time.time() < e and not [w for w in a.wins() if w["t"] == "Zorro"]: time.sleep(1)
        w = next(w for w in a.wins() if w["t"] == "Zorro"); pic(a, "away-ask-" + proto); c.shut = False; a.click(w["x"] + 45, w["y"] + w["h"] - 13); until(a, t=60); check(a, d, False); return ""
    fn.__name__ = "away_" + proto; return fn
def esc(proto):
    """stopped while it waits for the connection, and while nothing moves: quickly, no half file, and the next copy works"""
    def fn(a):
        d, c = netgo(a, proto, False, 2000); rexx(a, "JOB LIMIT 200"); start(a, False); until(a, "COPY WORKING [1-9]", 20); c.shut = True; c.drop(); until(a, "COPY RECONNECTING", 20); time.sleep(4); t = time.time(); rexx(a, "JOB CANCEL"); until(a, t=40); s1 = time.time() - t; need("no half file", files(a, "RAM:net"), []); c.shut = False; rexx(a, "JOB LIMIT 200"); start(a, False); until(a, "COPY WORKING [1-9]", 20); c.hold = True; time.sleep(3); t = time.time(); rexx(a, "JOB CANCEL"); until(a, t=70); s2 = time.time() - t; l2 = LINE; c.hold = False
        rexx(a, "JOB LIMIT 0"); need("no half file", files(a, "RAM:net"), []); need("no window about it", [t for t in titles(a) if t == "Zorro"], []); pic(a, "esc-" + proto); start(a, False); until(a, t=60); check(a, d, False); rexx(a, "CMD REFRESH"); need("connected again", rexx(a, "CMD SELALL", "SELECTED")[1][1] != "0", True); need("soon: %.1f s, %.1f s, %s" % (s1, s2, l2), s1 < 8 and s2 < 12, True); return "%.1f s, %.1f s" % (s1, s2)
    fn.__name__ = "esc_" + proto; return fn
def halfup(proto):
    """an upload stopped by the user: soon, and no half file on the server, which answers all the time"""
    def fn(a):
        d, c = netgo(a, proto, True, 2000); rexx(a, "JOB LIMIT 200"); start(a, True); until(a, "COPY WORKING [2-9]", 20); t = time.time(); rexx(a, "JOB CANCEL"); until(a, t=40); s = time.time() - t; need("soon", s < 8, True); time.sleep(1); need("half file", sorted(x for x in os.listdir(d) if not x.startswith(".")), []); rexx(a, "JOB LIMIT 0"); start(a, False); until(a, t=60); check(a, d, True); return "%.1f s" % s
    fn.__name__ = "halfup_" + proto; return fn
def changed(proto):
    """the file is another one when the connection is back: all of it from the start"""
    def fn(a):
        d, c = netgo(a, proto, False, 2000); c.n = 0; c.cuts = [900000]; start(a, False); e = time.time() + 20
        while c.cuts and time.time() < e: time.sleep(.02)
        c.shut = True; c.drop(); open(d + "/f0.bin", "wb").write(os.urandom(2000000)); os.utime(d + "/f0.bin", (1700000000, 1700000000)); c.shut = False; until(a, t=90); check(a, d, False); return ""
    fn.__name__ = "changed_" + proto; return fn
def paused(proto):
    """paused in the middle, the connection goes meanwhile"""
    def fn(a):
        d, c = netgo(a, proto, False, 2000); rexx(a, "JOB LIMIT 400"); start(a, False); until(a, "COPY WORKING [1-9]", 20); rexx(a, "JOB PAUSE"); time.sleep(1.5); i = info(a)[0][1]; time.sleep(3); k = info(a)[0][1]; z = lambda t: int(t.split()[5]); need("one block at most was under way: %s, %s" % (i, k), 0 <= z(k) - z(i) <= 65536, True); time.sleep(4); need("still", info(a)[0][1], k); c.drop(); time.sleep(1); rexx(a, "JOB LIMIT 0", "JOB CONTINUE"); until(a, t=60); check(a, d, False); return ""
    fn.__name__ = "paused_" + proto; return fn
def deletes(proto):
    """a folder deleted on the server, with breaks; what a link in it leads to stays"""
    def fn(a):
        d, c = netgo(a, proto, False, 10, 1, 60); k = net.SRV + "/keep-" + a.name; shutil.rmtree(k, ignore_errors=True); os.makedirs(k + "/in"); open(k + "/in/precious", "w").write("x"); os.symlink(k, d + "/dir/link"); [os.makedirs(d + "/dir/sub%d" % i) for i in range(6)]; rexx(a, "CMD REFRESH"); time.sleep(1); rexx(a, "CMD SELNONE", "SELECT dir"); c.n = 0; c.cuts = [14000, 10000, 9000, 9000] if proto == "sftp" else [3000, 2500, 2000, 4000]
        a.do("Run >NIL: <NIL: rx \"address ZORRO; 'CMD DELETE'\""); time.sleep(1.5); w = next(w for w in a.wins() if "Delete" in w["t"]); a.click(w["x"] + 45, w["y"] + w["h"] - 13); q = 0; e = time.time() + 120
        while time.time() < e and "IDLE" not in info(a)[0][1]:
            w = [w for w in a.wins() if w["t"] == "Zorro"]
            if w: pic(a, "del-%s-%d" % (proto, q)); q += 1; a.click(w[0]["x"] + 45, w[0]["y"] + w[0]["h"] - 13)
            time.sleep(.5)
        proto == "samba" or need("precious", os.path.exists(k + "/in/precious"), True); left = sorted(os.listdir(d + "/dir")) if os.path.exists(d + "/dir") else []; return "left %s, %d questions, cuts left %s" % (left[:8], q, c.cuts)
    fn.__name__ = "deletes_" + proto; return fn
Q = [q_order, q_stop, q_skip, q_skip2, q_skip3, q_cut, q_win, q_speed, q_all, q_quit, q_mem, q_rx, q_desk]
P = ("ftp", "sftp", "smb", "samba")
N = [f(p, u) for p in P for u in (False, True) for f in (limit, cut, slow, lambda p, u: slow(p, u, True))] + [f(p) for p in P for f in (halfup, away, esc, changed, paused, deletes)]
if __name__ == "__main__":
    w = sys.argv[1:]; c = [f for f in Q + N if not w or f.__name__ in w or f.__name__.split("_")[0] in w]; anynet = any(f in N for f in c)
    if anynet: net.servers()
    for x, r, h in sorted(run([(f.__name__, guard(f)) for f in c], ready, n=min(len(c), int(os.environ.get("JOBS", "8"))), **({} if anynet else dict(network_card="0")))): print("##", x, "=>", r[:900], "\n     HITS " + h[:600] if h else "")
