"""zorroclip.py [CASE...] - ZorroClip: Ctrl+C, X, V, A in the text fields of another program (zfield.c), of every kind; FARM_CAF=1 on
AmigaOS 3.9. Needs zclip and zfield next to it (mksym.sh); pictures in farm/out/zorroclip-*.png"""
from clip import *
import random
KIND = "string integer caps react password rint ip text".split()
def dump(a):
    for _ in range(5):                  # (on AmigaOS 3.9 an answer is lost now and then)
        r = a.do("Work:zfield D").rstrip("\n").split("|", 7)
        if len(r) == 8: break
        time.sleep(.3)
    return r
def val(a, kind): return dump(a)[KIND.index(kind)]
def act(a, kind):
    if kind == "text":                  # (made active by its program after another field it takes no keys, without ZorroClip too)
        w = next(w for w in a.wins() if w["t"].startswith("ReAction")); a.click(w["x"] + 150, w["y"] + 150); a.do("@wait 10")
    else: a.do("Work:zfield A %d" % (KIND.index(kind) + 1), "@wait 15")
def up(a, clip=True):
    a.do("Work:zfield Q"); a.do("Break >NIL: `Status COMMAND Work:ZorroClip` C", "Wait 1")
    for _ in range(25):                 # started while the old one still ends, it would only end that
        if "ZorroClip" not in a.do("Status"): break
        time.sleep(.2)
    if clip: a.do("Run >NIL: <NIL: Work:ZorroClip", "Wait 1"); need("it runs", "ZorroClip" in (a.do("Status") or a.do("Wait 1", "Status")), True)
    a.do("Run >NIL: <NIL: Work:zfield", "Wait 2"); put(a, "SENT")
def plain(a):
    """Intuition's: the whole line, there is no marking"""
    up(a); act(a, "string"); pic2(a, "fields"); k(a, C, CTRL); need("C", got(a), "first")
    put(a, "SENT"); k(a, X_, CTRL); need("X copies", got(a), "first"); need("X clears", val(a, "string"), "")
    put(a, "pasted\nsecond"); k(a, V, CTRL); need("V", val(a, "string"), "pasted"); a.key("LEFT", "LEFT"); put(a, "--"); k(a, V, CTRL); need("V at the cursor", val(a, "string"), "past--ed")
    a.do("@text x", "@wait 9"); need("typing goes on there", val(a, "string"), "past--xed")
    put(a, "y" * 400); k(a, V, CTRL); need("no more than go in", len(val(a, "string")), 20); put(a, "Q"); k(a, V, CTRL); need("full", len(val(a, "string")), 20)
    k(a, X_, CTRL); put(a, "ά" * 30); k(a, V, CTRL); v = val(a, "string"); need("whole letters", v.encode("latin-1").decode("utf-8"), "ά" * 10); a.key("RET"); return "ok"
def integer(a):
    up(a); act(a, "integer"); k(a, C, CTRL); need("C", got(a), "123"); k(a, X_, CTRL); put(a, "a4b5-6"); k(a, V, CTRL); a.key("RET"); need("only digits", val(a, "integer"), "456")
def caps(a):
    """a hook that looks at every letter: the text is typed"""
    up(a); act(a, "caps"); k(a, C, CTRL); need("C", got(a), "CAPS"); put(a, "a1b2cd"); k(a, V, CTRL); a.do("@wait 40"); need("V, through its hook", val(a, "caps"), "ABCDCAPS"); put(a, "z" * 300); k(a, V, CTRL); a.do("@wait 60"); need("not too long", len(val(a, "caps")) in (9, 10), True)
def react(a):
    up(a); act(a, "react"); field(a, "react", "react"); k(a, A_, CTRL); put(a, "w" * 500); k(a, V, CTRL); need("no more than go in", len(val(a, "react")), 19); k(a, V, 0x80); need("nor with Amiga", len(val(a, "react")), 19)
    a.do("@wait 5"); k(a, A_, CTRL); put(a, ""); k(a, V, CTRL); need("an empty clipboard changes nothing", len(val(a, "react")), 19); pic2(a, "react")
def password(a):
    up(a); act(a, "password")
    for q in (CTRL, 0x80):
        for c in (C, X_): put(a, "SENT"); k(a, A_, q); k(a, c, q); need("it stays in (%x %x)" % (c, q), got(a), "SENT")
    need("and whole", val(a, "password"), "hidden"); a.key("RET"); return pic2(a, "password")
