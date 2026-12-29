"""clip.py [CASE...], clip.py secret - text and the system's clipboard: Ctrl and right Amiga in every field, passwords, Copy Path and Copy
Name (strfield.c). Needs zclip next to it (zclip.c); pictures in farm/out/clip-*.png"""
from desk import *
from PIL import Image
RAM_ = 0x80
C, X_, V, A_ = 0x33, 0x32, 0x34, 0x20
def got(a):
    for _ in range(5):                  # (on AmigaOS 3.9 the emulator's disk loses an answer now and then: that has no CLIP in it)
        r = a.do("Work:zclip GET")
        if "CLIP" in r: break
        time.sleep(.3)
    return r.strip("\n")[5:-1]
def put(a, t, raw=False):
    n = "clp%d" % (time.time() * 1000); open(a.work + "/" + n, "wb").write(t if raw else t.encode("utf-8")); a.do("Work:zclip PUTFILE Work:" + n)
def bg(a, c): a.do("Run >NIL: <NIL: rx \"address ZORRO; '%s'\"" % c); time.sleep(1.5)
def k(a, code, q): a.do("@key %x %x" % (code, q), "@wait 12")
def titles(a): return [w["t"] for w in a.wins() if w["t"]]
class Bad(Exception): pass
def need(what, g, w):
    if g != w: raise Bad("%s: %r, not %r" % (what, g, w))
def pic(a, n): a.shot(OUT + "/clip-%s.png" % n)
def begin(a, *rx): fresh(a, "GO RAM:z", "CMD VIEWLIST", *rx); front(a); put(a, "SENT")
def field(a, name, text):
    """the active field: copy, cut, paste with both keys"""
    for q, n in ((CTRL, "Ctrl"), (RAM_, "Amiga")):
        k(a, A_, q); k(a, C, q); need("%s: %s+C" % (name, n), got(a), text)
        put(a, "SENT"); k(a, X_, q); need("%s: %s+X" % (name, n), got(a), text)
        put(a, "SENT"); k(a, C, q); need("%s: nothing left after %s+X" % (name, n), got(a), "SENT")
        put(a, text); k(a, V, q); put(a, "SENT"); k(a, A_, q); k(a, C, q); need("%s: %s+V" % (name, n), got(a), text)
        put(a, "Q"); k(a, V, q); k(a, A_, q); put(a, "SENT"); k(a, C, q); need("%s: %s+V over what is marked" % (name, n), got(a), "Q")
        put(a, text); k(a, A_, q); k(a, V, q)
def path(a):
    begin(a); a.do("@key 28 8", "@wait 12"); field(a, "path", "Ram Disk:z"); put(a, "RAM:z/Drawer"); k(a, A_, CTRL); k(a, V, CTRL); pic(a, "path"); a.key("RET"); time.sleep(1.5)
    need("went there", a.rx("PATH").split("->")[-1].strip().split(":")[-1], "z/Drawer")
def rename(a):
    begin(a, "SELECT readme.txt"); bg(a, "CMD RENAME"); field(a, "rename", "readme.txt"); put(a, "pasted.txt"); k(a, A_, CTRL); k(a, V, CTRL); a.key("RET"); time.sleep(1.5)
    need("renamed", a.do("If EXISTS RAM:z/pasted.txt", "Echo yes", "EndIf").strip(), "yes")
def greek(a):
    n = "Καλημέρα.txt"; begin(a, "SELECT readme.txt"); put(a, n); bg(a, "CMD RENAME"); k(a, A_, CTRL); k(a, V, CTRL); time.sleep(.5); pic(a, "greek"); a.key("RET"); time.sleep(1.5)
    l = a.do("List RAM:z LFORMAT %n").encode("latin-1").decode("utf-8", "replace").split("\n"); need("the name in Greek", n in l, True)
    a.rx("CMD SELNONE", "FILTER #?.txt", "CMD SELALL", "CMD COPYNAME"); need("and back", got(a).encode("latin-1").decode("utf-8"), n)
