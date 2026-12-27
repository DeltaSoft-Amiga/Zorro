"""parts.py - ZorroUpdate's signed catalogue and the parts: right ones, forged ones, half done ones
(parts.py DIR [test...]; DIR: the packages of a release and a "catalogue" of them, ZorroUpdate built with -DTEST_FILES, and
the test key's "sign CATALOGUE": see mk() for what is asked of it). Each test is an Amiga of its own."""
import hashlib, os, re, shutil, subprocess, sys, time
from farm import *
D = os.path.abspath(sys.argv[1]); TESTKEY = D + "/key.pem"
CAT = open(D + "/catalogue", "rb").read(); TEXT = CAT[:CAT.rindex(b"signature ")]
F31 = "22-NotoSansArmenian 23-NotoSansGeorgian 25-NotoSansDevanagari 29-NotoSansGujarati 30-NotoSansGurmukhi 32-NotoSansMalayalam 37-NotoSansEthiopic".split()
FONTS = os.path.expanduser("~/Amiga/third_party/extras/fonts")
def sign(text, key=TESTKEY):
    import tempfile
    with tempfile.TemporaryDirectory() as d:
        open(d + "/t", "wb").write(text); s = subprocess.run(["openssl", "pkeyutl", "-sign", "-rawin", "-inkey", key, "-in", d + "/t"], capture_output=True, check=True).stdout
    return text + b"signature " + s.hex().encode() + b"\n"
def net(a, cat=None, files=True):
    n = a.work + "/net"; os.makedirs(n, exist_ok=True); open(n + "/catalogue", "wb").write(cat or CAT)
    if files:
        for f in os.listdir(D):
            if f.endswith(".lha"): shutil.copy(D + "/" + f, n)
def zu(a, args, t=60):
    r = a.do("FailAt 99", "SYS:Utilities/ZorroUpdate " + args, 'Echo "RC=$RC"', t=t); return " | ".join(l.strip() for l in r.split("\n") if l.strip())[-900:]
def fonts(a):
    d = a.sys + "/Fonts/Unicode"; return sorted(f for f in os.listdir(d) if not f.endswith(".uaem")) if os.path.exists(d) else []
def left(a):
    r = []
    for top in ("/Utilities", "/Fonts/Unicode", "/C", "/Internet"):
        for p, _, fs in os.walk(a.sys + top): r += [f for f in fs if f.endswith(".new") or f in ("swap", "ZorroUpdate.lha")]
    return r
def same(a, sub=""):
    """Tachyon's drawer against the package"""
    x = D + "/x" + SET + "/Tachyon"; y = a.sys + "/Internet/Tachyon"; bad = []; n = 0
    for p, _, fs in os.walk(x.encode()):
        for f in fs:
            q = os.path.relpath(p + b"/" + f, x.encode()); n += 1
            try: q8 = q.decode("utf-8").encode()
            except UnicodeDecodeError: q8 = q.decode("latin-1").encode("utf-8")
            t = y.encode() + b"/" + q8
            if not os.path.exists(t) or open(t, "rb").read() != open(p + b"/" + f, "rb").read(): bad.append(q)
    return "%d files, wrong: %s" % (n, bad)
def prep(a):
    shutil.copy(D + "/ZorroUpdate", a.sys + "/Utilities/ZorroUpdate"); shutil.rmtree(a.sys + "/Fonts/Unicode", ignore_errors=True); shutil.rmtree(a.sys + "/Internet/Tachyon", ignore_errors=True)
    os.makedirs(a.sys + "/Internet", exist_ok=True)
    for f in ("/Prefs/Env-Archive/Zorro/Browser", "/Prefs/Env-Archive/Zorro/Update.prefs", "/C/zweb", "/Internet/Tachyon.info"):
        if os.path.exists(a.sys + f): os.remove(a.sys + f)
    if not os.path.exists(a.sys + "/Libs/muimaster.library"): open(a.sys + "/Libs/muimaster.library", "wb").write(b"x")
    a.do("Delete >NIL: ENV:Zorro/Browser"); net(a)
def fresh(a):
    prep(a); r = ["CHECK " + zu(a, "CHECK")]
    for p in ("fonts", "symbols", "asian"): r.append(p + ": " + zu(a, "PART " + p))
    r.append("%d fonts; wrong %s" % (len(fonts(a)), [f for f in fonts(a) if open(a.sys + "/Fonts/Unicode/" + f, "rb").read() != open(FONTS + "/" + f, "rb").read()]))
    r += ["CHECK " + zu(a, "CHECK"), "again: " + zu(a, "PART symbols"), "no such: " + zu(a, "PART nothing"), "left %s" % left(a), open(a.sys + "/Prefs/Env-Archive/Zorro/Update.prefs").read().replace("\n", " ")]
    return "\n   ".join(r)
