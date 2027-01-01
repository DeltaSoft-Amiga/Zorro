"""logins.py [TEST...] - names and passwords of servers saved, used again, damaged and forgotten (keep.c, login.c)"""
from net import *
from net import wait as nwait
# (impacket's answer to a wrong password is damaged: only Samba and SFTP here)
U = {"sftp": ("sftp://10.0.2.2:%d/" % TP, "t", "t"), "samba": ("smb://10.0.2.2:%d/share/" % SP, os.environ["USER"], "test")}
def asks(a): return next((w for w in a.wins() if w["t"].startswith("Connect to 10.")), None)
def start(a, first=False):
    if asks(a): raise AssertionError("an old window is open")
    a.do("@break Zorro"); time.sleep(1.5); a.do("Run >NIL: <NIL: SYS:Utilities/Zorro RAM:", "Wait 3")
    for _ in range(40):
        if zwin(a): break
        time.sleep(.5)
def to(a, url, sec=40):
    """'ask': the window came; else the pane's path"""
    a.do("Run >NIL: <NIL: rx \"address ZORRO; 'GO %s'\"" % url); s = time.time()
    while time.time() - s < sec:
        time.sleep(.4)
        for w in a.wins():
            if w["t"].startswith("Zorro - Server"): a.click(w["x"] + 45, w["y"] + w["h"] - 13); time.sleep(1.5)
        if asks(a): return "ask"
        p = zwin(a)
        if p and p["t"] not in ("Ram Disk - Zorro", "RAM - Zorro") and "- Zorro" in p["t"]: time.sleep(.5); return a.rx("PATH").split("->")[-1].strip()
    return "nothing: %s, %s" % ([w["t"] for w in a.wins()], a.rx("ERROR"))
def shut(a):
    """Esc twice: the password field takes the first one"""
    for _ in range(3):
        if asks(a): a.key("ESC"); time.sleep(1)
    if asks(a): raise AssertionError("the window does not close")
def tick(a): w = asks(a); a.click(w["x"] + 14, w["y"] + int(w["h"] * .66)); time.sleep(.6)
def fill_in(a, user, pw, keep):
    """the name is there from the address; the tick leaves the cursor in the password"""
    if keep: tick(a)
    a.do("@key 32 80", "@text " + pw, "@wait 5"); a.shot(OUT + "/lg-filled-%s.png" % a.name); a.do("@key 44"); time.sleep(.5)
def files(a): return {n: open(p, "rb").read() if os.path.exists(p) else None for n, p in (("data", a.sys + "/Prefs/Env-Archive/Zorro/Logins"), ("key", a.sys + "/S/Zorro.key"))}
def put(a, b):
    """another content for the file, written by the Amiga"""
    n = "lgn%d" % (time.time() * 1000); open(a.work + "/" + n, "wb").write(b); a.do("Copy Work:%s ENVARC:Zorro/Logins" % n)
def need(what, got, want):
    if not (want(got) if callable(want) else got == want): raise AssertionError("%s: %s" % (what, str(got)[:300]))
def clean(a):
    a.do("Delete >NIL: ENVARC:Zorro/Logins S:Zorro.key S:k FORCE QUIET")       # (on the Amiga: it does not see at once what changes on this side)
    a.do("Delete >NIL: ENVARC:Zorro/known_hosts ENV:Zorro/known_hosts")
    if not online(a): raise AssertionError("no network")
    start(a)