def pwpaste(a): up(a); act(a, "password"); k(a, A_, CTRL); put(a, "New1"); k(a, V, CTRL); a.do("@wait 9"); need("V", val(a, "password"), "New1"); a.do("@text z", "@wait 9"); need("typed after it", val(a, "password"), "New1z")
def rint(a): up(a); act(a, "rint"); k(a, A_, CTRL); k(a, C, CTRL); need("C", got(a), "45"); put(a, "x7y8"); k(a, A_, CTRL); k(a, V, CTRL); a.key("RET"); a.do("@wait 9"); need("V, only digits", val(a, "rint"), "78")
def ip(a): up(a); act(a, "ip"); k(a, A_, CTRL); put(a, "http://192.168.1.77/x"); k(a, V, CTRL); a.do("@wait 9"); need("V", val(a, "ip"), "192.168.1.77")
def text(a):
    up(a); act(a, "text"); k(a, A_, CTRL); k(a, C, CTRL); time.sleep(1); need("C", got(a).rstrip("\n"), "one\ntwo"); put(a, "SENT"); k(a, A_, CTRL); k(a, X_, CTRL); time.sleep(1); need("X", got(a).rstrip("\n"), "one\ntwo"); need("X empties", val(a, "text").strip(), "")
    put(a, "p1\np2"); k(a, V, CTRL); time.sleep(1); need("V, all lines", val(a, "text").strip(), "p1\np2"); pic2(a, "text")
def greekmap(a):
    """a keymap without Latin letters"""
    up(a); a.do("SetKeyboard greek", "@wait 20")
    for n, w in (("string", "first"), ("react", "react")):
        put(a, "SENT"); act(a, n); k(a, A_, CTRL) if n != "string" else 0; k(a, C, CTRL); need(n + " C", got(a), w); k(a, X_, CTRL); need(n + " X", val(a, n), ""); put(a, "abc"); k(a, V, CTRL); need(n + " V", val(a, n), "abc")
    if os.environ.get("FARM_CAF"): return "(no text editor there)"
    act(a, "text"); k(a, A_, CTRL); put(a, "SENT"); k(a, C, CTRL); time.sleep(1); need("text C", got(a).rstrip("\n"), "one\ntwo"); k(a, X_, CTRL); time.sleep(1); need("text X", val(a, "text").strip(), ""); put(a, "q1\nq2"); k(a, V, CTRL); time.sleep(1); need("text V", val(a, "text").strip(), "q1\nq2")
def onoff(a):
    """started twice it ends, and everything is as before; many times"""
    up(a, False); act(a, "string"); k(a, C, CTRL); need("without it", got(a), "SENT"); m = []
    for i in range(6):
        a.do("Run >NIL: <NIL: Work:ZorroClip", "Wait 1"); act(a, "react"); k(a, A_, CTRL); put(a, "SENT"); k(a, C, CTRL); need("on", got(a), "react"); act(a, "string"); put(a, "SENT"); k(a, C, CTRL); need("on 2", got(a), "first")
        a.do("Work:ZorroClip" if i % 2 else "Break >NIL: `Status COMMAND Work:ZorroClip` C", "Wait 1"); need("gone", "ZorroClip" in a.do("Status"), False); put(a, "SENT"); act(a, "string"); k(a, C, CTRL); need("off", got(a), "SENT"); m.append(int(a.do("@wait 10", "@mem").split()[1]))       # (no Avail FLUSH: the fields of AmigaOS 3.2 freeze after it, without us too)
    return "memory %s" % m
def shell(a):
    """Ctrl+C stops a program in a Shell, as ever"""
    up(a); a.do("Run >NIL: <NIL: NewShell CON:300/300/500/200/Tst", "Wait 2"); a.do("@front Tst"); a.do("@text wait 60", "@key 44", "@wait 30"); need("it waits", ("wait" in a.do("Status").lower()), True); k(a, C, CTRL); a.do("@wait 20"); need("stopped", "wait" in a.do("Status").lower().replace("work:", ""), False)
def withzorro(a):
    """Zorro's own fields with both"""
    a.do("Run >NIL: <NIL: Work:ZorroClip", "Wait 1"); path(a); rename(a)