def odd(a):
    """lines, control characters, nothing, a picture's worth of text"""
    begin(a, "SELECT readme.txt"); r = []
    for t, w in ((b"one\ntwo", "one"), (b"\r\n\nlast\n", "last"), (b"a\x01\x1b[1mb", "a[1mb"), (b"tab\there", "tab here"), (b"x" * 300, None), (b"y" * 9000, None), ("ά".encode() * 90, None), (b"\n\n", "readme.txt"), (b"", "readme.txt")):
        bg(a, "CMD RENAME"); k(a, A_, CTRL); put(a, t, True); k(a, V, CTRL); time.sleep(1 if len(t) > 999 else 0); put(a, "SENT"); k(a, A_, CTRL); k(a, C, CTRL); g = got(a); r.append("%r>%d" % (t[:9], len(g))); need("paste of %r" % t[:20], g, w) if w else need("cut of %r (%d %r)" % (t[:9], len(g), g[:12]), len(g) in (105, 106, 107) and t.startswith(g.encode("latin-1")) and not (len(g) % 2 and t[0] > 127), True); a.key("ESC"); time.sleep(1); need("closed", [t for t in titles(a) if "Rename" in t], [])
    a.do("Work:zclip CLEAR"); bg(a, "CMD RENAME"); k(a, V, CTRL); a.key("ESC"); time.sleep(1); return " ".join(r)
def batch(a):
    begin(a, "CMD SELALL"); bg(a, "CMD RENAME"); pic(a, "batch"); w = [t for t in titles(a) if "Items" in t]; need("window", len(w), 1); a.do("@click %d %d" % (640, 212), "@wait 9")
    v = next(v for v in a.wins() if "Items" in v["t"]); a.click(v["x"] + v["w"] // 2, v["y"] + 22); field(a, "batch", "*"); a.key("TAB"); time.sleep(.5); put(a, "txt"); k(a, V, CTRL); put(a, "SENT"); k(a, A_, CTRL); k(a, C, CTRL); pic(a, "batch2"); need("Tab, then the next field", got(a), "txt"); a.key("ESC")
def number(a):
    """the first number of Rename: integer.gadget's own paste of a long text stops the machine"""
    begin(a, "CMD SELALL"); bg(a, "CMD RENAME"); v = next(v for v in a.wins() if "Items" in v["t"]); a.click(v["x"] + 170, v["y"] + (68 if os.environ.get("FARM_CAF") else 48)); a.do("@wait 10"); pic(a, "number")
    def has(what, w): put(a, "SENT"); k(a, A_, CTRL); k(a, C, CTRL); pic(a, "number-" + what.split()[0]); need("number: " + what, got(a), w)
    has("start", "1")
    for q in (CTRL, RAM_):
        for t, w in (("42", "42"), ("7" * 3000, "42"), ("Ram Disk:z", "42"), ("file 12 x", "12"), ("123456789", "12"), ("", "12"), ("00000005", "5")):
            put(a, t) if t else a.do("Work:zclip CLEAR"); k(a, A_, q); k(a, V, q); has("%r with %x" % (t[:12], q), w)
        put(a, "SENT"); k(a, A_, q); k(a, X_, q)
        if not os.environ.get("FARM_CAF"): need("number: cut", got(a), "5")         # (that of 3.9 only deletes)
        put(a, "31"); k(a, V, q); has("over nothing", "31"); k(a, A_, q); a.do("@key 6 0", "@wait 9"); has("typed over what is marked", "6")
    a.key("ESC"); time.sleep(.5); a.key("ESC"); time.sleep(1); need("closed", [t for t in titles(a) if "Items" in t], [])       # (the first leaves the field)
def shiftdrag(a):
    """Shift moves, without it is copied"""
    y0 = 69 if os.environ.get("FARM_CAF") else 54; r = []
    for name, i, how, stays in (("readme.txt", 8, "", True), ("pic.png", 7, "SHIFT", False)):
        begin(a, "SELECT " + (name if not how else "empty")); w = front(a); time.sleep(.5); a.drag(w["x"] + 250, w["y"] + y0 + 17 * i, w["x"] + 250, w["y"] + y0, how); time.sleep(2.5)
        ls = lambda d: a.do("List %s LFORMAT %%n" % d).split(); need("%s in the drawer" % name, name in ls("RAM:z/Drawer"), True); need("%s stays" % name, name in ls("RAM:z"), stays)
def shown(a):
    """what a program puts into a field is drawn: string.gadget 47 leaves that to a class that stands on it"""
    begin(a, "GO RAM:z"); w = front(a); time.sleep(1); x0, y0 = w["x"] + 100, w["y"] + (22 if os.environ.get("FARM_CAF") else 14)
    def ink(n): pic(a, n); im = Image.open(OUT + "/clip-%s.png" % n).convert("L").crop((x0, y0, x0 + 400, y0 + 10)); return sum(im.histogram()[:60])
    r = [ink("shown1")]; a.rx("GO RAM:z/Drawer"); time.sleep(1); r.append(ink("shown2")); a.rx("GO SYS:"); time.sleep(1); r.append(ink("shown3"))
    need("ink of three paths %s" % r, min(r) > 60 and len(set(r)) == 3, True); return str(r)
def filt(a):
    begin(a); a.rx("CMD FIND"); time.sleep(1); put(a, "pic"); k(a, V, CTRL); time.sleep(1.5); pic(a, "filter"); field(a, "filter", "pic"); time.sleep(1); need("filtered", "2 of 11 items match" in a.rx("STATUS"), True)
def palette(a):
    begin(a); a.do("@key 19 9", "@wait 60"); put(a, "undo"); k(a, V, CTRL); time.sleep(.5); pic(a, "palette"); field(a, "palette", "undo"); a.key("ESC")
SAID = []
def ftpd():
    """a server that lets nobody in and remembers what it was told"""
    import socket, threading
    sv = socket.socket(); sv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1); sv.bind(("127.0.0.1", 2199)); sv.listen(8)
    def one(c):
        try:
            c.sendall(b"220 hello\r\n")
            for l in c.makefile("rb"):
                SAID.append(l.strip()); w = l[:4].upper()
                c.sendall(b"331 password?\r\n" if w == b"USER" else b"530 no\r\n" if w == b"PASS" else b"221 bye\r\n" if w == b"QUIT" else b"500 what\r\n")
        except OSError: pass
    def loop():
        while True: threading.Thread(target=one, args=(sv.accept()[0],), daemon=True).start()
    threading.Thread(target=loop, daemon=True).start()
