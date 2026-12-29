"""tools.py [CASE...] - ZorroDisk, ZorroHistory, ZorroShot, ZorroKeys (src/ztools). Pictures in farm/out/tools-*.png"""
from clip import *
import farm
import shutil, hashlib
T = "ZorroDisk ZorroHistory ZorroShot ZorroKeys ZorroClip".split()
def pict(a, n): a.shot(OUT + "/tools-%s.png" % n)
def go(a, name, args="", wait=3):
    a.do("Stack 8192", "Run >NIL: <NIL: SYS:Utilities/%s %s" % (name, args)); time.sleep(wait)
def runs(a, name): return name in a.do("Status")
def win_of(a, t): return next((w for w in a.wins() if w["t"].startswith(t)), None)
def prep(a):
    sample(a); a.install()
    for t in T: shutil.copy(ZORRO + "/" + t, a.work + "/" + t)
    for t in "zclip zfield zwin".split(): shutil.copy(ZORRO + "/tools/farm/" + t, a.work + "/" + t)
    for t in T: shutil.copy(ZORRO + "/" + t, a.sys + "/Utilities/" + t)
    if os.environ.get("FARM_68020"):    # that machine has the icons of the keymaps only
        for t in ("usa", "greek"):
            f = os.path.expanduser("~/Amiga/farm/r0/SYS/Devs/Keymaps/") + t
            if os.path.exists(f): shutil.copy(f, a.sys + "/Devs/Keymaps/" + t)
    a.do("Delete >NIL: ENV:Zorro/Start-#? ENVARC:Zorro/Start-#? ENV:Zorro/Keys ENVARC:Zorro/Keys ENV:Zorro/Shot ENVARC:Zorro/Shot QUIET")
def look(a):
    out = []
    for n, x in (("ZorroDisk", "SPACE"), ("ZorroDisk", "FLOPPY"), ("ZorroDisk", "DUPLICATES"), ("ZorroHistory", ""), ("ZorroShot", ""), ("ZorroKeys", "")):
        go(a, n, x); pict(a, "look-%s%s" % (n, x)); w = win_of(a, n); out.append("%s %s %s" % (n, x, w and (w["x"], w["y"], w["w"], w["h"])))
        a.key("ESC"); time.sleep(1.5); a.do("Break >NIL: `Status COMMAND SYS:Utilities/%s` C" % n); time.sleep(1); out.append(str(runs(a, n)))
    return " | ".join(out)
from zorroclip import up, act, val
LC = 0x40                               # left Amiga: V is the first button of a requester, B the last
def at(a, t, x, y, how=""): w = win_of(a, t); a.click(w["x"] + x, w["y"] + y, how); time.sleep(.4)
def fill(a, t, x, y, s): at(a, t, x, y); a.do("@key 20 8", "@wait 3", "@key 32 8", "@wait 5"); a.text(s); a.key("RET"); time.sleep(.3)
def wrt(a, p, b): f = a.work + "/" + p; os.makedirs(os.path.dirname(f), exist_ok=True); open(f, "wb").write(b)
def there(a, p): return os.path.exists(a.work + "/" + p)
def idle(a, t, s=60):
    """until two pictures in a row are the same"""
    old = None; e = time.time() + s
    while time.time() < e:
        time.sleep(1.2); pict(a, "x"); n = open(OUT + "/tools-x.png", "rb").read()
        if n == old: return
        old = n
def upto(f, s=12):
    e = time.time() + s
    while time.time() < e:
        try:
            if f(): return
        except (TypeError, KeyError, AttributeError): pass
        time.sleep(.2)
    raise Bad("it did not happen")
def space(a):
    shutil.rmtree(a.work + "/spc", ignore_errors=True)
    wrt(a, "spc/big/one", b"a" * 700000); wrt(a, "spc/big/in/two", b"b" * 200000); wrt(a, "spc/small/x", b"c" * 100000); wrt(a, "spc/file", b"d" * 500000); wrt(a, "spc/empty/y", b"")
    go(a, "ZorroDisk", "SPACE Work:spc"); idle(a, "ZorroDisk"); pict(a, "space1"); at(a, "ZorroDisk", 60, 69, "DOUBLE"); time.sleep(1); pict(a, "space2"); at(a, "ZorroDisk", 110, 350); time.sleep(1); pict(a, "space3")
    fill(a, "ZorroDisk", 200, 37, "SYS:"); at(a, "ZorroDisk", 630, 37); time.sleep(.7); pict(a, "space4"); idle(a, "ZorroDisk"); pict(a, "space5"); r = a.do("C:zdu SYS:", t=60).strip().split("\n")[-2:]
    a.key("ESC"); time.sleep(1.5); need("ended", runs(a, "ZorroDisk"), False); return str(r)
