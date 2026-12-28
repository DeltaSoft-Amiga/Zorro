"""lists.py [WORKERS] [TEST...] - the list of a pane and Places (flist.c): mouse, keyboard, wheel, scrollers, titles, all of it.
What is selected is asked over ARexx and compared with what it must be; same(): after random actions the screen must be
the same as when everything is drawn again. FARM_68020=1: the slow machine; SEED=n: other random actions"""
import random, sys
from farm import *
import farm
farm.VERBOSE = True
P = 9 if REAL else 17                   # a row
SEED = int(os.environ.get("SEED", "1"))
X = ["txt", "jpg", "lha", "mod", "c", "guide", "adf", "library", "font", "", "pdf", "mp3"]

def files(d, n=90, t=1790000000):
    os.makedirs(d); v = []
    for i in range(6): v.append("Dir%d" % i); os.makedirs(d + "/Dir%d" % i); os.utime(d + "/Dir%d" % i, (t + i * 50000,) * 2)
    for i in range(n):
        f = "File %03d%s" % (i, "." + X[i % 12] if X[i % 12] else ""); v.append(f)
        open(d + "/" + f, "wb").write(b"hello\n" * (i * i * 7 % 4000)); os.utime(d + "/" + f, (t + i * 86400 * 3,) * 2)
    return v

class L:
    """a window on RAM:L or Work:L, and where its rows are"""
    def __init__(s, a, path="Work:L", n=90, setup=("CMD UNSPLIT", "CMD VIEWLIST")):
        s.a, s.path = a, path; a.do("@break Zorro", "@break ZorroMeter", "Delete >NIL: RAM:L ALL FORCE QUIET"); time.sleep(1)
        shutil.rmtree(a.work + "/L", ignore_errors=True); s.v = files(a.work + "/L", n)
        for f in os.listdir(a.sys + "/Prefs/Env-Archive/Zorro") if os.path.exists(a.sys + "/Prefs/Env-Archive/Zorro") else []:
            if f.startswith("Zorro.prefs"): os.remove(a.sys + "/Prefs/Env-Archive/Zorro/" + f)
        a.do("Delete >NIL: ENV:Zorro/#?", "Run >NIL: <NIL: SYS:Utilities/Zorro " + path, "Wait 3")
        for _ in range(40):
            if any("Zorro" in w["t"] and w["h"] > 150 for w in a.wins()): break
            time.sleep(.5)
        a.rx(*setup); s.settle(); s.find()
    def rx(s, *c):
        r = s.a.rx(*c); r = r.split("->", 1)[1].strip() if "->" in r else r.strip(); return r[2:] if r[:2] == "0 " else r
    def later(s, c):
        """with the button down Zorro may wait until it is let go: so this does not wait for Zorro"""
        s.a.do('Run >NIL: <NIL: rx "address ZORRO; \'%s\'"' % c); time.sleep(1.2)
    def settle(s): s.a.do("@wait %d" % (40 if REAL else 15))
    def win(s): return next(w for w in s.a.wins() if "Zorro" in w["t"] and w["h"] > 100)
    def find(s):
        """the first row, by clicking"""
        w = s.win(); s.w = w; s.x = w["x"] + int(w["w"] * .45); s.a.rx("SELECT Dir1"); y = w["y"] + (44 if REAL else 60); s.y0 = None
        for k in range(40):
            s.slow(); s.click(s.x, y + k * 2)
            if s.sel() == ["Dir0"]: s.y0 = y + k * 2 + 1; break
        if s.y0 is None: raise AssertionError("no first row found")
        s.a.do("@wait 60")
    def click(s, x, y, how=""): s.a.do("@click %d %d %s" % (x, y, how), "@wait 6")
    def row(s, k, how=""): s.click(s.x, s.y0 + k * P, how); s.a.do("@wait 4")
    def slow(s): s.a.do("@wait 55")             # not a double click
    def sel(s):
        with open(s.a.work + "/sel.rexx", "w") as f:
            f.write("/* */\naddress ZORRO\noptions results\ndo i = 1 to 9999\nresult = ''\n'SELECTED' i\nif rc ~= 0 | result = '' | result = 'RESULT' then do\nsay '#' i rc result\nleave\nend\nsay result\nend\n")
        o = s.a.do("rx Work:sel.rexx", t=60); v = [l.split("/")[-1].split(":")[-1] for l in o.splitlines() if l.strip() and l[0] != "#"]
        if not v and "# 1 5" not in o: print("SEL not read: %r, count %r" % (o[:200], s.a.rx("SELECTED")), flush=True)     # the reading failed, or nothing is selected?
        return v
    def top(s):
        """the name of the row on top"""
        s.slow(); s.row(0); r = s.sel(); s.slow(); return r[0] if len(r) == 1 else str(r)
    def shot(s, n): s.a.shot(OUT + "/ls-%s%s.png" % (n, "-68" if REAL else ""))

