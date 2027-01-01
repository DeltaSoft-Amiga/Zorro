"""makers.py - ZorroUpdate and the programs of others (AmiPart, iGame), from "their repositories": right ones, newer ones, broken ones
(makers.py DIR [test...]; DIR: as mk() below makes it, with the two packages and GitHub's answers of tests/data). An Amiga for each test."""
import hashlib, json, os, re, shutil, struct, subprocess, sys, time
from farm import *
D = os.path.abspath(sys.argv[1]); KEY = D + "/key.pem"; EX = os.path.expanduser("~/Amiga/third_party/extras/")
AP, IG = "AmiPart-1.0-20261207.lha", "iGame-v3.0.0-20261217.lha"
TAB = []
for i in range(256):
    c = i
    for _ in range(8): c = c >> 1 ^ (0xA001 if c & 1 else 0)
    TAB.append(c)
def crc(b):
    c = 0
    for x in b: c = TAB[(c ^ x) & 255] ^ c >> 8
    return c
def lha(files):
    """an archive of (name, contents), stored, with level 0 headers; the names as they are, whatever is in them"""
    r = b""
    for n, b in files:
        n = n.encode("latin-1"); h = b"-lh0-" + struct.pack("<LLLBB", len(b), len(b), 0x5C210000, 0x20, 0) + bytes([len(n)]) + n + struct.pack("<H", crc(b)); r += bytes([len(h), sum(h) & 255]) + h + b
    return r + b"\0"
def unpack(f):
    d = D + "/u-" + os.path.basename(f) + SET; shutil.rmtree(d, ignore_errors=True); os.makedirs(d); subprocess.run(["lha", "xqf", f], cwd=d, check=True); r = {}
    for p, _, fs in os.walk(d):
        for x in fs: r[os.path.relpath(p + "/" + x, d)] = open(p + "/" + x, "rb").read()
    return r
def sign(t):
    p = D + "/t" + SET + str(time.time()); open(p, "wb").write(t); s = subprocess.run(["openssl", "pkeyutl", "-sign", "-rawin", "-inkey", KEY, "-in", p], capture_output=True, check=True).stdout; os.remove(p); return t + b"signature " + s.hex().encode() + b"\n"
PARTS = open(ZORRO + "/update/parts.txt").read()
def cat(serial=5):
    r = ["ZorroCatalogue 1", "serial %d" % serial, "date 2027-01-01", "program 1.84 100 " + "a" * 64 + " https://github.com/x/Zorro-1.84-small.lha"]; on = False
    for l in PARTS.split("\n"):
        w = l.split()
        if w and w[0] == "part":
            on = w[1] in ("amipart", "igame", "texteditor", "nlist")
            if on: b = open(os.path.expanduser(w[3]), "rb").read(); l = "part %s %s %d %s %s" % (w[1], w[2], len(b), hashlib.sha256(b).hexdigest(), w[4])
        if on and w and w[0][0] != "#": r.append(l)
    return sign(("\n".join(r) + "\nend\n").encode())
def answer(a, prog, pack=None, name=None, tag=None, **more):
    """what GitHub says of prog: the real one, or a release with the package pack"""
    j = json.load(open(ZORRO + "/tests/data/latest-%s.json" % prog.lower())); n = a.work + "/net/"
    if pack is not None:
        x = next(x for x in j["assets"] if re.fullmatch(r"AmiPart-[0-9.]+-\d+\.lha|iGame-v.*\.lha", x["name"])); old = x["name"]; ot = j["tag_name"]
        x.update(name=name, size=len(pack), digest="sha256:" + hashlib.sha256(pack).hexdigest(), browser_download_url=x["browser_download_url"].replace(old, name).replace("/" + ot + "/", "/" + tag + "/")); j["tag_name"] = tag; x.update({k: v for k, v in more.items() if k in x}); j.update({k: v for k, v in more.items() if k in ("prerelease", "draft")}); open(n + name, "wb").write(pack)
    open(n + prog + ".json", "w").write(json.dumps(j, separators=(",", ":")))