def alone(a): up(a, False); act(a, "react"); a.do("Run >NIL: <NIL: Work:ZorroClip", "Wait 1"); k(a, A_, CTRL); k(a, C, CTRL); need("a field older than it: C", got(a), "react"); put(a, "zz" * 99); k(a, V, CTRL); need("alive", len(dump(a)), 8)
def monkey(a, seed=1):
    """anything, in any field"""
    r = random.Random(seed); up(a); t = time.time(); n = 0; q = [0, 0, 1, CTRL, CTRL, CTRL, CTRL, 0x80, 0x80, 0x10]
    while time.time() - t < 40:
        l = ["Work:zfield A %d" % r.randrange(1, 9)]
        for _ in range(8): l += ["@key %x %x" % (r.choice([A_, C, X_, V, C, X_, V, 0x20, 0x33, 0x41, 0x46, 0x4e, 0x4f, 0x42, 0x01, 0x12, 0x44]), r.choice(q))]
        a.do(*l, t=30); n += 8
        if n % 32 == 0: put(a, "".join(r.choice("ab1 9.-\nάé") for _ in range(r.choice([0, 1, 5, 40, 3000]))))
    need("fields", len(dump(a)), 8); up(a); return "%d keys" % n
def monkey2(a): return monkey(a, 2)
def monkey3(a): return monkey(a, 3)
BOTH = 0x88             # Ctrl + right Amiga
def editor(a, which, text=""):
    """a program that draws its text itself, with a file"""
    a.do("Delete >NIL: RAM:typ.txt QUIET"); up(a)
    if which == "ed": a.do("Run >NIL: <NIL: C:Ed RAM:typ.txt", "Wait 3")
    else: a.do("Run >NIL: <NIL: SYS:Tools/MEmacs RAM:typ.txt", "Wait 3")
    if text: put(a, text); k(a, V, BOTH)
def saved(a, which):
    if which == "ed": a.key("ESC"); a.do("@text x", "@key 44", "Wait 2")
    else: a.do("@key 32 8", "@key 21 8", "Wait 2", "@key 32 8", "@key 33 8", "Wait 1")
    a.shot(OUT + "/saved-%s.png" % which)
    f = "u%d" % (time.time() * 1000); a.do("Copy >NIL: RAM:typ.txt Work:" + f); p = a.work + "/" + f
    return open(p, "rb").read().decode("latin-1") if os.path.exists(p) else None
def grown(a, wait=1.5):
    """until nothing more comes (the picture stays)"""
    old = None
    for _ in range(90):
        time.sleep(wait); b = a.shot().tobytes()
        if b == old: return
        old = b
LINES = "Dear Sir,\nHello (World)! 100% \"ok\" #1 @2 {a} [b] ~^`|\\\n\nQ: x/y=z*3; a_b-c+d <e> 'f' $5 & more?\nThe end"
def typed(a, which):
    editor(a, which, LINES); grown(a); a.shot(OUT + "/zorroclip-%s%s.png" % (which, os.environ.get("FARM_CAF", ""))); need("typed", (saved(a, which) or "").rstrip("\n"), LINES)
def typeed(a): typed(a, "ed")
def typeme(a): typed(a, "me")
def typelong(a, which="me"):
    """nothing is lost of a long text"""
    t = "\n".join("%03d The quick brown fox jumps over it" % i for i in range(150)); editor(a, which, t); t0 = time.time(); grown(a, 2); g = saved(a, which) or ""; need("long, %d of %d" % (len(g), len(t)), g.rstrip("\n") == t, True); return "%d letters, %d s" % (len(t), time.time() - t0)
def typelonged(a): return typelong(a, "ed")
def typeutf(a):
    """UTF-8 as the letters the keys have, dead keys too; what has no key is left out"""
    editor(a, "me", "caf\u00e9 \u201cna\u00efve\u201d \u4e2d\u2013 ma\u00f1ana\r\nzwei\r\n"); grown(a); need("typed", saved(a, "me").rstrip("\n"), 'caf\u00e9 "na\u00efve" - ma\u00f1ana\nzwei')
def typeraw(a): editor(a, "me"); put(a, b"\xe9t\xe9 \x01\x1b!", True); k(a, V, BOTH); grown(a); need("typed", saved(a, "me").rstrip("\n"), "\u00e9t\u00e9 !")
def typeesc(a):
    """Esc stops it, and the program does not see that Esc; then it works again"""
    t = "\n".join("%04d abcdefghijklmnopqrstuvwxyz" % i for i in range(900)); editor(a, "me", t); time.sleep(3); a.do("@key 45", "@wait 40"); put(a, "END"); k(a, V, BOTH); grown(a); g = saved(a, "me").rstrip("\n")
    need("it stopped, at %d of %d" % (len(g), len(t)), 50 < len(g) < len(t) - 500, True); need("then the next", g.endswith("END") and t.startswith(g[:-3]), True); return "%d of %d" % (len(g), len(t))
