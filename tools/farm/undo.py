"""undo.py [CASE...] - Undo after moves, renames and the trash: every file, icon and text back where it was"""
from desk import *
def tree(a, d):
    r = []
    for b, ds, fs in os.walk(a.work + "/" + d):
        r += [os.path.relpath(b + "/" + f, a.work) + ":" + open(b + "/" + f, "rb").read(40).hex()[:24] + ":%d" % os.path.getsize(b + "/" + f) for f in fs if not f.endswith(".uaem")]
        r += [os.path.relpath(b + "/" + x, a.work) + "/" for x in ds]
    return sorted(r)
RAM = not os.environ.get("FARM_NOMMU"); V = "RAM:" if RAM else "Work:"     # memory watched: a rename on a folder of the PC stops the machine
_tree = tree
def tree(a, d): return sorted(x for x in a.do("List >T:l %s%s ALL LFORMAT %%p%%n:%%l" % (V, d), "Type T:l").splitlines() if ":" in x) if RAM else _tree(a, d)
def has(a, f): return a.do("If EXISTS %s%s" % (V, f), "Echo yes", "EndIf").strip() == "yes"
def ramtree(a): return sorted(a.do("List RAM:u ALL LFORMAT %p%n:%l").split())
def idle(a, t=25):
    end = time.time() + t; time.sleep(.3)
    while time.time() < end:
        if a.rx("BUSY").strip().endswith("0"): return True
        if [w for w in a.wins() if w["t"].startswith("Zorro -") and "File Manager" not in w["t"]] or [w for w in a.wins() if w["t"] == "Zorro"]: return False
        time.sleep(.2)
    return False
def rq(a): return [w["t"] for w in a.wins() if w["t"] and "- Zorro" not in w["t"] and "Desktop" not in w["t"]]
def setup(a):
    d = a.work + "/u"; shutil.rmtree(d, ignore_errors=True); shutil.rmtree(a.work + "/Trashcan", ignore_errors=True)
    os.makedirs(d + "/A/Sub/Deep"); os.makedirs(d + "/B"); os.makedirs(a.work + "/Trashcan")
    ic = bytearray(open(ZORRO + "/dist/Zorro.info", "rb").read()); ic[48] = 5; open(a.work + "/Trashcan.info", "wb").write(ic)     # WBGARBAGE
    for i in range(1, 6): open(d + "/A/f%d.txt" % i, "w").write("file %d " % i * i)
    shutil.copy(ZORRO + "/dist/Zorro.info", d + "/A/f1.txt.info"); shutil.copy(ZORRO + "/dist/Zorro.info", d + "/A/Sub.info")
    open(d + "/A/Sub/s.txt", "w").write("sub"); open(d + "/A/Sub/Deep/d.txt", "w").write("deep"); open(d + "/B/f2.txt", "w").write("other two")
    a.do("Delete >NIL: RAM:u ALL FORCE QUIET", "MakeDir RAM:u", *(["Copy Work:u RAM:u ALL CLONE QUIET", "Delete >NIL: RAM:Trashcan ALL FORCE QUIET", "MakeDir RAM:Trashcan", "Copy Work:Trashcan.info RAM:"] if RAM else []))
def go(a, *c): r = a.rx(*c); ok = idle(a); a.rx("FILTER"); return r, ok
OPEN = ["GO %su/A 0" % V, "CMD SPLITV", "GO %su/B 1" % V, "CMD VIEWLIST"]
def sel(*n): return ["CMD SELNONE", "SELECT " + n[0]] if len(n) == 1 else ["FILTER (%s|#?none)" % "|".join(n), "CMD SELALL"]      # SELECT takes one
def back(a, before, what, ram=None):
    go(a, "CMD UNDO"); now = tree(a, "u") + [x for x in tree(a, "Trashcan")]
    if now == before and (ram is None or ramtree(a) == ram): return []
    return ["%s: missing %s extra %s %s" % (what, sorted(set(before) - set(now)), sorted(set(now) - set(before)), rq(a))]
def t_move(a):
    b = tree(a, "u"); go(a, *sel("f1.txt", "Sub"), "CMD MOVEOTHER"); m = tree(a, "u")
    e = [] if m != b and "u/B/f1.txt.info" in " ".join(m) else ["nothing moved %s" % m]
    return e + back(a, b, "move")
def t_disk(a):
    a.rx("GO RAM:u 1"); b = tree(a, "u"); r = ramtree(a)
    go(a, *sel("f1.txt", "f3.txt", "Sub"), "CMD MOVEOTHER"); m = ramtree(a)
    e = [] if len(m) >= 7 and len(tree(a, "u")) < len(b) else ["nothing moved %s" % m]
    return e + back(a, b, "other disk", r)
def t_trash(a):
    b = tree(a, "u"); go(a, *sel("f2.txt", "f1.txt", "Sub"), "CMD TRASH"); b1 = tree(a, "u") + tree(a, "Trashcan")
    a.rx("CMD SWITCH"); go(a, *sel("f2.txt"), "CMD TRASH"); m = tree(a, "Trashcan"); print("  trash", [x.split(":")[0] for x in m])
    e = [] if any("f2.txt_2" in x for x in m) and not rq(a) else ["no name of its own %s %s" % (m, rq(a))]
    a.shot(OUT + "/un-trash.png")
    return e + back(a, b1, "trash 2nd") + back(a, b, "trash 1st")