def zu(a, args, t=90, prog="ZorroUpdate"):
    r = a.do("FailAt 99", "SYS:Utilities/%s %s" % (prog, args), 'Echo "RC=$RC"', t=t); return " | ".join(l.strip() for l in r.split("\n") if l.strip() and "Connecting" not in l)[-500:]
def prep(a, mui=True, mcpu=""):
    u = a.sys + "/Utilities/"; shutil.copy(D + "/ZorroUpdate", u); n = a.work + "/net"; shutil.rmtree(n, ignore_errors=True); os.makedirs(n); open(n + "/catalogue", "wb").write(cat())
    for f in (AP, IG, "MCC_TextEditor-15.56.lha", "MCC_NList-0.128.lha"): shutil.copy(EX + f, n)
    shutil.rmtree(a.sys + "/Libs/mui", ignore_errors=True); a.do("SetEnv TestCPU 40" if not mcpu else "SetEnv TestCPU " + mcpu)
    answer(a, "AmiPart"); answer(a, "iGame"); e = a.sys + "/Prefs/Env-Archive/Zorro"
    for f in ("Update.prefs", "Path-iGame", "Path-AmiPart"):
        if os.path.exists(e + "/" + f): os.remove(e + "/" + f)
    m = a.sys + "/Libs/muimaster.library"
    if mui and not os.path.exists(m): open(m, "wb").write(b"x")
    if not mui and os.path.exists(m): os.remove(m)
def tree(a, d):
    r = {}
    for p, _, fs in os.walk(a.sys + "/" + d):
        for f in fs:
            if not f.endswith(".uaem"): r[os.path.relpath(p + "/" + f, a.sys + "/" + d)] = open(p + "/" + f, "rb").read()
    return r
LANG = {"french": "fran\u00e7ais", "german": "deutsch", "turkish": "t\u00fcrk\u00e7e"}
def expect(pack, prog, cpu=""):
    """what has to be in the drawer"""
    r = {}
    for n, b in unpack(pack).items():
        if n == prog + "-v3.0.0.info": continue
        n = re.sub(r"^" + prog + r"(-[^/]*)?/", "", n); m = re.fullmatch(prog + r"(\.(\d+|MOS|OS4))?", n)
        if m:
            if (m[2] or "") == cpu: r[prog] = b
            continue
        if n.startswith("Install-"): continue
        for k, v in LANG.items(): n = n.replace("catalogs/%s/" % k, "catalogs/%s/" % v)
        r[n] = b
    return r
def same(a, d, want):
    have = tree(a, d); return "%d files, missing %s, other %s, more %s" % (len(have), sorted(set(want) - set(have)), sorted(k for k in want if k in have and have[k] != want[k]), sorted(set(have) - set(want)))
def left(a):
    return [os.path.relpath(p + "/" + f, a.sys) for p, _, fs in os.walk(a.sys) for f in fs if (f.endswith(".new") and re.match(r"z\d", f)) or f in ("swap", "ZorroUpdate.lha")]
def var(a, n): return a.do("Type ENVARC:Zorro/Path-" + n).strip() + " " + a.do("Type ENV:Zorro/Path-" + n).strip()
CPU = {"68020": "", "68030": "030", "68040": "040", "68060": "060"}
def fresh(a, cpu="68040"):
    prep(a, mcpu=cpu[3:]); r = ["CHECK " + zu(a, "CHECK"), "amipart " + zu(a, "PART amipart"), same(a, "Tools/AmiPart", expect(EX + AP, "AmiPart")), var(a, "AmiPart")]
    r += ["igame " + zu(a, "PART igame TO SYS:Games"), same(a, "Games/iGame", expect(EX + IG, "iGame", CPU[cpu])), var(a, "iGame"), "drawer's icon %s" % os.path.exists(a.sys + "/Games/iGame.info"), "CHECK " + zu(a, "CHECK"), "again " + zu(a, "PART igame"), "classes %s" % sorted((f, len(b)) for f, b in tree(a, "Libs/mui").items()), "left %s" % left(a)]; return "\n   ".join(r)
