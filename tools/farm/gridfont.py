"""gridfont.py - the icon view when the system's default font is not the screen's (Prefs/Font): cells drawn one by one, as their
icons come, must be where the whole view puts them. ZOLD=<path>: another Zorro, to see it fail"""
from clip import *
import farm, shutil
def grid(a):
    n = "Storage Prefs Tools Rexxc Locale Libs Guides Expansion Programs OLD Fonts Classes".split()
    a.do("Delete >NIL: RAM:g ALL QUIET", "MakeDir RAM:g"); ic = next(p for p in (a.sys + "/Prefs.info", a.sys + "/Utilities.info", a.sys + "/Utilities/Zorro.info") if os.path.exists(p)); shutil.copy(ic, a.work + "/g.info")
    a.do(*["MakeDir RAM:g/%s%d" % (x, i) for i in range(3) for x in n], t=60)
    a.do(*["Copy >NIL: Work:g.info RAM:g/%s%d.info" % (x, i) for i in range(3) for x in n], t=60)
    begin(a); a.rx("CMD VIEWICONS"); time.sleep(1); a.do("Run >NIL: <NIL: SYS:Utilities/Zorro RAM:g", "Wait 6"); a.rx("CMD SPLIT"); time.sleep(1); a.rx("CMD VIEWICONS"); time.sleep(2)
    win = lambda: next(w for w in a.wins() if w["t"].startswith("g - "))
    w = win(); a.drag(w["x"] + w["w"] - 6, w["y"] + w["h"] - 4, w["x"] + w["w"] + 50, w["y"] + w["h"] + 25); time.sleep(3); w = win()      # the layout draws all of it
    a.do("@move 5 700", "@wait 20"); a.shot(OUT + "/gridfont-1.png")                              # and this is one cell
    a.rx("CMD VIEWLIST"); time.sleep(1); a.rx("CMD VIEWICONS"); time.sleep(2); a.do("@move 5 700", "@wait 20"); a.shot(OUT + "/gridfont-2.png")
    from PIL import Image, ImageChops
    box = (w["x"] + 160, w["y"] + 60, w["x"] + 590, w["y"] + w["h"] - 30); x, y = [Image.open(OUT + "/gridfont-%d.png" % i).convert("RGB").crop(box) for i in (1, 2)]
    need("the same when drawn whole", ImageChops.difference(x, y).getbbox(), None); return "%dx%d" % (w["w"], w["h"])
if __name__ == "__main__":
    was = farm.Amiga.start
    def start(a, wait=60):
        for d in ("/Prefs/Env-Archive/Sys",):
            for f in os.listdir(a.sys + d):
                if f.lower() == "font.prefs": os.remove(a.sys + d + "/" + f)
            shutil.copy(os.path.dirname(os.path.abspath(__file__)) + "/Font.prefs", a.sys + d + "/font.prefs")
        return was(a, wait)
    def ready(a):
        setup(a)
        if os.environ.get("ZOLD"): shutil.copy(os.environ["ZOLD"], a.sys + "/Utilities/Zorro")
    farm.Amiga.start = start
    for x, r, h in run([("grid", guard(grid))], ready, n=1, network_card="0"): print(x, "=>", r, h[:300] if h else "")