def tach(a):
    prep(a); r = ["new: " + zu(a, "PART tachyon TO SYS:Internet"), same(a), "icon %s zweb %s" % (os.path.exists(a.sys + "/Internet/Tachyon.info"), os.path.exists(a.sys + "/C/zweb")), "Browser: " + a.do("Type ENVARC:Zorro/Browser", "Type ENV:Zorro/Browser").replace("\n", " ")]
    e = a.sys + "/Internet/Tachyon/Tachyon"; b = open(e, "rb").read(); v = re.search(rb"\$VER: Tachyon ([0-9.]+)-beta-zorro", b); old = b.replace(v[0], v[0].replace(v[1], b"0.14.2.1" + b"" * 0)[:len(v[0])])
    open(e, "wb").write(old); open(a.sys + "/Internet/Tachyon/Tachyon.prefs", "w").write("mine=1\n"); r.append("older: " + zu(a, "CHECK")[-330:]); r.append(zu(a, "PART tachyon")); r.append(same(a))
    r.append("old kept: %s, prefs: %s" % (open(a.sys + "/Internet/Tachyon/Tachyon.old", "rb").read() == old, open(a.sys + "/Internet/Tachyon/Tachyon.prefs").read().strip()))
    open(e, "wb").write(b.replace(b"-beta-zorro", b"-beta (1.1 ")); r.append("another's: " + zu(a, "CHECK")[-330:]); r.append("left %s" % left(a)); return "\n   ".join(r)
def names(a):
    """the fonts of 1.75: as they are on a disk with long names, and as an ordinary one cuts them"""
    prep(a); d = a.sys + "/Fonts/Unicode"; os.makedirs(d); r = []
    for f in os.listdir(FONTS):
        if f[0] in "123" and f[:2] not in ("38", "39") or f[:2] == "60": shutil.copy(FONTS + "/" + f, d + "/" + (f[:-4] + "-Regular.ttf" if f[:-4] in F31 else f))
    r.append("long: " + zu(a, "CHECK"))
    for f in F31: os.rename(d + "/" + f + "-Regular.ttf", d + "/" + (f + "-Regular.ttf")[:30])
    r.append("cut: " + zu(a, "CHECK")); r.append(zu(a, "PART fonts")); r.append("%d %s" % (len(fonts(a)), [f for f in fonts(a) if f[:-4] in F31 or "Regular." == f[-8:]])); r.append(zu(a, "CHECK")[:300]); return "\n   ".join(r)