def newer(a):
    """their repository has a newer one than our list; what the user has changed stays"""
    prep(a); zu(a, "PART amipart TO SYS:"); zu(a, "PART igame"); g = a.sys + "/Tools/iGame/"; r = []
    mine = {"genres": b"my genres", "iGame.info": b"my icon", "igame.iff": b"my picture", "gameslist.csv": b"my games", "igame.prefs": b"my prefs", "repos.prefs": b"DH1:Games"}
    for k, v in mine.items(): open(g + k, "wb").write(v)
    u = unpack(EX + IG); new = {n.replace("iGame-v3.0.0", "iGame-v3.1"): re.sub(rb"(\$VER: iGame )3\.0\.0", rb"\g<1>3.1.0", b) for n, b in u.items()}; new["iGame-v3.1/new/file"] = b"new"
    answer(a, "iGame", lha(new.items()), "iGame-v3.1.0-20270201.lha", "v3.1.0")
    u = unpack(EX + AP); na = {n: b.replace(b"$VER: AmiPart 1.0 ", b"$VER: AmiPart 1.1 ") for n, b in u.items()}; answer(a, "AmiPart", lha(na.items()), "AmiPart-1.1-20270201.lha", "v1.1")
    r += ["CHECK " + zu(a, "CHECK"), "igame " + zu(a, "PART igame"), "amipart " + zu(a, "PART amipart")]
    h = tree(a, "Tools/iGame"); r.append("mine kept: %s, program %s, old one %s, new file %s" % (all(h[k] == v for k, v in mine.items()), b"iGame 3.1.0" in h["iGame"], b"iGame 3.0.0" in h["iGame.old"], h.get("new/file")))
    h = tree(a, "AmiPart"); r.append("AmiPart %s, old %s, nothing in Tools: %s" % (b"AmiPart 1.1 " in h["AmiPart"], b"AmiPart 1.0 " in h["AmiPart.old"], not os.path.exists(a.sys + "/Tools/AmiPart"))); r.append("CHECK " + zu(a, "CHECK")); r.append("left %s" % left(a)); return "\n   ".join(r)