opened = lambda x: x.lstrip("0 ").startswith(("smb://", "sftp://"))
def saves(proto):
    def fn(a):
        clean(a); url, u, p = U[proto]; r = to(a, url.replace("://", "://%s@" % u), 90); a.shot(OUT + "/lg-%s-ask.png" % proto); need("asks the first time", r, "ask")
        fill_in(a, u, p, True); time.sleep(4); a.shot(OUT + "/lg-%s-in.png" % proto); f = files(a); a.shot(OUT + "/lg-%s-in.png" % proto); print(proto, a.rx("PATH"), a.rx("ERROR")); need("saved", f["data"], lambda d: d and d[:4] == b"ZLG1"); need("the key", f["key"], lambda k: k and len(k) == 32 and len(set(k)) > 20)
        need("nothing readable", b"10.0.2" in f["data"] or b"smb" in f["data"] or b"sftp" in f["data"], False)
        named = url.replace("://", "://%s@" % u)
        start(a); r = to(a, url); need("opens by itself after a new start", r, opened); need("with the name", u + "@" in r, True)
        if proto == "sftp": start(a); r = to(a, url.replace("://", "://nobody@")); need("another name: asks", r, "ask"); shut(a)      # (Samba lets nobody in as a guest)
        # damaged: one bit
        start(a); d = bytearray(f["data"]); d[30] ^= 4; put(a, d); r = to(a, named); need("damaged: asks", r, "ask"); shut(a)
        for bad in (b"", b"ZLG1", os.urandom(20000), f["data"][:-1]):
            put(a, bad); start(a); need("damaged %d: asks" % len(bad), to(a, named), "ask"); shut(a)
        put(a, f["data"]); a.do("Rename S:Zorro.key S:k"); start(a); need("without the key: asks", to(a, named), "ask"); shut(a)
        a.do("Rename S:k S:Zorro.key"); start(a); g = files(a); print(proto, "data same", g["data"] == f["data"], "key same", g["key"] == f["key"], a.do("List S:Zorro.key S:k ENVARC:Zorro/Logins")); need("all back: opens", to(a, url), opened)
        # the key is there but does not read: another password saved now must not lock out the first one
        if proto == "samba":
            a.do("Protect S:Zorro.key -r"); start(a); k0 = files(a); need("key not readable: asks", to(a, named), "ask"); fill_in(a, u, p, True); time.sleep(4); a.do("Protect S:Zorro.key +r"); k1 = files(a)
            print("protected key", a.rx("PATH")); need("the key stays", k1["key"] == k0["key"], True); need("the file stays", k1["data"] == k0["data"], True); start(a); need("opens again", to(a, url), opened)
        # forgetting
        a.do("Run >NIL: <NIL: rx \"address ZORRO; 'CMD PASSWORDS'\""); time.sleep(2); a.shot(OUT + "/lg-%s-list.png" % proto); w = next(w for w in a.wins() if "Saved Passwords" in w["t"]); a.click(w["x"] + 50, w["y"] + w["h"] - 13); time.sleep(3)
        need("forgotten", files(a)["data"], None); start(a); need("asks again", to(a, named), "ask"); shut(a)
        return "ok key %s" % f["key"].hex()[:16]
    return fn
def notsaved(a):
    clean(a); url, u, p = U["samba"]; need("asks", to(a, url.replace("://", "://%s@" % u)), "ask"); fill_in(a, u, p, False); time.sleep(4); need("in", a.rx("PATH").split("->")[-1].strip(), opened); need("no file", files(a), {"data": None, "key": None})
    start(a); need("asks again", to(a, url.replace("://", "://%s@" % u)), "ask"); fill_in(a, u, "wrong", True); time.sleep(3); need("a wrong one: asks", bool(asks(a)), True); need("a wrong one is not kept", files(a)["data"], None); a.shot(OUT + "/lg-again.png")
    fill_in(a, u, p, False); time.sleep(4); need("the right one is, the tick stayed", files(a)["data"], lambda d: d is not None)
    # a second and a third server; the first stays
    start(a); need("sftp asks", to(a, "sftp://t@10.0.2.2:%d/" % TP, 90), lambda r: r == "ask" or opened(r)); n = len(files(a)["data"])
    if asks(a): fill_in(a, "t", "t", True); time.sleep(5)
    need("two kept", len(files(a)["data"]), lambda k: k > n); start(a); need("smb", to(a, url), opened); start(a); need("sftp", to(a, U["sftp"][0]), opened)
    # the disk is write protected: it says so and goes on
    return "ok"
def alike(a):
    """no two keys and no two files are the same"""
    ks = []
    for i in range(3):
        clean(a); to(a, "smb://%s@10.0.2.2:%d/share/" % (os.environ["USER"], SP)); fill_in(a, "", "test", True); s = time.time()
        while not files(a)["data"] and time.time() - s < 20: time.sleep(.2)
        print("%s after %.1f s, %s" % ("saved" if files(a)["data"] else "NOT saved", time.time() - s, a.rx("PATH", "ERROR").split())); ks.append((files(a)["key"], files(a)["data"]))
    need("all different", len({k for k, _ in ks}), 3); need("files", len({k for _, k in ks}), 3); return "ok " + " ".join(k.hex()[:12] for k, _ in ks)
def guard(f):
    def g(a):
        try: return f(a)
        except AssertionError as e: a.shot(OUT + "/lg-wrong-%s.png" % a.name); return "WRONG " + str(e)
    return g
if __name__ == "__main__":
    servers(); T = [("logins." + k, guard(saves(k))) for k in U] + [("logins.notsaved", guard(notsaved)), ("logins.alike", guard(alike))]
    for n, r, h in sorted(run([t for t in T if not sys.argv[1:] or t[0][7:] in sys.argv[1:]], sample, n=5)): print(n, "=>", r[:500], "\n     " + h[:900] if h else "")
