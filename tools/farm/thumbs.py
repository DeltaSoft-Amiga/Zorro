"""thumbs.py [68] - small pictures of the images in a folder: how they look, that they are kept, a spoilt file, memory. 68: how long
it takes at the speed of a real 68020 (with FARM_68020=1)"""
from desk import *
import struct
from PIL import ImageDraw, ImageFont
def pic(w, h, t, big=False):
    im = Image.linear_gradient("L").resize((w, h)); r = Image.radial_gradient("L").resize((w, h))
    im = Image.merge("RGB", (im, r, im.transpose(Image.FLIP_LEFT_RIGHT))); d = ImageDraw.Draw(im); s = min(w, h)
    d.ellipse((w // 8, h // 8, w // 8 + s // 3, h // 8 + s // 3), fill="yellow"); d.rectangle((w // 2, h // 2, w - w // 8, h - h // 8), outline="white", width=max(1, s // 30)); return im
def ilbm(im, planes):
    q = im.quantize(1 << planes); w, h = q.size; pal = q.getpalette()[:3 << planes]; pal += [0] * ((3 << planes) - len(pal)); px = q.load(); rb = (w + 15) // 16 * 2; body = bytearray()
    for y in range(h):
        for p in range(planes):
            row = bytearray(rb)
            for x in range(w):
                if px[x, y] >> p & 1: row[x >> 3] |= 128 >> (x & 7)
            body += row
    ch = lambda n, d: n + struct.pack(">I", len(d)) + d + b"\0" * (len(d) & 1)
    d = b"ILBM" + ch(b"BMHD", struct.pack(">HHhhBBBBHBBhh", w, h, 0, 0, planes, 0, 0, 0, 0, 10, 11, w, h)) + ch(b"CMAP", bytes(pal)) + ch(b"BODY", bytes(body))
    return b"FORM" + struct.pack(">I", len(d)) + d
def make(d, n=0):
    os.makedirs(d, exist_ok=True)
    pic(*((640, 480) if os.environ.get("FARM_68020") else (1600, 1200)), "a").save(d + "/a-wide.jpg", quality=80); pic(480, 900, "b").save(d + "/b-tall.jpg"); pic(320, 256, "c").save(d + "/c.png"); pic(200, 150, "d").quantize(32).save(d + "/d.gif")
    open(d + "/e-8.iff", "wb").write(ilbm(pic(320, 200, "e"), 8)); open(d + "/f-4.iff", "wb").write(ilbm(pic(640, 256, "f"), 4)); pic(30, 20, "g").save(d + "/g-tiny.png")
    open(d + "/h-broken.jpg", "wb").write(open(d + "/a-wide.jpg", "rb").read()[:300]); open(d + "/readme.txt", "w").write("text\n"); pic(2000, 90, "i").save(d + "/i-flat.png")
    for i in range(n): pic(320 + i, 240, str(i)).rotate(i * 7).save(d + "/z%03d.jpg" % i)
def wait(a, t=60):
    t0 = time.time(); time.sleep(.2)
    while time.time() < t0 + t:
        if a.rx("BUSY").strip().endswith("0"): return time.time() - t0
        time.sleep(.1)
    return -1
KEEP = "/Utilities/Thumbs"
def main():
    a = Amiga("thumbs" + SET, 950 + (ord(SET) % 8 if SET else 0)); bad = []; REAL_ = os.environ.get("FARM_68020")
    def want(w, ok):
        print("ok   " if ok else "WRONG", w, flush=True); ok or bad.append(w)
    try:
        a.reset(); a.mmu(); shutil.rmtree(a.sys + KEEP, ignore_errors=True); make(a.work + "/pics", 0 if REAL_ else 220); a.start(300 if REAL_ else 90); a.watch(); kept = lambda: sorted((f, os.path.getsize(a.sys + KEEP + "/" + f)) for f in os.listdir(a.sys + KEEP) if not f.endswith(".uaem")) if os.path.isdir(a.sys + KEEP) else []
        a.do("MakeDir >NIL: ENV:Zorro", "Run >NIL: <NIL: SYS:Utilities/Zorro Work:"); time.sleep(6)
        a.rx("CMD VIEWICONS", "GO Work:pics"); s1 = wait(a, 100); a.shot(OUT + "/th-1.png"); k = kept(); want("first time %.1f s, kept %s" % (s1, k), len(k) == 1 and k[0][1] > 20000)
        a.rx("GO RAM:"); a.rx("GO Work:pics"); s2 = wait(a); a.shot(OUT + "/th-2.png"); want("second time %.1f s, nothing added" % s2, kept() == k)
        a.do("Break 0 >NIL:"); q = quit_zorro(a); a.do("Run >NIL: <NIL: SYS:Utilities/Zorro Work:"); time.sleep(5); a.rx("CMD VIEWICONS", "GO Work:pics"); s3 = wait(a); want("after a new start %.1f s, nothing added %s" % (s3, q), kept() == k)
        if REAL_: return
        a.rx("CMD LARGERICONS"); wait(a); a.shot(OUT + "/th-150.png"); a.rx("CMD LARGERICONS"); wait(a); a.shot(OUT + "/th-200.png"); a.rx("CMD NORMALICONS"); a.rx("CMD SMALLERICONS", "CMD SMALLERICONS"); wait(a); a.shot(OUT + "/th-50.png"); a.rx("CMD NORMALICONS"); wait(a)
        a.rx("SELECT c.png"); time.sleep(1); a.shot(OUT + "/th-sel.png"); a.rx("CMD THUMBNAILS"); time.sleep(1); a.shot(OUT + "/th-off.png"); a.rx("CMD THUMBNAILS"); wait(a)
        m = []
        for r in range(5):
            for n in ("z040", "z080", "z120", "z160", "z200", "z219", "z130", "z020"): a.rx("SELECT %s.jpg" % n); wait(a); r or n != "z219" or a.shot(OUT + "/th-end.png")
            a.rx("CMD REFRESH"); wait(a); a.rx("GO RAM:"); time.sleep(1); m.append(int(a.do("@mem").split()[1])); a.rx("GO Work:pics"); wait(a)
        # (it goes up and down by 20 KB, with the pictures off as well)
        want("memory %s" % m, m[-1] > m[1] - 40000)
        f = a.sys + KEEP + "/" + k[0][0]; open(f, "ab").write(b"x" * 77); a.rx("GO RAM:"); a.rx("QUIT"); time.sleep(2); quit_zorro(a); a.do("Run >NIL: <NIL: SYS:Utilities/Zorro Work:"); time.sleep(5)
        a.rx("CMD VIEWICONS", "GO Work:pics"); wait(a); a.shot(OUT + "/th-spoilt.png"); want("a spoilt file is made anew %s" % kept(),  kept()[0][1] > 20000)
        a.rx("CMD REFRESH", "GO RAM:", "GO Work:pics"); a.rx("QUIT"); t = time.time(); time.sleep(.5)
        while "Utilities/Zorro" in a.do("Status") and time.time() < t + 30: time.sleep(.2)
        want("quits while it reads: %.1f s" % (time.time() - t), time.time() < t + 25)
        h = a.hits(); want("no hits " + str(brief(None, h))[:900], not h.strip())
    except Exception as e: want("%r" % e, False); a.p and a.shot(OUT + "/th-fail.png")
    finally: a.stop(); print("bad:", bad)
if __name__ == "__main__": main()