def eq(what, got, want):
    if got != want: raise AssertionError("%s: %s, not %s" % (what, str(got)[:300], str(want)[:300]))

def keys(a):
    l = L(a); v = l.v
    l.rx("SELECT Dir0"); a.key("DOWN", "DOWN"); l.settle(); eq("down 2", l.sel(), [v[2]])
    a.key(("DOWN", 1), ("DOWN", 1), ("DOWN", 1)); l.settle(); eq("shift down 3", l.sel(), v[2:6])
    a.key(("UP", 1)); l.settle(); eq("shift up", l.sel(), v[2:5]); a.key("UP"); l.settle(); eq("up", l.sel(), [v[3]])
    a.key((0x4d, 8)); l.settle(); n = l.sel(); print("ctrl down", n)
    a.key("UP"); a.do("@key 71"); l.settle(); e = l.sel(); a.do("@key 70"); l.settle(); h = l.sel(); print("home, end", h, e); eq("home", h, [v[0]]); eq("end", e, [v[-1]])
    a.do("@key 71"); l.settle(); l.shot("end"); a.do("@key 48"); l.settle(); p1 = l.sel(); a.do("@key 48"); l.settle(); p2 = l.sel()
    d = v.index(e[0]) - v.index(p1[0]); eq("page up twice", v.index(p1[0]) - v.index(p2[0]), d)
    if not 5 < d < 60: raise AssertionError("a page is %d rows" % d)
    a.rx("CMD SELALL"); l.settle(); eq("all", l.sel(), v); a.key("DOWN"); l.settle(); eq("after all", len(l.sel()), 1)
    return "page %d rows" % d

def mouse(a):
    l = L(a); v = l.v
    l.row(3); eq("click", l.sel(), [v[3]]); l.slow(); l.row(7); eq("another", l.sel(), [v[7]]); l.slow()
    l.row(9, "SHIFT"); eq("shift adds", l.sel(), [v[7], v[9]]); l.slow(); l.row(5, "SHIFT"); eq("shift adds above", l.sel(), [v[5], v[7], v[9]]); l.slow()
    l.row(7, "SHIFT"); eq("shift takes away", l.sel(), [v[5], v[9]]); l.slow()
    l.row(9); eq("a click on one of them", l.sel(), [v[9]]); l.slow()
    a.do("@click %d %d CTRL" % (l.x, l.y0 + 4 * P)); l.settle(); r = l.sel(); l.slow()
    l.row(2); l.slow(); l.row(2); eq("two slow clicks", l.sel(), [v[2]]); eq("still here", "L" in l.win()["t"], True); l.slow()
    a.do("@click %d %d DOUBLE" % (l.x, l.y0 + 2 * P)); time.sleep(1); l.settle()
    eq("a double click opens", l.rx("PATH"), "Work:L/Dir2"); eq("it is empty", l.rx("COUNT"), "0"); l.shot("empty")
    l.row(0); eq("a click on nothing", l.sel(), []); a.rx("CMD PARENT"); l.settle(); time.sleep(1.5); eq("back, on the one left", l.sel(), [v[2]])
    # below the last row
    a.rx("FILTER Dir"); l.settle(); eq("filter", l.rx("COUNT"), "6"); l.slow(); l.row(2); eq("in the filter", l.sel(), [v[2]]); l.slow(); l.row(9); eq("below", l.sel(), [v[2]]); l.shot("filter")
    return "ctrl+click: %s" % r

def sweep(a):
    l = L(a); v = l.v; w = l.win()
    a.drag(l.x, l.y0 + 2 * P, l.x + 3, l.y0 + 8 * P); l.settle(); eq("down 2-8", l.sel(), v[2:9]); l.slow()
    a.drag(l.x, l.y0 + 10 * P, l.x + 2, l.y0 + 6 * P); l.settle()
    r = l.sel(); eq("up 10-6", r, v[6:11]); l.slow(); l.row(0); l.slow()
    y = w["y"] + w["h"] - 4         # below the list: it scrolls
    a.do("@down %d %d" % (l.x, l.y0 + 3 * P), "@wait 2", "@move %d %d" % (l.x, l.y0 + 6 * P), "@move %d %d" % (l.x, y), "@wait 100", "@up %d %d" % (l.x, y)); l.settle()
    r = l.sel(); vis = (w["h"] - 60) // P; eq("from the pressed row on", r, v[3:3 + len(r)]); l.shot("sweep")
    if len(r) < vis: raise AssertionError("it did not scroll: %d rows" % len(r))
    l.slow(); l.row(0); l.slow(); a.do("@down %d %d" % (l.x, l.y0 + 5 * P), "@wait 2", "@move %d %d" % (l.x, l.y0 + 2 * P), "@move %d %d" % (l.x, l.w["y"] + 2), "@wait 330", "@up %d %d" % (l.x, l.w["y"] + 2)); l.settle()
    r = l.sel(); eq("scrolled up to the first", r[0], v[0]); return "%d rows up" % len(r)