def stop(a):
    """Stop and the close gadget while it works"""
    go(a, "ZorroDisk", "SPACE"); at(a, "ZorroDisk", 630, 37); time.sleep(.2); at(a, "ZorroDisk", 635, 372); time.sleep(1); pict(a, "stop"); at(a, "ZorroDisk", 630, 37); time.sleep(.2); at(a, "ZorroDisk", 8, 4); time.sleep(3); need("ended", runs(a, "ZorroDisk"), False)
def dups(a, where="dup"):
    shutil.rmtree(a.work + "/dup", ignore_errors=True); x = bytes(range(256)) * 300; y = x[:-1] + b"!"
    for n, b in (("a/one", x), ("b/two", x), ("b/three", x), ("c/other", y), ("s1", b"12345"), ("s2", b"12345"), ("s3", b"12346"), ("i1.info", x), ("e1", b""), ("e2", b"")): wrt(a, "dup/" + n, b)
    go(a, "ZorroDisk", "DUPLICATES Work:dup"); at(a, "ZorroDisk", 630, 37); idle(a, "ZorroDisk"); pict(a, "dup1"); at(a, "ZorroDisk", 117, 293); pict(a, "dup2"); at(a, "ZorroDisk", 543, 293); time.sleep(.6); pict(a, "dup3")
    a.do("@key 34 40"); time.sleep(2.5); pict(a, "dup4")
    if len([w for w in a.wins() if w["t"].startswith("ZorroDisk")]) > 1: a.do("@key 34 40"); time.sleep(1); forever = True
    else: forever = False
    idle(a, "ZorroDisk"); pict(a, "dup5"); left = [n for n in "a/one b/two b/three".split() if there(a, "dup/" + n)], [n for n in "s1 s2".split() if there(a, "dup/" + n)]
    need("one of each stays", (len(left[0]), len(left[1])), (1, 1)); need("others", [n for n in "c/other s3 i1.info e1 e2".split() if not there(a, "dup/" + n)], [])
    a.key("ESC"); return "%s for ever: %s" % (left, forever)
def dupall(a):
    """all of a group marked by hand: one stays"""
    shutil.rmtree(a.work + "/dup", ignore_errors=True); [wrt(a, "dup/q%d" % i, b"same" * 99) for i in range(3)]
    go(a, "ZorroDisk", "DUPLICATES Work:dup"); at(a, "ZorroDisk", 630, 37); idle(a, "ZorroDisk")
    for i in range(3): at(a, "ZorroDisk", 22, 67 + i * 12)
    pict(a, "dupall1"); at(a, "ZorroDisk", 543, 293); time.sleep(.6); a.do("@key 34 40"); time.sleep(2)
    if len([w for w in a.wins() if w["t"].startswith("ZorroDisk")]) > 1: a.do("@key 34 40"); time.sleep(1)
    idle(a, "ZorroDisk"); pict(a, "dupall2"); need("left", sum(there(a, "dup/q%d" % i) for i in range(3)), 1); a.key("ESC")
def sums(a):
    b = open(ZORRO + "/ZorroDisk", "rb").read(); wrt(a, "sum.bin", b); go(a, "ZorroDisk", "DUPLICATES"); fill(a, "ZorroDisk", 270, 317, "Work:sum.bin"); out = []
    for i, h in enumerate((hashlib.sha256(b).hexdigest(), hashlib.sha1(b).hexdigest(), hashlib.md5(b).hexdigest().upper(), hashlib.sha256(b"x").hexdigest() + "  sum.bin")):
        fill(a, "ZorroDisk", 300, 332, h); at(a, "ZorroDisk", 619, 317); idle(a, "ZorroDisk"); pict(a, "sum%d" % i); out.append(h[:16])
    a.key("ESC"); return " ".join(out)
