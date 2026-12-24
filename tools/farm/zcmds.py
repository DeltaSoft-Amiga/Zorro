"""zcmds.py - the shell commands, with right and wrong words, on machines that watch the memory"""
from walk import *
ODD = ["", "?", "NoSuch:", "RAM:nothing", "RAM:z", "RAM:z/readme.txt", "RAM:z/link", "RAM:z/empty", "#?", '""', '"RAM:z/', "x" * 300, "RAM:z ALL", "RAM:z/a.zip", "-1", "999999999999", "RAM:z/readme.txt RAM:z/script", "~(a|b", "[", "RAM: ALL"]
SKIP = {"zstart", "zmeter", "znet"}
def one(c):
    def fn(a):
        quit_zorro(a); a.do("Delete >NIL: RAM:z ALL FORCE QUIET", "Copy >NIL: Work:smp RAM:z ALL CLONE", "MakeLink >NIL: RAM:z/link RAM:z/readme.txt SOFT", t=40)
        out = []
        for o in ODD:
            if c in ("zdel", "zmove") and o in ("RAM: ALL", "#?"): continue
            r = a.do("FailAt 999", "CD RAM:z", "C:%s >RAM:o <NIL: %s" % (c, o), 'Echo "RC=$RC"', "Type RAM:o", t=45)
            out.append("%s|%s" % (o[:20], " ".join(r.split())[:90]))
            for w in a.wins():
                if "B" not in w["f"] and w["w"] > 160: a.key("ESC"); break
        return "\n   ".join(out)
    return (c, fn)
if __name__ == "__main__":
    cs = [c for c in sorted(os.listdir(ZORRO + "/C")) if c not in SKIP and "." not in c]
    for x, r, h in sorted(run([one(c) for c in cs], sample, n=int(sys.argv[1]), network_card="0")): print("##", x, "\n  ", r[:2600], "\n     HIT " + h[:900] if h else "")