def titles(a):
    l = L(a); v = l.v; w = l.win(); y = l.y0 - P + (1 if REAL else -3); l.row(3); out = []
    def order(): a.rx("CMD SELALL"); l.settle(); return l.sel()
    # the titles from the right: scan them, and see what each does
    seen = {}
    for x in range(w["x"] + w["w"] - 40, l.x - 60, -14):
        l.slow(); a.do("@click %d %d" % (x, y)); l.settle(); o = order(); k = ("rev " if o[0] == "Dir5" or o[-1] == "Dir0" else "") + str(o[6:9])
        seen.setdefault(str(o), x)
        if len(seen) >= 6: break
    l.shot("titles"); a.rx("CMD SORTNAME") ; l.settle()
    if len(seen) < 4: raise AssertionError("only %d orders: %s" % (len(seen), [s[:90] for s in seen]))
    for s in seen: eq("all of them there", sorted(eval(s)), sorted(v))
    return "%d orders" % len(seen)

def width(a):
    """columns with the mouse, and the list scrolled sideways"""
    l = L(a); v = l.v; w = l.win(); y = l.y0 - P + (1 if REAL else 2); im = a.shot(); sx, sy = (1, 1)
    before = im.crop((0, 0, 1280, 720)); l.shot("w0"); hit = None
    for x in range(l.x - 20, w["x"] + w["w"] - 60, 4):          # a line that can be moved: the picture changes, the order not
        a.do("@down %d %d" % (x, y), "@wait 2", "@move %d %d" % (x + 10, y), "@move %d %d" % (x + 40, y), "@wait 2", "@up %d %d" % (x + 40, y)); l.settle(); l.a.rx("CMD SELALL"); l.settle()
        if l.sel() != v: a.rx("CMD SORTNAME"); l.settle(); l.sel() != v and a.rx("CMD SORTNAME"); l.settle(); continue
        l.rx("SELECT Dir0"); l.settle(); now = a.shot(); hit = x; 
        if now.tobytes() != before.tobytes(): break
    l.shot("w1"); l.slow(); l.row(5); eq("a click after it", l.sel(), [v[5]])
    for k in range(4): l.slow(); a.do("@down %d %d" % (hit + 40 + 60 * k, y), "@wait 2", "@move %d %d" % (hit + 100 + 60 * k, y), "@wait 1", "@up %d %d" % (hit + 100 + 60 * k, y)); l.settle()
    l.shot("w2"); a.key((0x7b, 1), (0x7b, 1), (0x7b, 1)); l.settle(); l.shot("w3"); l.slow(); l.row(6); eq("a click, scrolled sideways", l.sel(), [v[6]]); a.key((0x7a, 1), (0x7a, 1), (0x7a, 1), (0x7a, 1), (0x7a, 1)); l.settle(); l.shot("w4")
    return "line at %s" % hit

def wheel(a):
    l = L(a); v = l.v; a.do("@move %d %d" % (l.x, l.y0 + 5 * P)); t = [l.top()]
    for n in (1, 3): a.do("@move %d %d" % (l.x, l.y0 + 5 * P)); a.key(*[0x7b and (0x7b, 0)] * n); l.settle(); t.append(l.top())
    i = [v.index(x) for x in t]; eq("three rows a notch", i, [0, 3, 12]); a.key(*[(0x7b, 0)] * 60); l.settle(); e = v.index(l.top()); l.shot("wheel")
    w = l.win(); a.key(*[(0x7a, 0)] * 60); l.settle(); eq("back at the top", l.top(), v[0])
    if not len(v) - 60 < e < len(v): raise AssertionError("the end: row %d on top" % e)
    return "last top %d of %d" % (e, len(v))

def scroller(a):
    l = L(a); v = l.v; w = l.win(); x = w["x"] + w["w"] - (15 if not REAL else 13); t = []
    im = a.shot(); bot = w["y"] + w["h"]
    # the arrows are at the lower end: look for the one that goes down by one
    dn = None
    for y in range(bot - 12, bot - 70, -3):
        a.do("@click %d %d" % (x, y)); l.settle(); k = l.top()
        if k == v[1]: dn = y; break
        if k != v[0]: a.do("@key 7a", "@key 7a", "@key 7a", *["@key 7a"] * 40); l.settle()
    if dn is None: raise AssertionError("no arrow found")
    a.do("@down %d %d" % (x, dn), "@wait 60", "@up %d %d" % (x, dn)); l.settle(); h = v.index(l.top())
    if h < 5: raise AssertionError("held down it went only to %d" % h)
    a.do(*["@key 7a"] * 60); l.settle(); eq("top again", l.top(), v[0])
    a.drag(x, l.y0 + 8, x, l.y0 + 8 + 10 * P); l.settle(); k = v.index(l.top()); l.shot("knob")
    if k < 8: raise AssertionError("the knob moved it only to %d" % k)
    a.drag(x, l.y0 + 8 + 10 * P, x, 20); l.settle(); eq("knob to the top", l.top(), v[0])
    return "held: %d rows, knob: %d" % (h, k)