def forged(a):
    prep(a); r = []
    def one(what, cat=None, args="PART symbols"):
        net(a, cat, False); r.append(what + ": " + zu(a, args) + " | fonts %d left %s" % (len(fonts(a)), left(a)))
    one("one letter changed", CAT.replace(b"name Emoji", b"name Emojj")); one("another key", sign(TEXT, D + "/other.pem")); one("no signature", TEXT); one("half", CAT[:len(CAT) // 2]); one("empty page", b"<html>404</html>\n"); one("one byte more", CAT + b"\n")
    s = int(re.search(rb"serial (\d+)", TEXT)[1]); up = lambda n: sign(re.sub(rb"serial \d+", b"serial %d" % n, TEXT)); one("newer list", up(s + 5), "CHECK"); one("older list", CAT)
    p = a.work + "/net/ZSymbols-1.lha"; b = open(p, "rb").read(); x = bytearray(b); x[300000] ^= 1; open(p, "wb").write(x); one("package changed", up(s + 6)); open(p, "wb").write(b[:200000]); one("package cut", up(s + 6))
    shutil.copy(D + "/Zorro-1.76-small.lha", p); sm = open(p, "rb").read(); h = re.sub(rb"(part symbols 1 )\d+ [0-9a-f]{64}", lambda m: m[1] + b"%d " % len(sm) + hashlib.sha256(sm).hexdigest().encode(), TEXT); one("signed, but another package", sign(re.sub(rb"serial \d+", b"serial %d" % (s + 7), h)))
    open(p, "wb").write(b); one("later program", sign(re.sub(rb"serial \d+", b"serial %d" % (s + 8), TEXT).replace(b"into fonts", b"into orbit"))); one("right again", up(s + 9)); return "\n   ".join(r)
def cut(a):
    """stopped in the middle of the change"""
    prep(a); zu(a, "PART tachyon TO SYS:Internet"); t = a.sys + "/Internet/Tachyon/"; b = open(t + "Tachyon", "rb").read(); r = []; os.makedirs(a.sys + "/Utilities/Zorro-old", exist_ok=True)
    j = a.sys + "/Utilities/Zorro-old/swap"; os.makedirs(a.sys + "/Fonts/Unicode")
    # the program is moved away but the new one not there yet; a font still waits
    open(t + "Tachyon.old", "wb").write(b"older"); os.remove(t + "Tachyon"); open(t + "z000.new", "wb").write(b); open(a.sys + "/Fonts/Unicode/z001.new", "wb").write(b"font")
    open(j, "w").write("@!SYS:Internet/Tachyon/Tachyon\n@FONTS:Unicode/61-x.ttf\nend\n"); r.append(zu(a, "CHECK")[:200]); r.append(same(a) + " old: %s fonts %s left %s" % (open(t + "Tachyon.old", "rb").read(), fonts(a), left(a)))
    open(t + "z000.new", "wb").write(b"half"); open(j, "w").write("@!SYS:Internet/Tachyon/Tachyon\n@FONTS:Unic"); r.append("list cut: " + zu(a, "CHECK")[:120]); r.append(same(a) + " left %s" % left(a)); return "\n   ".join(r)
def zorro(a):
    """Zorro itself by the catalogue, with Zorro running, and back"""
    prep(a); u = a.sys + "/Utilities/"; subprocess.run(["lha", "xqf", D + "/old.lha"], cwd=a.work, check=True); o = a.work + "/" + [f for f in os.listdir(a.work) if f.startswith("Zorro-1") and os.path.isdir(a.work + "/" + f)][0]
    for f in os.listdir(o):
        if f.startswith("Zorro") and not f.endswith(".info") and f != "ZorroUpdate": shutil.copy(o + "/" + f, u + f)
    v = lambda: a.do("Version SYS:Utilities/Zorro").strip(); a.do("Run >NIL: <NIL: SYS:Utilities/Zorro DESKTOP"); time.sleep(8); r = [v()]; r.append(zu(a, "CHECK")[:120]); r.append(zu(a, "UPDATE", 90)); r.append(v()); time.sleep(8); r.append(str([w["t"] for w in a.wins()])); r.append(a.rx("VERSION").strip()); r.append(zu(a, "RESTORE", 60)); r.append(v()); r.append("left %s" % left(a)); return "\n   ".join(r)
def gui(a):
    prep(a); r = []; a.do("Run >NIL: <NIL: SYS:Utilities/ZorroUpdate"); time.sleep(5)
    def but(k):
        w = next(w for w in a.wins() if w["t"] == "ZorroUpdate"); bw = (w["w"] - 16) / 5; a.click(int(w["x"] + 8 + bw * (k + .5)), w["y"] + w["h"] - 14)
    p = OUT + "/parts-%s-" % ("68" if REAL else "0"); a.shot(p + "1.png"); but(0); time.sleep(25 if REAL else 8); a.shot(p + "2.png"); w = next(w for w in a.wins() if w["t"] == "ZorroUpdate"); r.append(str(w)); f = os.environ.get("ROW")
    if f:
        x, y = map(int, f.split(",")); a.click(w["x"] + x, w["y"] + y); time.sleep(2); a.shot(p + "3.png"); but(1); time.sleep(3); a.shot(p + "4.png"); q = [z for z in a.wins() if z["t"] == "ZorroUpdate" and z["h"] < 200 and z != w]
        if q: a.click(q[0]["x"] + 40, q[0]["y"] + q[0]["h"] - 12); time.sleep(14); a.shot(p + "5.png")
        r.append(str(fonts(a))); r.append(str(left(a)))
    return "\n   ".join(r)
if __name__ == "__main__":
    shutil.rmtree(D + "/x" + SET, ignore_errors=True); os.makedirs(D + "/x" + SET); subprocess.run(["lha", "xqf", [D + "/" + f for f in os.listdir(D) if f.startswith("Tachyon-")][0]], cwd=D + "/x" + SET, check=True)
    T = [f for f in (fresh, tach, names, forged, cut, zorro, gui) if not sys.argv[2:] or f.__name__ in sys.argv[2:]]
    t = time.time(); res = run([(f.__name__, f) for f in T], lambda a: None, n=len(T)); print("%d done in %d s" % (len(res), time.time() - t))
    for n, r, h in sorted(res): print("##", n, "\n  ", r, "\n     HIT " + h[:900] if h else "")