def typeaway(a):
    """another window is active: not one letter goes there"""
    t = "abcdefghi abcdefghi\n" * 1200; editor(a, "ed", t); time.sleep(3); act(a, "string"); time.sleep(2); need("nothing in the other window", val(a, "string"), "first"); w = next(w for w in a.wins() if w["t"].startswith("ed ")); a.click(w["x"] + 200, w["y"] + 4); a.do("@wait 20"); g = saved(a, "ed"); need("some of it here", 20 < len(g) < len(t), True); return "%d" % len(g)
def typefield(a):
    """a field for one line gets one line, and nothing presses the program's buttons"""
    up(a); act(a, "string"); k(a, X_, CTRL); put(a, "one\ntwo\n"); k(a, V, BOTH); time.sleep(1); need("string", val(a, "string"), "one"); a.do("@text x", "@wait 9"); need("it is still active", val(a, "string"), "onex"); a.key("RET")
    act(a, "react"); k(a, A_, CTRL); k(a, X_, CTRL); put(a, "uno\ndue"); k(a, V, BOTH); time.sleep(1); need("react", val(a, "react"), "uno"); a.key("RET")       # (its program cannot make another field active while this one is)
    act(a, "password"); k(a, A_, CTRL); k(a, X_, CTRL); put(a, "Key9"); k(a, V, BOTH); time.sleep(1); need("password", val(a, "password"), "Key9")
def typeshell(a, how="clip", n=6):
    """lines for a Shell, one after another while it works; how "hand": typed quickly without ZorroClip"""
    up(a, "clip" in how); bad = []
    for i in range(n):
        a.do("Delete >NIL: RAM:tt QUIET", "Run >NIL: <NIL: NewShell CON:300/300/500/200/Tst%d" % i, "Wait 2", "@front Tst%d" % i, "@wait 20")
        if how == "clip": put(a, "Echo >RAM:tt one\nEcho >>RAM:tt two\n"); k(a, V, BOTH)
        else: a.do("@text Echo >RAM:tt one", "@key 44", "@text Echo >>RAM:tt two", "@key 44")
        time.sleep(3); g = a.do("Type RAM:tt").split()
        if g != ["one", "two"]: bad.append((i, g)); a.shot(OUT + "/shell-%s%d.png" % (how, i))
        a.do("@text EndCLI", "@key 44", "Wait 1")
    need("both commands, every time", bad, [])
def shellhand(a): typeshell(a, "hand")
def typeshell2(a): typeshell(a)
def shellhand2(a): typeshell(a, "hand")
RA = 0x80               # the right Amiga key alone
def amiga(a):
    """right Amiga+C, X, V in Intuition's fields, and with a menu that has these keys: that gets them"""
    up(a); act(a, "string"); k(a, C, RA); need("C", got(a), "first"); put(a, "SENT"); k(a, X_, RA); need("X copies", got(a), "first"); need("X clears", val(a, "string"), ""); put(a, "new\ntwo"); k(a, V, RA); need("V", val(a, "string"), "new")
    a.key("RET"); act(a, "caps"); put(a, "ab"); k(a, V, RA); a.do("@wait 30"); need("V through a hook", val(a, "caps"), "ABCAPS"); a.key("RET")
    r = []                              # (the test Amiga has StringSnip, which takes these keys in fields too: so compare)
    for clip in (True, False):
        up(a, clip); a.do("Work:zfield M"); act(a, "string"); l = []
        for c in (C, X_, V): k(a, c, RA); l.append((a.do("Work:zfield N").split(), got(a), val(a, "string")))
        r.append(l)
    need("with the menu as without ZorroClip", r[0], r[1])
    up(a); a.do("Work:zfield M"); act(a, "string"); k(a, C, CTRL); need("Ctrl is ours still", got(a), "first")