def drag(a):
    l = L(a); v = l.v; w = l.win(); os.makedirs(a.work + "/T"); a.do("Delete >NIL: RAM:TT ALL", "MakeDir RAM:TT")
    a.rx("CMD SPLITV", "GO RAM:TT 1", "ACTIVATE"); l.settle(); l.x = w["x"] + int(w["w"] * .3); rx = w["x"] + int(w["w"] * .8)
    l.y0 += 0; a.key("TAB"); a.rx("GO Work:L 0"); l.settle(); im = l.shot("split")
    y0 = None
    for k in range(20):         # from below: not a title
        l.slow(); l.click(l.x, l.y0 + 3 * P - k * 2)
        if l.sel() == ["Dir0"] : y0 = l.y0 + 3 * P - k * 2 - P // 2; break
    if y0 is None: raise AssertionError("no row in the split")
    l.y0 = y0; l.slow()
    def there(): time.sleep(1.5 if not REAL else 6); return sorted(a.do("List RAM:TT LFORMAT %N").split("\n"))[1:]
    a.drag(l.x, l.y0 + 9 * P, rx, l.y0 + 9 * P); r = there(); eq("one, sideways", r, [v[9]])
    a.do("@click %d %d" % (l.x, l.y0 + 11 * P), "@wait 60", "@click %d %d SHIFT" % (l.x, l.y0 + 13 * P), "@wait 60"); l.settle(); eq("two chosen", l.sel(), [v[11], v[13]])
    a.drag(l.x, l.y0 + 13 * P, rx, l.y0 + 5 * P); r = there(); eq("two", r, [v[9], v[11], v[13]]); l.slow()
    a.do("@click %d %d" % (l.x, l.y0 + 15 * P), "@wait 60"); eq("another", l.sel(), [v[15]])
    a.drag(l.x, l.y0 + 15 * P, rx, l.y0 + 5 * P, "SHIFT"); r = there(); eq("moved", r, [v[9], v[11], v[13], v[15]]); eq("gone here", os.path.exists(a.work + "/L/" + v[15]), False)
    a.do("@down %d %d" % (l.x, l.y0 + 3 * P), "@move %d %d" % (l.x + 30, l.y0 + 3 * P), "@move %d %d" % (rx, l.y0 + 3 * P), "@wait 5", "@click %d %d RIGHT" % (rx, l.y0 + 3 * P), "@up %d %d" % (rx, l.y0 + 3 * P)); r = there(); l.shot("drag"); eq("the right button stops it", len(r), 4)
    # onto a folder of the same list
    a.key("ESC"); l.slow(); a.drag(l.x, l.y0 + 16 * P, l.x + 30, l.y0 + 1 * P); time.sleep(2 if not REAL else 7); r = sorted(f for f in os.listdir(a.work + "/L/Dir1") if not f.endswith(".uaem"))
    return "in Dir1: %s" % r