def floppy(a):
    src = open(a.dir + "/fd.adf", "rb").read(); go(a, "ZorroDisk", "FLOPPY"); fill(a, "ZorroDisk", 320, 52, "Work:out.adf"); at(a, "ZorroDisk", 170, 81); time.sleep(3); pict(a, "floppy1")
    e = time.time() + 280
    while time.time() < e and not (there(a, "out.adf") and os.path.getsize(a.work + "/out.adf") == len(src)): time.sleep(2)
    idle(a, "ZorroDisk"); pict(a, "floppy2"); need("read", open(a.work + "/out.adf", "rb").read() == src, True)
    new = bytes((i * 7 + i // 512) & 255 for i in range(901120)); wrt(a, "new.adf", new); fill(a, "ZorroDisk", 320, 52, "Work:new.adf"); at(a, "ZorroDisk", 490, 81); time.sleep(1); pict(a, "floppy3"); a.do("@key 34 40"); time.sleep(8); pict(a, "floppy4")
    idle(a, "ZorroDisk", 400); pict(a, "floppy5"); fill(a, "ZorroDisk", 320, 52, "Work:back.adf"); at(a, "ZorroDisk", 170, 81); e = time.time() + 280; time.sleep(3); pict(a, "floppy6")
    while time.time() < e and not (there(a, "back.adf") and os.path.getsize(a.work + "/back.adf") == len(src)): time.sleep(2)
    idle(a, "ZorroDisk"); need("written and read again", open(a.work + "/back.adf", "rb").read() == new, True)
    wrt(a, "bad.adf", b"x" * 1000); fill(a, "ZorroDisk", 320, 52, "Work:bad.adf"); at(a, "ZorroDisk", 490, 81); time.sleep(1); pict(a, "floppy7"); a.do("@key 34 40"); time.sleep(.5); a.key("ESC"); time.sleep(1); need("ended", runs(a, "ZorroDisk"), False)
def history(a):
    F = "react" if os.environ.get("FARM_CAF") else "text"     # no editor field on 3.9
    go(a, "ZorroHistory", "KEEP"); up(a)
    for t in ("first one", "Γειά σου Κόσμε", "two\nlines here", "first one", "last"): put(a, t); time.sleep(.5)
    act(a, F); a.do("@key 34 81"); time.sleep(1.5); pict(a, "hist1"); need("window", bool(win_of(a, "ZorroHistory")), True); a.key("DOWN"); time.sleep(.3); pict(a, "hist2"); a.key("RET"); time.sleep(2); need("clipboard", got(a).strip(), "first one"); need("hidden", bool(win_of(a, "ZorroHistory")), False)
    v = val(a, F); need("pasted", "first one" in v, True); act(a, F); a.do("@key 34 81"); time.sleep(1.5); pict(a, "hist3"); a.do("@key 46"); time.sleep(.4); pict(a, "hist4"); a.key("ESC"); time.sleep(1)
    go(a, "ZorroHistory", "KEEP", 1); need("KEEP shows nothing", bool(win_of(a, "ZorroHistory")), False); go(a, "ZorroHistory", "", 1.5); need("a second start shows it", bool(win_of(a, "ZorroHistory")), True); go(a, "ZorroHistory", "QUIT", 1.5); need("QUIT", runs(a, "ZorroHistory"), False); put(a, "after"); need("clipboard works on", got(a), "after"); return repr(v)
def intostr(a):
    """into the field of the program that was active"""
    out = []; go(a, "ZorroHistory", "KEEP"); up(a)
    for f in ("string react caps" if os.environ.get("FARM_CAF") else "string react text caps").split():
        put(a, "Zz"); time.sleep(.4); act(a, f); time.sleep(.8); pict(a, "into0-" + f); a.do("@key 34 81"); upto(lambda: win_of(a, "ZorroHistory")); time.sleep(1); pict(a, "into1-" + f); a.key("RET"); upto(lambda: not win_of(a, "ZorroHistory")); time.sleep(1.8); pict(a, "into-" + f); out.append((f, val(a, f), a.do("Type T:dbg", "Delete >NIL: T:dbg#?") if os.environ.get("ZDBG") else ""))
    need("pasted", [v for f, v, _ in out], ["Zzfirst", "Zzreact", "ZZCAPS"] if os.environ.get("FARM_CAF") else ["Zzfirst", "Zz", "one\ntwo\nZz", "ZZCAPS"])
    put(a, "clicked"); time.sleep(.4); act(a, "string"); a.do("@key 34 81"); upto(lambda: win_of(a, "ZorroHistory")); time.sleep(1); at(a, "ZorroHistory", 100, 29 if os.environ.get("FARM_CAF") else 17, "DOUBLE"); time.sleep(2); need("a double-click", got(a), "clicked"); need("away", bool(win_of(a, "ZorroHistory")), False); return str(out)
def many(a):
    """no leak, no crash: 80 texts, some long"""
    go(a, "ZorroHistory", "KEEP"); m = []
    for i in range(80): put(a, ("text %d " % i) * (1 if i % 5 else 6000)); m.append(int(a.do("@mem").split()[1])) if i % 20 == 19 else None
    go(a, "ZorroHistory", "", 2); pict(a, "many"); go(a, "ZorroHistory", "QUIT", 2); m.append(int(a.do("@mem").split()[1])); return str(m)
def ilbm(b):
    """our own reader: PIL has none"""
    from PIL import Image
    import struct
    at = 12; need("FORM", (b[:4], b[8:12], struct.unpack(">L", b[4:8])[0]), (b"FORM", b"ILBM", len(b) - 8)); c = {}
    while at < len(b): n = struct.unpack(">L", b[at + 4:at + 8])[0]; c[b[at:at + 4]] = b[at + 8:at + 8 + n]; at += 8 + n + (n & 1)
    w, h = struct.unpack(">HH", c[b"BMHD"][:4]); planes = c[b"BMHD"][8]; row = (w + 15) // 16 * 2; body = c[b"BODY"]; i = 0; out = bytearray()
    for y in range(h):
        px = [0] * w
        for p in range(planes):
            l = bytearray()
            while len(l) < row:
                k = body[i]; i += 1
                if k < 128: l += body[i:i + k + 1]; i += k + 1
                else: l += bytes([body[i]]) * (257 - k); i += 1
            v = int.from_bytes(l, "big") >> (row * 8 - w); s = bin(v)[2:].zfill(w); bit = 1 << p; px = [q | bit if ch == "1" else q for q, ch in zip(px, s)]
        for q in px: out += bytes((q & 255, q >> 8 & 255, q >> 16)) if planes == 24 else c[b"CMAP"][q * 3:q * 3 + 3]
    need("all of the body", i, len(body)); return Image.frombytes("RGB", (w, h), bytes(out))
def png(a, path):
    from PIL import Image
    if path.endswith(".iff"): return ilbm(open(a.work + "/" + path, "rb").read())
    return Image.open(a.work + "/" + path).convert("RGB")
def shotset(a, what, fmt): a.do("MakeDir >NIL: ENV:Zorro", 'Echo >ENV:Zorro/Shot "What=%d*NFormat=%d*NWait=0*NDrawer=Work:shots"' % (what, fmt)); shutil.rmtree(a.work + "/shots", ignore_errors=True); os.makedirs(a.work + "/shots")
def one(a):
    size = lambda: [os.path.getsize(a.work + "/shots/" + x) for x in sorted(os.listdir(a.work + "/shots")) if x.startswith("Shot")]; old = None; upto(size)
    while old != size(): old = size(); time.sleep(2)
    l = os.listdir(a.work + "/shots"); l = [x for x in l if x.startswith("Shot") and not x.endswith(".uaem")]; need("one file", len(l), 1); return png(a, "shots/" + l[0])
def same(x, y, box=None):
    from PIL import ImageChops
    y = y.crop(box) if box else y; x, y = (x, y) if box else [i.crop((0, 14, 1280, 690)) for i in (x, y)]; need("size", x.size, y.size); b = ImageChops.difference(x, y).convert("L").point(lambda v: 255 if v > 12 else 0); return sum(1 for p in b.get_flattened_data() if p) / (x.size[0] * x.size[1])
def shots(a, fmts=(0,)):
    from PIL import Image
    out = []; go(a, "ZorroClip", "KEEP", 1); a.do("Run >NIL: <NIL: SYS:Utilities/ZorroDisk", "Wait 3")
    for fmt in fmts:
        for what, box in ((0, None), (1, 1), (2, (100, 100, 301, 251))):
            shotset(a, what, fmt); a.do("@move 5 700"); time.sleep(.5); pict(a, "real"); real = Image.open(OUT + "/tools-real.png").convert("RGB"); go(a, "ZorroShot", "KEEP", 1.5); a.do("@key 19 81"); time.sleep(2.5)
            w = win_of(a, "ZorroDisk")
            if what == 1: a.do("@move %d %d" % (w["x"] + 50, w["y"] + 200), "@wait 10"); pict(a, "shotwin"); a.click(w["x"] + 50, w["y"] + 200); box = (w["x"], w["y"], w["x"] + w["w"], w["y"] + w["h"])
            if what == 2: a.drag(100, 100, 300, 250)
            time.sleep(1); im = one(a); im.save(OUT + "/tools-shot%d%d.png" % (fmt, what)); d = same(im, real, box); out.append("%d%d %s differs %.3f%%" % (fmt, what, im.size, d * 100)); go(a, "ZorroShot", "QUIT", 1.5); need("QUIT", runs(a, "ZorroShot"), False)
            if d > .03: raise Bad("not the same: %s" % out)
    shotset(a, 0, 0); go(a, "ZorroShot"); at(a, "ZorroShot", 116, 94); time.sleep(4); one(a); pict(a, "shotgui"); a.key("ESC"); time.sleep(1.5); need("ended", runs(a, "ZorroShot"), False)
    shotset(a, 2, 0); go(a, "ZorroShot", "KEEP", 1); a.do("@key 19 81"); time.sleep(1.5); a.key("ESC"); time.sleep(1); need("Esc: none", os.listdir(a.work + "/shots"), []); go(a, "ZorroShot", "QUIT", 1); return " | ".join(out)
def iffs(a): return shots(a, (1,))
def altshift(a):
    """Alt down, Shift down, Shift up, Alt up"""
    a.do("@raw 64 10", "@raw 60 11", "@raw e0 10", "@raw e4 0", "@wait 10")
def typed(a, *codes, q=0): act(a, "string"); k(a, X_, 0x80); [k(a, c, q) for c in codes]; return val(a, "string")
SIGN = 603 if os.environ.get("FARM_68020") else 1243      # where the sign is
def setkb(a):
    """the system's own command, without our tool"""
    up(a); r = [typed(a, 0x20)]
    for m in ("greek", "usa"): r.append(a.do("SetKeyboard " + m)); r.append(typed(a, 0x20))
    return repr(r)
def keys(a):
    a.do("MakeDir >NIL: ENV:Zorro", 'Echo >ENV:Zorro/Keys "Layout=usa*NLayout=greek"'); up(a); go(a, "ZorroKeys", "KEEP", 2); pict(a, "keys1"); need("English", typed(a, 0x20, 0x35), "ab")
    altshift(a); pict(a, "keys2"); need("Greek", typed(a, 0x20, 0x35), "\xe1\xe2"); put(a, "SENT"); act(a, "string"); k(a, X_, 0x80); put(a, "ok"); k(a, V, CTRL); need("Ctrl+V in Greek", val(a, "string"), "ok")
    altshift(a); need("English again", typed(a, 0x20), "a"); a.do("@key 40 40", "@wait 10"); need("left Amiga+Space", typed(a, 0x20), "\xe1")
    act(a, "string"); a.click(SIGN, 5); time.sleep(.4); pict(a, "keys3"); a.do("@key 20", "@wait 9"); v = val(a, "string"); need("a click, and the field stays active", v, "\xe1a")
    a.do("@raw 64 10", "@raw 20 10", "@raw a0 10", "@raw 60 11", "@raw e0 10", "@raw e4 0", "@wait 9"); need("Alt+A, then Shift: nothing", typed(a, 0x20), "a")
    a.do("Run >NIL: <NIL: NewShell CON:300/300/500/200/Tst", "Wait 2"); a.do("@front Tst"); a.do("@text echo >T:k ", "@key 20"); altshift(a); a.do("@front Tst", "@key 20", "@key 44", "@wait 20"); need("a Shell that was open", a.do("Type T:k").strip(), "a\xe1"); pict(a, "keys4")
    a.click(SIGN, 5, "RIGHT"); time.sleep(1.5); pict(a, "keys5"); need("settings", bool(win_of(a, "ZorroKeys")), True); a.key("ESC"); time.sleep(1); need("still there", runs(a, "ZorroKeys"), True); go(a, "ZorroKeys", "QUIT", 1.5); need("QUIT", runs(a, "ZorroKeys"), False); need("greek stays", typed(a, 0x20), "\xe1"); pict(a, "keys6")
    for _ in range(4): go(a, "ZorroKeys", "KEEP", 1); altshift(a); go(a, "ZorroKeys", "QUIT", 1)
    need("alive", typed(a, 0x20), "\xe1"); 
    if not os.environ.get("FARM_CAF"): r = a.do("SetKeyboard usa"); v = typed(a, 0x20); need("SetKeyboard " + r, v, "a")      # it does nothing on 3.9: setkb
def menukey(a):
    """a menu key of the right Amiga key while Greek is on, and names in Greek in Zorro"""
    begin(a, "SELECT readme.txt"); time.sleep(2)
    for d in ("ENV:", "ENVARC:"): a.do("MakeDir >NIL: %sZorro" % d, 'Echo >%sZorro/Keys "Layout=usa*NLayout=greek"' % d, "Echo >%sZorro/Start-ZorroKeys x" % d, "Echo >%sZorro/Start-ZorroHistory x" % d)
    quit_zorro(a); a.do("Run >NIL: <NIL: SYS:Utilities/Zorro DESKTOP", "Wait 3", "Run >NIL: <NIL: SYS:Utilities/Zorro RAM:z", "Wait 3"); a.rx("CMD VIEWLIST", "SELECT readme.txt"); need("started by Zorro", (runs(a, "ZorroKeys"), runs(a, "ZorroHistory")), (True, True)); pict(a, "menu0"); altshift(a); n = len(a.wins()); front(a); a.do("@key 28 80"); time.sleep(1.5); pict(a, "menu1"); a.key("ESC"); time.sleep(.5)
    front(a); bg(a, "CMD RENAME"); k(a, X_, 0x80); a.do("@key 20", "@key 35", "@wait 9"); pict(a, "menu2"); a.key("RET"); time.sleep(1.5); l = a.do("List RAM:z LFORMAT %n").encode("latin-1").decode("utf-8", "replace").split("\n"); need("a Greek name", "αβ" in l, True)
    altshift(a); front(a); a.rx("SELECT αβ".encode("utf-8").decode("latin-1")); bg(a, "CMD RENAME"); k(a, A_, 0x80); k(a, X_, 0x80); a.do("@key 20", "@key 35", "@wait 9"); a.key("RET"); time.sleep(1.5); need("then an English one", "ab" in a.do("List RAM:z LFORMAT %n").split("\n"), True)
def zmenu(a):
    begin(a); out = []
    for t, p in (("Disk Space", "ZorroDisk"), ("Clipboard H", "ZorroHistory"), ("Screenshot", "ZorroShot"), ("Keyboard L", "ZorroKeys")):
        front(a); m = [m for m in a.menus() if m["t"].startswith(t)]; need("menu " + t, len(m), 1); a.pick(m[0]["m"], m[0]["i"], m[0]["s"]); time.sleep(3); need(p, bool(win_of(a, p)), True); pict(a, "zmenu-" + p); (a.do("@front " + p), a.key("ESC")) if p != "ZorroHistory" else go(a, p, "QUIT"); time.sleep(1.5) if p != "ZorroKeys" else go(a, p, "QUIT"); need(p + " ended", runs(a, p), False)
CASES = [look, space, stop, dups, dupall, sums, floppy, history, intostr, many, shots, iffs, setkb, keys, menukey, zmenu]
def guard(f):
    def g(a):
        try: return f(a) or "PASS"
        except Bad as e: pict(a, f.__name__ + "-fail"); return "FAIL " + str(e)
    return g
if __name__ == "__main__":
    was = farm.Amiga.start
    def start(a, wait=60):              # with a disk in DF0:
        fd = a.dir + "/fd.adf"; b = bytearray((i * 13 + i // 512 * 5) & 255 for i in range(901120)); b[:4] = b"DOS\1"; open(fd, "wb").write(b); a.conf.update(floppy_drive_0=fd, writable_floppy_images=1, floppy_drive_speed=800); return was(a, wait)
    farm.Amiga.start = start
    want = sys.argv[1:]; res = run([(f.__name__, guard(f)) for f in CASES if not want or f.__name__ in want], prep, n=6)
    for n, r, h in sorted(res): print(n, "|", r, "|", h[:400])