def amiganone(a):
    """no field active: a window with V in its menu, and the Workbench, get nothing typed"""
    up(a); put(a, "abc"); a.do("Work:zfield M"); w = next(w for w in a.wins() if w["t"].startswith("GadTools")); a.click(w["x"] + 200, w["y"] + 4); k(a, V, RA); need("the menu's", a.do("Work:zfield N").split(), ["0", "0", "1"])
    a.click(1000, 600); k(a, V, RA); a.do("@wait 20"); need("alive", len(dump(a)), 8); need("nothing went into a field", val(a, "string"), "first")
def amigatype(a, which="me"):
    """into programs that draw their text themselves (Ed: by CON: itself)"""
    editor(a, which); put(a, LINES); k(a, V, RA); grown(a); need("typed", (saved(a, which) or "").rstrip("\n"), LINES)
def amigaed(a): amigatype(a, "ed")
def amigashell(a):
    """a Shell pastes itself, once"""
    up(a); a.do("Run >NIL: <NIL: NewShell CON:300/300/500/200/Tst", "Wait 2", "@front Tst", "@wait 20"); put(a, "Echo >>RAM:tt one\n"); k(a, V, RA); time.sleep(3); need("once", a.do("Type RAM:tt").split(), ["one"])
def amigamui(a):
    """a window of MUI is left alone (only where MUI is: FARM_CAF=1)"""
    up(a); a.do("Run >NIL: <NIL: MUI:MUI", "Wait 9"); w = next(w for w in a.wins() if w["t"].startswith("MUI")); a.click(w["x"] + 200, w["y"] + 6); a.do("@wait 20"); b = a.shot().crop((w["x"], w["y"], w["x"] + w["w"], w["y"] + w["h"])).tobytes(); put(a, "\t\t\t"); k(a, V, RA); a.do("@wait 40"); need("nothing changed", a.shot().crop((w["x"], w["y"], w["x"] + w["w"], w["y"] + w["h"])).tobytes() == b, True); k(a, V, BOTH); a.do("@wait 60"); need("but Ctrl+Amiga+V types there", a.shot().crop((w["x"], w["y"], w["x"] + w["w"], w["y"] + w["h"])).tobytes() != b, True)
AMIGA = [amiga, amiganone, amigatype, amigaed, amigashell] + ([amigamui] if os.environ.get("FARM_CAF") else [])
def typeoff(a):
    """disabled or empty: nothing happens, and it can end in the middle"""
    editor(a, "me"); a.do("Work:zclip CLEAR"); k(a, V, BOTH); put(a, "abc\n" * 4000); k(a, V, BOTH); time.sleep(2); a.do("Work:ZorroClip QUIT", "Wait 2"); need("ended", "ZorroClip" in a.do("Status"), False); grown(a); g = saved(a, "me"); need("a part", 3 < len(g) < 15000, True); return "%d" % len(g)
def typegreek(a):
    up(a); a.do("SetKeyboard greek", "@wait 20"); act(a, "string"); k(a, X_, CTRL); put(a, "\u03b1\u03b2\u03b3 \u03ac"); k(a, V, BOTH); time.sleep(1); need("ISO-8859-7", val(a, "string").encode("latin-1").decode("iso8859-7"), "\u03b1\u03b2\u03b3 \u03ac")
TYPE = [typeed, typeme, typelong, typelonged, typeutf, typeraw, typeesc, typeaway, typefield, typeshell, typeshell2, shellhand, shellhand2, typeoff, typegreek]
def pic2(a, n): a.shot(OUT + "/zorroclip-%s%s.png" % (n, os.environ.get("FARM_CAF", ""))); return "ok"
ALL = [plain, integer, caps, react, password, pwpaste, rint, ip, text, greekmap, onoff, shell, withzorro, alone, monkey, monkey2, monkey3] + TYPE + AMIGA
def setup2(a):
    setup(a); shutil.copy(os.path.dirname(os.path.abspath(__file__)) + "/zfield", a.work + "/zfield"); shutil.copy(os.environ.get("ZCLIP") or ZORRO + "/ZorroClip", a.work + "/ZorroClip")
if __name__ == "__main__":
    c = [f for f in ALL if not sys.argv[1:] or f.__name__ in sys.argv[1:]]; t = time.time()
    res = run([(f.__name__, guard(f)) for f in c], setup2, n=min(int(os.environ.get("N", 14)), len(c)), network_card="0")
    print("%d cases, %d s" % (len(res), time.time() - t))
    for x, r, h in sorted(res): print(x, "=>", r[:400], "\n     HITS " + h[:500] if h else "")
