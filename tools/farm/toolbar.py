"""toolbar.py - the toolbar's buttons with the mouse (hints, pressed, let go outside, greyed ones), and the panes being made
anew (split, preview, tabs, filter) on a machine that watches the memory; pictures in farm/out/tb-*.png"""
from desk import *
L = ["back", "fwd", "up", "home", "reload"]; R = ["split", "list", "icons", "hidden"]
def at(a, b):
    w = zwin(a)
    return (w["x"] + 18 + 18 * L.index(b) if b in L else w["x"] + w["w"] - 18 - 18 * (3 - R.index(b))), w["y"] + 20
def path(a): return zwin(a)["t"]
def run1():
    a = Amiga("toolbar" + SET, 961 + (ord(SET) % 8 if SET else 0)); bad = []
    def want(what, ok):
        print("ok   " if ok else "WRONG", what, flush=True)
        if not ok: bad.append(what)
    try:
        a.reset(); a.mmu(); a.start(90); a.watch(); sample(a)
        fresh(a, "GO RAM:z/Drawer", "CMD VIEWLIST"); front(a); a.seg(); time.sleep(1); n = [0]
        def pic(t): n[0] += 1; a.shot(OUT + "/tb-%02d-%s.png" % (n[0], t))
        def press(b): a.click(*at(a, b)); time.sleep(1.3)
        pic("start"); t0 = path(a)
        press("up"); want("up " + path(a), path(a) != t0)
        press("back"); want("back " + path(a), path(a) == t0)
        press("fwd"); want("forward " + path(a), path(a) != t0)
        x = path(a); press("fwd"); want("greyed forward does nothing", path(a) == x)
        press("home"); pic("home"); want("home " + path(a), path(a) != x)
        press("back"); press("reload"); want("reload " + path(a), path(a) == x)
        a.do("@move %d %d" % at(a, "home")); time.sleep(3); pic("hint-home")
        a.do("@move %d %d" % at(a, "icons")); time.sleep(3); pic("hint-icons")
        a.do("@down %d %d" % at(a, "home"), "@wait 5"); pic("pressed"); a.do("@move 600 400", "@wait 5"); pic("moved-off"); a.do("@up 600 400"); time.sleep(1)
        want("let go outside does nothing", path(a) == x)
        press("icons"); pic("icons"); press("list"); pic("list"); press("hidden"); pic("hidden"); press("hidden")
        for cmds in (["CMD PREVIEW", "SELECT pic.jpg"], ["CMD SPLITV"], ["CMD NEWTAB"], ["CMD VIEWICONS"], ["CMD PREVIEW"], ["CMD PREVIEW"], ["CMD UNSPLIT"], ["CMD PREVIEW"], ["CMD FIND"], ["CMD VIEWLIST"], ["CMD CLOSETAB"]):
            a.rx(*cmds); time.sleep(1.8); pic(cmds[0][4:].lower())
        m = []
        for r in range(8):
            for i in range(3): press("split"); 
            press("split"); a.rx("CMD NEWWINDOW"); time.sleep(1.5); a.rx("CMD CLOSE"); time.sleep(1); m.append(int(a.do("@mem").split()[1]))
        print("memory", m); want("no memory lost", m[-1] >= m[3] - 4 * 700)
        a.do("Run >NIL: <NIL: SYS:Utilities/Zorro SYS:nothere", "Wait 2"); pic("nothere"); a.key("ESC"); time.sleep(1)
        print(quit_zorro(a)); h = a.hits(); want("no hits " + str(brief(None, h))[:600], not h.strip())
    except Exception as e: want("%r" % e, False); a.p and a.shot(OUT + "/tb-fail.png")
    finally: a.stop()
    print("bad:", bad)
if __name__ == "__main__": run1()