def broken(a):
    """answers and packages that are not right: nothing may change, and the one of our list goes on"""
    prep(a); r = []; zu(a, "PART igame"); base = tree(a, "Tools/iGame"); n = a.work + "/net/"; good = lha([("iGame-v4/iGame", base["iGame"].replace(b"iGame 3.0.0", b"iGame 4.0.0")), ("iGame-v4/x", b"y")]); nm, tag = "iGame-v4.0.0-1.lha", "v4.0.0"
    def one(what, pack=good, **m):
        answer(a, "iGame", pack, nm, tag, **m); z = zu(a, "PART igame"); t = tree(a, "Tools/iGame"); r.append("%s: %s%s%s" % (what, z[-170:], "" if t == base else "  CHANGED %s" % sorted(k for k in set(t) | set(base) if t.get(k) != base.get(k)), " LEFT %s" % left(a) if left(a) else ""))
    one("test version", prerelease=True); one("draft", draft=True); one("no digest", digest=None); one("another sum", digest="sha256:" + "0" * 64); one("size too big", size=len(good) + 5); one("size too small", size=len(good) - 5); one("another place", browser_download_url="https://evil.example/" + nm)
    for w, b in (("no answer", None), ("empty", b""), ("a page", b"<html>rate limit</html>"), ("half", None), ("rate limit", b'{"message":"API rate limit exceeded"}')):
        answer(a, "iGame", good, nm, tag); f = n + "iGame.json"
        if w == "half": x = open(f, "rb").read(); b = x[:len(x) // 2]
        os.remove(f) if b is None else open(f, "wb").write(b); z = zu(a, "PART igame"); r.append("%s: %s%s" % (w, z[-170:], "" if tree(a, "Tools/iGame") == base else " CHANGED"))
    p = base["iGame"]; one("not an archive", b"x" * 5000); one("no program in it", lha([("iGame-v4/readme", b"r")])); one("cut", good[:len(good) // 2]); one("one letter changed", good[:3000] + bytes([good[3000] ^ 1]) + good[3001:])
    one("goes up", lha([("iGame-v4/iGame", p), ("iGame-v4/../../C/Dir", b"evil"), ("../evil", b"evil"), ("iGame-v4/SYS:evil", b"evil"), ("SYS:evil", b"evil"), ("/evil", b"evil"), ("iGame-v4//evil", b"evil"), ("iGame-v4/catalogs/french/../../../evil", b"evil"), ("iGame-v4/a\1b", b"evil")]))
    r.append("evil ones: %s" % [os.path.relpath(x + "/" + f, a.sys) for x, _, fs in os.walk(a.sys) for f in fs if f.startswith("evil") or (f == "Dir" and os.path.getsize(x + "/" + f) < 10)]); return "\n   ".join(r)
def places(a):
    """where it is: the variable, the usual drawers, a path that is gone, a volume that is not there, a drawer with spaces"""
    prep(a); r = [zu(a, 'PART igame TO "RAM:My Games"'), a.do("List RAM:#? ALL NOHEAD FILES").count("catalog") and "in RAM", var(a, "iGame"), zu(a, "CHECK")]
    e = a.sys + "/Prefs/Env-Archive/Zorro/Path-iGame"; a.do('SetEnv Zorro/Path-iGame "Gone:iGame/iGame"'); r.append("volume gone: " + zu(a, "CHECK")[-140:]); r.append(zu(a, "PART igame TO SYS:Tools/iGame")); r.append("drawer named itself: %s %s" % (os.path.exists(a.sys + "/Tools/iGame/iGame"), os.path.exists(a.sys + "/Tools/iGame/iGame/iGame")))
    a.do("Delete >NIL: ENV:Zorro/Path-iGame ENVARC:Zorro/Path-iGame"); r.append("without the variable: " + zu(a, "CHECK")[-140:]); r.append("windows %s" % [w["t"] for w in a.wins()]); return "\n   ".join(str(x) for x in r)
def classes(a):
    """the classes of MUI: an old one is changed, a newer one stays, and MUI: is their place when there is one"""
    prep(a); m = a.sys + "/Libs/mui/"; os.makedirs(m); x = unpack(EX + "MCC_TextEditor-15.56.lha")["MCC_TextEditor/Libs/MUI/AmigaOS3/TextEditor.mcc"]; new = x.replace(b"TextEditor.mcc 15.56 ", b"TextEditor.mcc 15.58 "); r = []
    open(m + "TextEditor.mcc", "wb").write(new); r.append(zu(a, "PART igame")[-300:]); r.append("newer stays %s, %s" % (open(m + "TextEditor.mcc", "rb").read() == new, sorted(os.listdir(m))))
    open(m + "TextEditor.mcc", "wb").write(x.replace(b"TextEditor.mcc 15.56 ", b"TextEditor.mcc 15.40 ")); r.append(zu(a, "CHECK")[-330:]); r.append(zu(a, "PART texteditor")[-160:]); r.append("the right one %s" % (open(m + "TextEditor.mcc", "rb").read() == x))
    a.do("Delete >NIL: LIBS:mui SYS:Tools/iGame ALL QUIET"); os.makedirs(a.sys + "/MUI/Libs/mui"); a.do("Assign MUI: SYS:MUI"); r.append(zu(a, "PART igame")[-120:]); r.append("in MUI: %s, in LIBS: %s" % (len(tree(a, "MUI/Libs/mui")), os.path.exists(m))); r.append(zu(a, "CHECK")[-330:])
    a.do("Delete >NIL: MUI:Libs/mui SYS:Tools/iGame ALL QUIET"); p = a.work + "/net/MCC_NList-0.128.lha"; b = open(p, "rb").read(); open(p, "wb").write(b[:900] + b"x" + b[901:]); r.append("class changed: " + zu(a, "PART igame")[-170:]); r.append("iGame there %s, left %s" % (os.path.exists(a.sys + "/Tools/iGame"), left(a))); return "\n   ".join(r)
def nomui(a):
    prep(a, False); return "\n   ".join([zu(a, "CHECK"), zu(a, "PART igame"), zu(a, "PART amipart"), "iGame there: %s" % os.path.exists(a.sys + "/Tools/iGame")])
def old(a):
    """ZorroUpdate 1.1, of Zorro 1.77 to 1.84, with this list"""
    prep(a); shutil.copy(D + "/ZorroUpdate-1.1", a.sys + "/Utilities/"); z = lambda x: zu(a, x, prog="ZorroUpdate-1.1"); return "\n   ".join([z("CHECK"), z("PART amipart"), z("PART igame"), "made: %s" % [d for d in ("Tools/iGame", "Tools/AmiPart", "AmiPart", "iGame") if os.path.exists(a.sys + "/" + d)]])
def again(a):
    """Check Now twice in one window: a new list with the programs in another order, and a newer release"""
    global PARTS
    prep(a); r = []; zu(a, "PART igame"); a.do("Run >NIL: <NIL: SYS:Utilities/ZorroUpdate"); time.sleep(5); w = next(w for w in a.wins() if w["t"] == "ZorroUpdate"); now = lambda: (a.click(w["x"] + 60, w["y"] + w["h"] - 14), time.sleep(8)); now(); a.shot(OUT + "/makers-again1.png")
    b = PARTS.split("\npart "); i = next(k for k, x in enumerate(b) if x.startswith("amipart")); j = next(k for k, x in enumerate(b) if x.startswith("igame")); b[i], b[j] = b[j], b[i]; PARTS = "\npart ".join(b); open(a.work + "/net/catalogue", "wb").write(cat(9))
    u = unpack(EX + IG); new = {n: re.sub(rb"(\$VER: iGame )3\.0\.0", rb"\g<1>3.1.0", x) for n, x in u.items()}; answer(a, "iGame", lha(new.items()), "iGame-v3.1.0-20270201.lha", "v3.1.0"); now(); a.shot(OUT + "/makers-again2.png")
    a.click(w["x"] + 180, w["y"] + w["h"] - 14); time.sleep(3); q = [x for x in a.wins() if x["t"] == "ZorroUpdate" and x["h"] < 200]; r.append("asks %s" % q)
    if q: a.click(q[0]["x"] + 40, q[0]["y"] + q[0]["h"] - 12)
    time.sleep(12); a.shot(OUT + "/makers-again3.png"); r.append("iGame 3.1: %s, AmiPart: %s" % (b"iGame 3.1.0" in tree(a, "Tools/iGame")["iGame"], os.path.exists(a.sys + "/Tools/AmiPart"))); return "\n   ".join(r)
def gui(a):
    prep(a); r = []; p = OUT + "/makers-"; a.do("Run >NIL: <NIL: SYS:Utilities/ZorroUpdate"); time.sleep(5); top = lambda: next(w for w in a.wins() if w["t"] == "ZorroUpdate")
    def but(k): w = top(); bw = (w["w"] - 16) / 5; a.click(int(w["x"] + 8 + bw * (k + .5)), w["y"] + w["h"] - 14)
    but(0); time.sleep(8); a.shot(p + "1.png"); w = top(); r.append(str(w))
    for k, y in enumerate(os.environ.get("ROWS", "").split(",")):
        if y: a.click(w["x"] + 20, w["y"] + int(y)); time.sleep(1.5); a.shot(p + "2%d.png" % k)
    if os.environ.get("ROWS"):
        but(1); time.sleep(3); a.shot(p + "3.png")
        for k in range(8):
            z = a.wins(); q = [x for x in z if "go?" in x["t"]] or [x for x in z if x["t"] == "ZorroUpdate" and x["h"] < 200 and x["h"] != w["h"]]; r.append(str([x["t"] for x in z]))
            if q: a.click(q[0]["x"] + 40, q[0]["y"] + q[0]["h"] - (19 if "go?" in q[0]["t"] else 12))
            time.sleep(3); a.shot(p + "4%d.png" % k)
    r.append("iGame %s AmiPart %s" % (len(tree(a, "Tools/iGame")), len(tree(a, "Tools/AmiPart")))); return "\n   ".join(r)
T0 = time.time()
def live(a):
    """the real GitHub: our list has old versions (and a sum of nothing), so what comes is what their repositories say"""
    prep(a); n = a.work + "/net/"; t = cat().split(b"signature ")[0]; r = []; [os.remove(n + f) for f in os.listdir(n) if f != "catalogue"]
    o = re.sub(rb"(part amipart )1\.0 (\d+) [0-9a-f]{64}", rb"\g<1>0.9 \2 " + b"0" * 64, t); o = re.sub(rb"(part igame )3\.0\.0 (\d+) [0-9a-f]{64}", rb"\g<1>2.9 \2 " + b"0" * 64, o); open(n + "catalogue", "wb").write(sign(o))
    r += [zu(a, "PART amipart", 200)[-250:], same(a, "Tools/AmiPart", expect(EX + AP, "AmiPart")), zu(a, "PART igame", 1300 if REAL else 300)[-420:] + " %d s" % (time.time() - T0), same(a, "Tools/iGame", expect(EX + IG, "iGame", "040")), str(len(tree(a, "Libs/mui")))]
    open(n + "catalogue", "wb").write(sign(t.replace(b"ChuckyGang/AmiPart AmiPart-", b"ChuckyGang/AmiPartNo AmiPart-").replace(b"serial 5", b"serial 6"))); a.do("Delete >NIL: SYS:Tools/AmiPart ALL QUIET"); r += ["no such repository, the signed one comes: " + zu(a, "PART amipart", 200)[-250:], same(a, "Tools/AmiPart", expect(EX + AP, "AmiPart")), "left %s" % left(a)]
    return "\n   ".join(r)
def mk():
    """DIR: a key for the test, and ZorroUpdate with it: this one, and the one of a tree in OLD=.."""
    os.makedirs(D, exist_ok=True)
    if not os.path.exists(KEY): subprocess.run(["openssl", "genpkey", "-algorithm", "ed25519", "-out", KEY], check=True)
    pub = subprocess.run(["openssl", "pkey", "-in", KEY, "-pubout", "-outform", "DER"], capture_output=True, check=True).stdout[-32:]; k = ", ".join("0x%02x" % x for x in pub)
    for src, out in ((ZORRO, "ZorroUpdate"), (os.environ.get("OLD"), "ZorroUpdate-1.1")):
        if not src: continue
        t = D + "/tree-" + out; shutil.rmtree(t, ignore_errors=True); shutil.copytree(os.path.expanduser(src), t, ignore=shutil.ignore_patterns("build", "release", ".git")); open(t + "/src/update/keys.h", "w").write("static const unsigned char cat_keys[2][32] = { { %s }, { %s } };\n" % (k, k)); m = t + "/Makefile"; s = open(m).read(); open(m, "w").write(s.replace("$(SSLFLAGS) -o $@ $(filter %.c,$^)", "$(SSLFLAGS) -DTEST_FILES -o $@ $(filter %.c,$^)"))
        for f in ("ZorroUpdate",):
            if os.path.exists(t + "/" + f): os.remove(t + "/" + f)
        subprocess.run(["make", "-C", t, "ZorroUpdate"], check=True, stdout=subprocess.DEVNULL); shutil.copy(t + "/ZorroUpdate", D + "/" + out)
if __name__ == "__main__":
    if sys.argv[2:] == ["mk"]: mk(); sys.exit()
    T = [f for f in (fresh, newer, broken, places, classes, nomui, old, again, live, gui) if not sys.argv[2:] or f.__name__ in sys.argv[2:]]; c = os.environ.get("CPU"); k = dict(cpu=c) if c else {}
    if c: TT = [("fresh" + x, lambda a, x=x: fresh(a, x)) for x in c.split(",")]; k = {}
    else: TT = [(f.__name__, f) for f in T]
    t = time.time(); res = run(TT, lambda a: None, n=len(TT), **k); print("%d done in %d s" % (len(res), time.time() - t))
    for n, r, h in sorted(res): print("##", n, "\n  ", r, "\n     HIT " + h[:900] if h else "")