def t_rename(a):
    b = tree(a, "u"); a.rx(*sel("f1.txt")); a.do("Run >NIL: <NIL: rx \"address ZORRO; 'CMD RENAME'\"", "Wait 1", "@key 32 80", "@text zzz", "@key 44"); time.sleep(1); idle(a)
    m = tree(a, "u"); e = [] if any("A/zzz.info" in x for x in m) and any("A/zzz:" in x for x in m) else ["not renamed %s %s" % (m, rq(a))]
    return e + back(a, b, "rename")
def t_batch(a):
    b = tree(a, "u"); r = a.rx(*sel(*["f%d.txt" % i for i in range(1, 6)]), 'RENAMEALL "x#"'); idle(a); m = tree(a, "u")
    e = [] if m != b else ["not renamed %s %s" % (r, rq(a))]
    e += back(a, b, "batch")
    a.do(*["Rename %su/A/f%d.txt %su/A/x%d.txt" % (V, i, V, i) for i in range(1, 6)], "Rename %su/A/f1.txt.info %su/A/x1.txt.info" % (V, V))
    a.rx("CMD REFRESH"); b = tree(a, "u"); r = a.rx("FILTER", *sel(*["x%d.txt" % i for i in range(1, 6)]), 'RENAMEALL "x#" START 2'); idle(a); m = tree(a, "u")   # 1->2, 2->3: through other names
    return e + ([] if m != b else ["chain not renamed %s %s" % (r, rq(a))]) + back(a, b, "chain")
def t_steps(a):
    seen = [tree(a, "u")]
    for i in range(1, 6): go(a, *sel("f%d.txt" % i), "CMD " + ("TRASH" if i & 1 else "MOVEOTHER")) if i != 2 else None; seen.append(tree(a, "u") + tree(a, "Trashcan")) if i != 2 else None
    e = [] if len({str(x) for x in seen}) == 5 else ["not every step did something"]
    for s in reversed(seen[:-1]): e += back(a, s, "step")
    a.rx("CMD UNDO"); time.sleep(.4); a.shot(OUT + "/un-nothing.png"); return e + (["asks? %s" % rq(a)] if rq(a) else [])
def t_block(a):      # something else has the old name: nothing may be lost
    go(a, *sel("f3.txt", "f4.txt"), "CMD MOVEOTHER"); a.do("Echo >%su/A/f3.txt NEW" % V); a.rx("CMD REFRESH"); b = tree(a, "u")
    a.do("Run >NIL: <NIL: rx \"address ZORRO; 'CMD UNDO'\""); time.sleep(2); a.shot(OUT + "/un-block.png"); e = [] if rq(a) else ["no question"]
    a.key("ESC"); time.sleep(1); idle(a); m = tree(a, "u"); e += [] if a.do("Type %su/A/f3.txt" % V).strip() == "NEW" and has(a, "u/B/f3.txt") else ["lost %s" % m]
    a.do("Delete >NIL: %su/A/f3.txt" % V); a.rx("CMD REFRESH"); go(a, "CMD UNDO"); m = tree(a, "u")      # again: the rest goes back now
    return e + ([] if any("A/f3.txt" in x for x in m) and any("A/f4.txt" in x for x in m) and not any("B/f3" in x or "B/f4" in x for x in m) else ["second try %s %s" % (m, rq(a))])
def t_stale(a):      # a copy after the move: Ctrl+Z asks first
    b = tree(a, "u"); go(a, *sel("f3.txt"), "CMD MOVEOTHER"); go(a, *sel("f4.txt"), "CMD COPYOTHER"); m = tree(a, "u")
    a.do("@key 31 8"); time.sleep(2); a.shot(OUT + "/un-stale.png"); e = [] if rq(a) else ["no question"]
    a.key("ESC"); time.sleep(1); e += [] if tree(a, "u") == m else ["undone all the same"]
    a.do("@key 31 8"); time.sleep(1.5); a.do("@key 34 40"); time.sleep(1); idle(a)       # left Amiga V: the first button
    m = tree(a, "u"); return e + ([] if any("A/f3.txt" in x for x in m) and not any("B/f3.txt" in x for x in m) else ["not undone after the question %s" % rq(a)])
def case(n, f):
    def fn(a):
        setup(a); a.rx("QUIT"); fresh(a); a.do("CD Work:"); a.rx(*OPEN); front(a); idle(a)     # no @seg here: with the memory watched, the machine stops at the next file moved on Work:
        e = f(a); m = rq(a); q = quit_zorro(a); return ("ok " if not e else "WRONG " + "; ".join(e)) + " %s %s" % (m, q)
    return ("undo." + n, fn)
CASES = [case(n[2:], f) for n, f in list(globals().items()) if n.startswith("t_")]
if __name__ == "__main__":
    want = sys.argv[1:]
    for x, r, h in sorted(run([c for c in CASES if (not want or c[0][5:] in want) and not (RAM and c[0] == "undo.disk")], sample, n=8, **({} if os.environ.get("NET") else dict(network_card="0")))): print(x, "=>", r[:900], "\n     " + h[:500] if h else "")