def secret(a):
    """a password goes in from the clipboard and never out to it"""
    for _ in range(40):
        if "10.0.2" in a.do("ShowNetStatus", t=30): break
        time.sleep(1)
    begin(a); bg(a, "GO ftp://bob@10.0.2.2:2199/")
    for _ in range(40):
        if any(t.startswith("Connect to") for t in titles(a)): break
        time.sleep(.5)
    else: raise Bad("no password window: %s %s" % (titles(a), SAID))
    a.do("@text hidden7", "@wait 9"); pic(a, "secret")
    for q in (CTRL, RAM_, 0x40):
        for c in (C, X_):
            put(a, "SENT"); k(a, A_, q); k(a, c, q); need("the password stays in (%x %x)" % (c, q), got(a), "SENT")
            a.do("@key 4f 1", "@key 4f 1", "@key 4f 1", "@wait 5"); k(a, c, q); need("marked with Shift (%x %x)" % (c, q), got(a), "SENT")
    a.do(*["@key 41"] * 20, *["@key 46"] * 20, "@wait 5"); put(a, "Pasted9"); k(a, V, CTRL); pic(a, "secret2"); put(a, "SENT"); n = len(SAID); a.key("RET"); time.sleep(4); pic(a, "secret3")
    need("what the server was told", [x for x in SAID[n:] if x.startswith(b"PASS")], [b"PASS Pasted9"])
    a.key("TAB"); w = next(w for w in a.wins() if w["t"].startswith("Connect to")); a.click(w["x"] + w["w"] - 60, w["y"] + 18); field(a, "user name", "bob"); a.key("ESC"); time.sleep(.5); a.key("ESC"); return "ok"
def names(a):
    begin(a, "SELECT readme.txt")
    a.rx("CMD COPYPATH"); need("path", got(a), "Ram Disk:z/readme.txt"); a.rx("CMD COPYNAME"); need("name", got(a), "readme.txt"); front(a); time.sleep(.5)
    a.do("@key 33 9", "@wait 40"); need("Ctrl+Shift+C", got(a), "Ram Disk:z/readme.txt"); put(a, "SENT"); a.do("@key 33 8", "@wait 12"); need("Ctrl+C is for files", got(a), "SENT")
    a.rx("CMD SELNONE", "FILTER pic#?", "CMD SELALL", "CMD COPYNAME"); need("two names", got(a), "pic.jpg\npic.png"); a.rx("CMD COPYPATH"); need("two paths", got(a), "Ram Disk:z/pic.jpg\nRam Disk:z/pic.png"); pic(a, "two")
    a.rx("FILTER", "CMD SELNONE", "GO RAM:z/a.zip", "SELECT two.txt", "CMD COPYPATH"); x = got(a)
    a.rx("GO devices://", "CMD SELALL", "CMD COPYPATH"); y = got(a); a.rx("CMD COPYNAME"); return "zip %r devices %r names %r" % (x, y, got(a))
