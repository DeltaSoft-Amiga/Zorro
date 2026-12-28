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
def pic2(a, n): a.shot(OUT + "/zorroclip-%s%s.png" % (n, os.environ.get("FARM_CAF", ""))); return "ok"
ALL = [plain, integer, caps, react, password, pwpaste, rint, ip, text, greekmap, onoff, shell, withzorro, alone, monkey, monkey2, monkey3]
def setup2(a):
    setup(a); shutil.copy(os.path.dirname(os.path.abspath(__file__)) + "/zfield", a.work + "/zfield"); shutil.copy(ZORRO + "/ZorroClip", a.work + "/ZorroClip")
if __name__ == "__main__":
    c = [f for f in ALL if not sys.argv[1:] or f.__name__ in sys.argv[1:]]; t = time.time()
    res = run([(f.__name__, guard(f)) for f in c], setup2, n=min(int(os.environ.get("N", 14)), len(c)), network_card="0")
    print("%d cases, %d s" % (len(res), time.time() - t))
    for x, r, h in sorted(res): print(x, "=>", r[:400], "\n     HITS " + h[:500] if h else "")