def places(a):
    l = L(a); w = l.win(); x = w["x"] + (60 if not REAL else 50); r = {}; l.shot("places")
    for y in range(l.y0 - P, l.y0 + 14 * P, P // 2):
        a.rx("GO Work:L"); a.do("@click %d %d" % (x, y)); time.sleep(.5 if not REAL else 1.5); l.settle(); m = [q for q in a.wins() if q["t"] == "Zorro" and q["h"] < 90]; m and a.click(m[0]["x"] + m[0]["w"] // 2, m[0]["y"] + m[0]["h"] - 12); p = l.rx("PATH"); r.setdefault(p, y)
    for p in ("desktop://", "devices://", "Ram Disk:"):
        if p not in r: raise AssertionError("never got to %s: %s" % (p, r))
    n0 = l.shot("places2"); a.do("Assign ZTEST: RAM:", "MakeDir RAM:bm"); a.rx("GO RAM:bm"); l.settle(); a.rx("CMD BOOKMARK"); l.settle(); l.shot("places3")
    a.do("@click %d %d RIGHT" % (x, l.y0 + 2 * P)); l.settle(); l.shot("places4"); a.key("ESC"); return "%d places" % len(r)

def refresh(a):
    """files come and go while it is shown: the selection and the place stay"""
    l = L(a, "RAM:L") if 0 else L(a); v = l.v; a.do("Copy Work:L RAM:L ALL QUIET"); a.rx("GO RAM:L"); l.settle(); v = [x for x in v]
    a.key(*[(0x7b, 0)] * 6); l.settle(); t = v.index(l.top()); eq("scrolled", t, 18); l.slow(); l.row(2); l.slow(); l.row(4, "SHIFT"); s = l.sel(); eq("chosen", s, [v[20], v[22]])
    a.do("Echo >RAM:L/zz9 x", "Echo >RAM:L/zz8 x"); time.sleep(3 if not REAL else 8); eq("came in", l.rx("COUNT"), str(len(v) + 2)); eq("same chosen", l.sel(), s); l.slow(); eq("same place", l.top(), v[18])
    a.do("Delete RAM:L/zz9 RAM:L/zz8 QUIET"); time.sleep(3 if not REAL else 8); eq("gone", l.rx("COUNT"), str(len(v)))
    a.do("Delete RAM:L ALL QUIET"); time.sleep(3 if not REAL else 9); l.shot("gone"); return "after the folder went: %s" % l.rx("PATH")

def alphabets(a):
    l = L(a, n=3); d = a.work + "/L/"
    a.do("Copy Work:L RAM:L ALL QUIET"); a.rx("GO RAM:L")
    for n in ("Αρχείο με όνομα.txt", "Архив.lha", "עברית.txt", "العربية.txt", "हिन्दी.txt", "ไทย.txt", "日本語.txt", "Łódź żółć.txt"): a.do('Echo >"RAM:L/%s" x' % n.encode().decode("latin-1"))
    a.rx("CMD REFRESH"); l.settle(); time.sleep(2); eq("count", l.rx("COUNT"), "17"); l.shot("alpha"); a.rx("CMD SELALL"); l.settle(); l.shot("alpha2")
    for k in range(17): a.key("DOWN")
    a.do("@key 71"); l.settle(); return same_now(l)

def letters(a):
    """the same with the fonts there: every name in its own letters, scrolled and selected"""
    d = a.sys + "/Fonts/Unicode"; os.makedirs(d, exist_ok=True); f = os.path.expanduser("~/Amiga/third_party/extras/fonts")
    for n in os.listdir(f): os.path.isfile(f + "/" + n) and shutil.copy(f + "/" + n, d + "/" + n)
    l = L(a, n=30); a.do("Copy Work:L RAM:L ALL QUIET"); a.rx("GO RAM:L")
    for k, n in enumerate(("\u0391\u03c1\u03c7\u03b5\u03af\u03bf \u03bc\u03b5 \u03cc\u03bd\u03bf\u03bc\u03b1", "\u0410\u0440\u0445\u0438\u0432", "\u05e2\u05d1\u05e8\u05d9\u05ea", "\u0627\u0644\u0639\u0631\u0628\u064a\u0629", "\u0939\u093f\u0928\u094d\u0926\u0940", "\u0e44\u0e17\u0e22", "\u65e5\u672c\u8a9e", "\u0141\u00f3d\u017a")):
        for j in range(3): a.do('Echo >"RAM:L/%s %d.txt" x' % (n.encode().decode("latin-1"), j))
    a.rx("CMD REFRESH"); l.settle(); time.sleep(4); a.do("@key 71"); time.sleep(3); l.shot("letters"); a.rx("CMD SELALL"); l.settle(); l.shot("letters2"); a.key("UP", "UP", ("UP", 1), (0x7a, 0), (0x7b, 0)); l.settle(); return same_now(l)

def same_now(l):
    """drawn bit by bit, or all at once: the same"""
    a = l.a; a.do("@move 2 2", "@wait 60"); l.settle(); x = a.shot(); a.rx("USETHEME " + getattr(l, "theme", "Amiga")); time.sleep(.3); l.settle(); y = a.shot()
    from PIL import ImageChops
    b = ImageChops.difference(x, y).getbbox()
    if b: x.save(OUT + "/ls-same-a-%s.png" % a.name); y.save(OUT + "/ls-same-b-%s.png" % a.name); raise AssertionError("not the same at %s" % (b,))
    return "the same"

def same(seed):
    def fn(a):
        r = random.Random(SEED * 1000 + seed); l = L(a); w = l.win(); log = []; X0, Y0, W, H = w["x"], w["y"], w["w"], w["h"]
        def one():
            k = r.randrange(16); x, y = r.randrange(X0 + 4, X0 + W - 4), r.randrange(l.y0, Y0 + H - 16)
            if k < 2: a.key(*[r.choice(["UP", "DOWN", ("DOWN", 1), ("UP", 1), (0x48, 0), (0x49, 0), (0x70, 0), (0x71, 0)]) for _ in range(r.randrange(1, 9))])
            elif k < 5: a.do("@move %d %d" % (x, y), *["@key %s" % r.choice(["7a", "7b", "7b", "7a 1", "7b 1"]) for _ in range(r.randrange(1, 12))])
            elif k < 7: a.do("@click %d %d %s" % (max(x, X0 + W // 4), y, r.choice(["", "SHIFT", "CTRL"])), "@wait 50")
            elif k < 9: a.drag(l.x, y, l.x + 3, r.randrange(l.y0, Y0 + H - 2)); a.do("@wait 30")
            elif k == 9: a.do("@click %d %d" % (r.randrange(l.x - 40, X0 + W - 30), l.y0 - P + 1), "@wait 30")
            elif k == 10: a.rx(r.choice(["FILTER File", "FILTER 1", 'FILTER ""', "FILTER zzz"]))
            elif k == 11: a.rx(r.choice(["CMD SELALL", "CMD SELNONE", "CMD REFRESH", "SELECT File", "CMD SPLITV", "CMD UNSPLIT", "CMD UNSPLIT", "CMD SPLITH", "CMD PREVIEW"]))
            elif k == 12: xx = X0 + W - 12; a.do("@down %d %d" % (xx, y), "@move %d %d" % (xx, r.randrange(l.y0, Y0 + H - 20)), "@wait 9", "@up %d %d" % (xx, y))
            elif k == 13: yy = l.y0 - P + 1; xx = r.randrange(l.x, X0 + W - 60); a.do("@down %d %d" % (xx, yy), "@move %d %d" % (xx + r.randrange(-60, 60), yy), "@wait 2", "@up %d %d" % (xx + 20, yy))
            elif k == 14: a.rx(r.choice(["CMD SORTSIZE", "CMD SORTDATE", "CMD SORTNAME", "CMD SORTTYPE"]))
            else: a.do("Echo >Work:L/new%d x" % r.randrange(5), "@wait 20")
            log.append(k)
        end = time.time() + (45 if not REAL else 150); n = 0
        while time.time() < end:
            for _ in range(r.randrange(1, 6)): one()
            if not l.rx("PATH").startswith("Work:L"): a.rx("GO Work:L")
            for q in a.wins():
                if q["t"].startswith("Zorro") and "- Zorro" not in q["t"] and q["h"] < H - 60: a.key("ESC"); time.sleep(.5)
            l.settle(); a.do("@wait 30"); n += 1
            try: same_now(l)
            except AssertionError as e: l.shot("notsame%d" % seed); raise AssertionError("%s after %s (round %d, seed %d)" % (e, log[-7:], n, seed))
        return "%d rounds, %d actions" % (n, len(log))
    return ("same%d" % seed, fn)

def huge(a):
    """5000 files: the times, the ends, everything selected, sorted, and the mouse alive meanwhile"""
    l = L(a, n=3); N = 5000 if not REAL else 1500
    open(a.work + "/mk", "w").write("MakeDir RAM:H\n"); a.do("Execute Work:mk"); open(a.work + "/mk.rexx", "w").write("/**/\ndo i=1 to %d\ncall open f,'RAM:H/n'right(i,5,0)'.txt','W'\ncall writech f,'x'\ncall close f\nend\n" % N); a.do("rx Work:mk.rexx", t=200)
    t = time.time(); a.rx("GO RAM:H", t=90); c = l.rx("COUNT"); eq("count", c, str(N)); r = ["read %.1f s" % (time.time() - t)]
    for n, k in (("end", "KEY 113"), ("home", "KEY 112"), ("all", "CMD SELALL"), ("none", "CMD SELNONE"), ("sort", "CMD SORTDATE"), ("sort back", "CMD SORTNAME"), ("filter", "FILTER 0499"), ("no filter", 'FILTER ""')):
        t = time.time(); a.rx(k, t=60); l.rx("COUNT"); r.append("%s %.1f" % (n, time.time() - t))
    a.rx("CMD SORTNAME") if l.top() != "n00001.txt" else None; l.settle(); w = l.win(); x = w["x"] + w["w"] - 13
    a.drag(x, l.y0 + 6, x, w["y"] + w["h"] - 80); l.settle(); k = l.top(); a.rx("KEY 113"); l.settle(); e = l.sel(); eq("the last", e, ["n%05d.txt" % N]); l.shot("huge")
    a.rx("GO RAM:"); l.settle(); return ", ".join(r) + ", knob to " + k

def rear(a):
    """scrolled while another window lies over it, and while half of it is off the screen"""
    l = L(a); w = l.win(); a.do("Run >NIL: <NIL: SYS:Utilities/ZorroMeter", "Wait 3"); a.do('Run >NIL: <NIL: NewShell "CON:%d/%d/%d/%d/OverIt"' % (w["x"] + w["w"] // 3, l.y0 + 2 * P, w["w"] // 3, 8 * P), "Wait 2")
    for c in ("KEY 113", "KEY 76", "KEY 76", "KEY 72", "KEY 112", "KEY 77", "KEY 77", "KEY 73", "CMD SELALL", "KEY 73", "KEY 77", "CMD SORTSIZE", "KEY 72", "CMD SORTNAME", "KEY 77"): a.rx(c)
    l.settle(); l.shot("under"); a.do("@move %d %d" % (l.x, l.y0 + 12 * P)); a.key(*[(0x7b, 0)] * 4, *[(0x7a, 0)] * 2); l.settle()
    a.do('Echo >RAM:x "x"'); a.do("@front OverIt"); a.do("@front Zorro"); a.do("@click %d %d" % (w["x"] + 300, w["y"] + 5)); a.do("@break NewShell")
    l.slow(); a.do("@click %d %d" % (w["x"] + w["w"] - 10, w["y"] + 5)); l.settle()
    return "seen"

def resize(a):
    """the size changed again and again, small and large, while it is scrolled"""
    r = random.Random(SEED); l = L(a); n = 0
    for k in range(14):
        w = l.win(); x, y = w["x"] + w["w"] - 5, w["y"] + w["h"] - 4; W, H = (640, 256) if REAL else (1280, 720)
        a.drag(x, y, r.randrange(w["x"] + 120, W), r.randrange(w["y"] + 70, H)); time.sleep(.6); l.settle(); a.rx(r.choice(["KEY 73", "KEY 113", "KEY 112", "KEY 72"])); l.settle(); same_now(l); n += 1
    return "%d sizes, %s" % (n, same_now(l))

def pressed(a):
    """the folder changes while the button is down: nothing is moved or opened"""
    a.do("Delete >NIL: RAM:P ALL", "MakeDir RAM:P"); l = L(a); a.do("Copy Work:L RAM:L ALL QUIET"); a.rx("GO RAM:L"); l.settle(); l.slow(); l.row(5); eq("chosen", l.sel(), [l.v[5]]); l.slow()
    a.do("@down %d %d" % (l.x, l.y0 + 8 * P), "@wait 2", "Echo >RAM:L/Dir0a x", "MakeDir RAM:L/Dir1a", "@wait %d" % (400 if REAL else 150)); a.do("@move %d %d" % (l.x + 60, l.y0 + 2 * P), "@move %d %d" % (l.x + 60, l.y0 + 1 * P), "@wait 5", "@up %d %d" % (l.x + 60, l.y0 + 1 * P)); l.settle(); time.sleep(2)
    d = a.do("List RAM:L/Dir0 RAM:L/Dir1 RAM:L/Dir1a RAM:L/Dir2 LFORMAT %N QUICK").split(); print("in the folders", d); eq("nothing moved", [x for x in d if x.startswith("File")], []); s = l.sel(); print("selected", s)
    for k in range(6):
        a.do("@down %d %d" % (l.x, l.y0 + (3 + k) * P), "@move %d %d" % (l.x, l.y0 + (6 + k) * P), "Echo >RAM:L/new%d x" % k, "@move %d %d" % (l.x, l.y0 + (9 + k) * P), "@wait 40", "@up %d %d" % (l.x, l.y0 + (9 + k) * P)); l.settle()
    a.do("@down %d %d" % (l.x, l.y0 + 8 * P), "@wait 2"); l.later("GO RAM:P"); a.do("@move %d %d" % (l.x + 60, l.y0 + 2 * P), "@up %d %d" % (l.x + 60, l.y0 + 2 * P)); l.settle(); eq("another folder", l.rx("COUNT"), "0")
    a.rx("GO RAM:L"); a.do("@down %d %d" % (l.x, l.y0 + 8 * P), "@wait 2"); l.later("CMD VIEWICONS"); a.do("@up %d %d" % (l.x + 60, l.y0 + 2 * P)); l.settle(); a.rx("CMD VIEWLIST"); l.settle(); return same_now(l)

def quick(a):
    """a double click and at once a click on another row: never opens the other one"""
    l = L(a); n = {}
    for k in range(10):
        a.rx("GO Work:L"); l.settle(); l.slow(); l.row(0); l.slow()
        a.do("@click %d %d DOUBLE" % (l.x, l.y0 + 2 * P), "@click %d %d" % (l.x, l.y0 + 4 * P)); time.sleep(1); l.settle()
        p = l.rx("PATH"); n[p] = n.get(p, 0) + 1
    print("quick", n); eq("the other drawer opened", n.get("Work:L/Dir4", 0), 0); return str(n)

def running(a):
    """a double click among the results while the search goes on"""
    l = L(a); n = []; shutil.rmtree(a.work + "/S", ignore_errors=True); v = 0
    for i in range(500): os.makedirs(a.work + "/S/d%03d" % i); os.makedirs(a.work + "/S/d%03d/hit%03d" % (i, i))
    for k in range(8):
        a.rx("GO Work:S"); l.settle(); a.rx("SEARCH hit#?"); c0 = "0"
        while int(c0) < 4: a.do("@wait 5"); c0 = l.rx("COUNT")
        a.do("@down %d %d" % (l.x, l.y0 + 2 * P), "@wait 2", "@up %d %d" % (l.x, l.y0 + 2 * P), "@wait 12", "@down %d %d" % (l.x, l.y0 + 2 * P), "@wait 2", "@up %d %d" % (l.x, l.y0 + 2 * P))
        c1 = l.rx("COUNT"); time.sleep(.6); l.settle(); p = l.rx("PATH"); n.append((c0, c1, p))
    print("running", n); live = [x for x in n if x[0] != x[1]]; eq("opened", [x for x in live if not x[2].startswith("Work:S/")], []); return "%d while it ran" % len(live)

def closing(a):
    """windows closed and opened while they are used"""
    l = L(a); r = random.Random(SEED); w = l.win()
    for k in range(8):
        a.rx("CMD NEWWINDOW"); l.settle(); a.do("@down %d %d" % (l.x, l.y0 + 4 * P), "@move %d %d" % (l.x, l.y0 + 7 * P)); l.later(r.choice(["CMD CLOSE", "CMD SPLITV", "CMD PREVIEW", "CMD NEWTAB", "CMD VIEWICONS", "CMD REFRESH"])); a.do("@move %d %d" % (l.x, l.y0 + 9 * P), "@up %d %d" % (l.x, l.y0 + 9 * P)); a.key(*[(0x7b, 0)] * 5); a.rx("CMD VIEWLIST", "CMD CLOSE" if k % 2 else "CMD UNSPLIT"); l.settle()
        while sum("- Zorro" in x["t"] for x in a.wins()) > 3: a.rx("CMD CLOSE"); l.settle()       # (on 2 MB of chip memory the 7th does not open, and a message waits)
    a.do("@break Zorro"); time.sleep(3); eq("all closed", [x["t"] for x in a.wins() if "- Zorro" in x["t"]], []); return "ok"

def memory(a):
    """hardly any memory left: it goes on, and all of it comes back"""
    l = L(a); r = []; m0 = int(a.do("@mem").split()[1])
    for kb in (3000, 1000, 400, 150, 60, 20):
        a.do("@eat %d" % kb); a.rx("KEY 113", "KEY 112", "CMD SELALL", "CMD REFRESH", "KEY 73", "CMD SPLITV", "CMD UNSPLIT", "CMD NEWWINDOW", "CMD CLOSE", "GO SYS:", "GO Work:L", t=60); r.append("%d->%s" % (kb, l.rx("COUNT"))); l.shot("mem%d" % kb); a.do("@eat 0"); l.settle()
        if kb < 400 and not any("- Zorro" in x["t"] for x in a.wins()): r[-1] += " (window closed)"; a.do("Run >NIL: <NIL: SYS:Utilities/Zorro Work:L", "Wait 8", t=30)      # no memory to build it again: it closes
        a.key("ESC"); a.rx("CMD UNSPLIT", "GO Work:L"); l.settle(); eq("alive again after %d" % kb, l.rx("COUNT"), "96")
    m1 = int(a.do("@mem").split()[1]); return "%s; %d KB less than before; %s" % (r, (m0 - m1) // 1024, same_now(l))

def leak(a):
    """the same again and again: the memory must not go down"""
    l = L(a, n=40); m = []
    for k in range(6):
        for c in ("CMD NEWWINDOW", "CMD SPLITV", "CMD VIEWICONS", "CMD VIEWLIST", "CMD PREVIEW", "CMD PREVIEW", "GO SYS:C", "CMD SORTSIZE", "CMD SORTNAME", "KEY 113", "FILTER a", 'FILTER ""', "CMD UNSPLIT", "CMD CLOSE", "GO SYS:Utilities", "GO Work:L"): a.rx(c)
        a.do("@wait 40"); m.append(int(a.do("@mem").split()[1]) // 1024)
    # (every command of the tests keeps 208 bytes itself, Echo as well: 13 KB here)
    if m[1] - m[-1] > 20: raise AssertionError("memory goes: %s KB" % m)
    return "KB free: %s" % m

def theme(a):
    """with an icon theme and with another screen font the rows are as high as they must be"""
    l = L(a); t = [x for x in l.rx("THEMES").split("\n") if x.strip()]; r = []
    for x in t[:3]: l.theme = x; a.rx("USETHEME " + x); l.settle(); a.key("DOWN", "DOWN", (0x7b, 0), (0x7b, 0)); l.settle(); r.append(x); same_now(l)
    l.shot("theme"); return str(r)

T = [(f.__name__, f) for f in (keys, mouse, sweep, titles, width, wheel, scroller, drag, places, refresh, alphabets, huge, rear, resize, pressed, quick, running, closing, memory, leak, theme, letters)] + [same(k) for k in range(5)]
def guard(f):
    def g(a):
        b = time.time()
        try:
            r = "ok %s (%d s)" % (f(a) or "", time.time() - b); a.do("@break Zorro"); time.sleep(.5); return r
        except AssertionError as e:
            try: a.shot(OUT + "/ls-wrong-%s.png" % f.__name__)
            except Exception: pass
            a.do("@break Zorro"); return "WRONG " + str(e)
        except Dead:
            try: a.shot(OUT + "/ls-dead-%s-%s.png" % (f.__name__, a.name))
            except Exception: pass
            raise
    return g
if __name__ == "__main__":
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 8; want = sys.argv[2:]; t = time.time()
    res = run([(k, guard(f)) for k, f in T if not want or any(k.startswith(x) for x in want)], lambda a: None, n=n)
    for k, r, h in sorted(res): print("##", k, r[:600], ("\n     HIT " + h[:1200]) if h else "")
    print("%d done in %d s, %d wrong" % (len(res), time.time() - t, sum(not r.startswith("ok") or bool(h) for _, r, h in res)))
