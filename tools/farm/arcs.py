"""arcs.py ARCHIVE... - (XAD makes "a_b" of "a b" in some .lha files) Extract Here and copying out of archives, compared with what lha and unzip make of them on Linux"""
import hashlib, sys
from speed import *
def tree(d):
    r = {}
    for p, ds, fs in os.walk(d):
        for f in fs:
            if not f.endswith(".uaem"): r[os.path.relpath(p + "/" + f, d).lower().replace(" ", "_")] = hashlib.md5(open(p + "/" + f, "rb").read()).hexdigest()
    return r
def want(f):
    d = FARM + "/want/" + os.path.basename(f); shutil.rmtree(d, ignore_errors=True); os.makedirs(d)
    subprocess.run(["lha", "xqf", f] if f.endswith("lha") else ["unzip", "-qq", "-o", f], cwd=d, check=False, stdout=subprocess.DEVNULL); return tree(d)
RAM = not REAL and not os.environ.get("FARM_NOMMU")     # MuGuardianAngel and a watched folder on a disk of FS-UAE stop the Amiga
def back(a, d):
    if RAM: a.nb = getattr(a, "nb", 0) + 1; a.do("Copy >NIL: \"RAM:ar/%s\" Work:chk%d ALL" % (d, a.nb), t=90); return tree(a.work + "/chk%d" % a.nb)
    return tree(a.work + "/ar/" + d)
def one(f):
    def t(a):
        n = os.path.basename(f); w = a.work + "/ar"; shutil.rmtree(w, ignore_errors=True); os.makedirs(w + "/out"); shutil.copy(f, w + "/" + n); RAM and a.do("Delete >NIL: RAM:ar ALL FORCE", "Copy >NIL: Work:ar RAM:ar ALL", "MakeDir >NIL: RAM:ar/out", t=60); at = "RAM:ar" if RAM else "Work:ar"; on(a, at); o = []
        r = rexx_nag(a, "call time('R')\n'CMD VIEWLIST'\n'GO %s'\ncall idle\n'SELECT %s'\ncall time('R')\n'CMD EXTRACT'\ncall job\nsay time('E')\n'STATUS'\nsay result" % (at, n)); g = back(a, n.rsplit(".", 1)[0]); x = want(f)
        o.append("extract %s s: %s, %d files%s" % (r[0], "SAME" if g == x else "DIFFERENT %d missing %d other %d more" % (len(set(x) - set(g)), sum(g.get(k, v) != v for k, v in x.items()), len(set(g) - set(x))), len(x), "" if g == x else str(sorted(set(x) ^ set(g))[:4])))
        r = rexx_nag(a, "'CMD SPLITV'\n'GO %s/%s 0'\ncall idle\n'GO %s/out 1'\ncall idle\n'CMD SELALL'\ncall time('R')\n'CMD COPYOTHER'\ncall job\nsay time('E')" % (at, n, at)); g = back(a, "out"); o.append("copy out %s s: %s" % (r[0], "SAME" if g == x else "DIFFERENT: " + str([(k, k in g, k in x) for k in sorted(set(g) | set(x)) if g.get(k) != x.get(k)][:6])))
        a.shot(OUT + "/arc-%s.png" % n); off(a); return "; ".join(o)
    return os.path.basename(f), t
if __name__ == "__main__":
    for n, r, h in sorted(run([one(os.path.abspath(f)) for f in sys.argv[1:]] * int(os.environ.get("TIMES", 1)), lambda a: ([shutil.copy(BIN + "/" + f, a.sys + "/Utilities/") for f in ("Zorro",) if BIN], os.makedirs(a.sys + "/Prefs/Env-Archive/Zorro", exist_ok=True)), n=8)): print("##", n, r, h[:200])