def many(a):
    begin(a); a.do("MakeDir RAM:z/m", "CD RAM:z/m", "LAB x", *["Echo >file_with_a_rather_long_name_%03d x" % i for i in range(200)], t=60); a.rx("GO RAM:z/m", "CMD SELALL"); m0 = a.mem()
    for _ in range(12): a.rx("CMD COPYPATH", "CMD COPYNAME")
    need("200 names", got(a).split("\n"), ["file_with_a_rather_long_name_%03d" % i for i in range(200)]); m = a.mem()
    for _ in range(12): a.rx("CMD COPYPATH", "CMD COPYNAME")
    return "memory %d %d %d" % (m0, m, a.mem())
def menus(a, only=None):
    r = []
    for what, x, y, n in (("file", 300, 205, "Copy Path as Text"), ("empty", 400, 420, "Copy Folder"), ("place", 60, 105, "Copy Path as Text")):
        if only and what != only: continue
        begin(a); w = front(a); a.click(w["x"] + x, w["y"] + y, "RIGHT"); time.sleep(.7); pic(a, "menu-" + what); a.key("ESC"); time.sleep(.4)
        for i in range(1, 20):
            put(a, "SENT") if i == 1 else None
            if i not in {"file": (7, 8, 9, 10), "empty": (4, 5), "place": (3, 4, 5)}[what]: continue
            begin(a); w = front(a); a.click(w["x"] + x, w["y"] + y, "RIGHT"); time.sleep(.6); a.key(*["DOWN"] * i); a.key("RET"); time.sleep(.8); g = got(a)
            if g != "SENT": r.append("%s %d %s" % (what, i, g))
    need("found in the menu", len({x.split()[0] for x in r}), 1 if only else 3); return "; ".join(r)
def menufile(a): return menus(a, "file")
def menuempty(a): return menus(a, "empty")
def menuplace(a): return menus(a, "place")
def closing(a):
    """open and close with a used field: the class goes with the program"""
    m = []
    for i in range(int(os.environ.get("ROUNDS", 5))):
        begin(a); a.do("@key 28 8", "@wait 9"); k(a, C, CTRL); need("copy", got(a), "Ram Disk:z"); quit_zorro(a); m.append(a.mem())
    return "memory %s" % m
def net(a):
    """ZorroNet's fields are of the same class"""
    a.do("Run >NIL: <NIL: SYS:Utilities/ZorroNet", "Wait 4", t=40); w = next(w for w in a.wins() if "ZorroNet" in w["t"]); pic(a, "net0"); a.click(w["x"] + 400, w["y"] + (58 if os.environ.get("FARM_CAF") else 42)); field(a, "ZorroNet", "any" if os.environ.get("FARM_CAF") else "3c589"); pic(a, "net"); a.key("ESC"); time.sleep(1); a.do("Break >NIL: `Status COMMAND SYS:Utilities/ZorroNet` C", "Wait 1"); need("it ends", "ZorroNet" in a.do("Status"), False)
CASES = [path, rename, greek, odd, batch, number, shiftdrag, shown, filt, palette, secret, names, many, menufile, menuempty, menuplace, closing, net]
def guard(f):
    def g(a):
        try: r = f(a) or ""; return "ok " + r
        except Bad as e: pic(a, "wrong-" + f.__name__); return "WRONG " + str(e)
    return g
def setup(a):
    shutil.copy(os.path.dirname(os.path.abspath(__file__)) + "/zclip", a.work + "/zclip"); sample(a)
if __name__ == "__main__":
    c = [f for f in CASES if (f.__name__ in sys.argv[1:] if sys.argv[1:] else f is not secret)]
    net = secret in c                   # this one wants the network: call it by itself, "clip.py secret"
    if net: ftpd()
    t = time.time(); res = run([(f.__name__, guard(f)) for f in c], setup, n=min(12, len(c)), **({} if net else {"network_card": "0"}))
    print("%d cases, %d s" % (len(res), time.time() - t))
    for x, r, h in sorted(res): print(x, "=>", r[:600], "\n     HITS " + h[:500] if h else "")
