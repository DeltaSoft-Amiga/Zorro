"""cafr.py PACKAGE.lha - the package on CaffeineOS as a person does it: unpacked, Install-on-CaffeineOS opened by its icon,
its questions answered with the mouse, restart, and Programs > Back to Magellan"""
from cafi import *
PK = os.path.abspath(sys.argv[1])
def prep(a):
    subprocess.run(["lha", "xqf", PK], cwd=a.work, check=True); os.rename(a.work + "/" + [d for d in os.listdir(a.work) if d.startswith("Zorro-")][0], a.work + "/Z")
    shutil.copy(CAF + "/t/owo", a.sys + "/C/"); shutil.copy(H + "/FS-UAE/Zorro-Test/SYS/Prefs/Env-Archive/Sys/screenmode.prefs", a.sys + "/Prefs/Env-Archive/Sys/screenmode.prefs.UAE")
def req(a, n, right=False):
    """answers the requester in front with its left (or right) button"""
    for _ in range(100):
        w = [w for w in a.wins() if w["t"].startswith("Zorro") and "File" not in w["t"] and w["h"] < 300 and "/CLOSE" not in w["t"]]
        w = [x for x in w if x["t"] in ("Zorro on CaffeineOS", "Zorro") and "M" not in x["f"]]      # (not the console of the script)
        if w: break
        a.do("Wait 1")
    a.shot(OUT + "/caf-r-%s.png" % n); return w
def go(a):
    print(a.do("CD Work:Z", "Run >NIL: C:WBRun C:IconX Work:Z/Install-on-CaffeineOS", "Echo RC=$RC", "Wait 3")); print([(w["t"], w["w"], w["h"]) for w in a.wins()]); w = req(a, "ask"); print(w)
    a.click(w[0]["x"] + 60, w[0]["y"] + w[0]["h"] - 14); a.do("Wait 12", t=40); w = req(a, "done"); print(w)
    a.click(w[0]["x"] + w[0]["w"] - 50, w[0]["y"] + w[0]["h"] - 14); a.do("Wait 2"); print("installed:", E2(a, "WBENV"), [w["t"] for w in a.wins()], a.do("Version SYS:Utilities/Zorro"))
    restart(a); a.do("Wait 4"); a.shot(OUT + "/caf-r-desk.png"); a.click(1200, 660); time.sleep(.5); m = a.menus(); x = [x for x in m if x["t"].startswith("Back to")][0]; a.pick(x["m"], x["i"], x["s"]); a.do("Wait 3"); print(req(a, "back")); a.shot(OUT + "/caf-r-back.png"); print("back:", E2(a, "WBENV"), os.path.exists(a.sys + "/WBStartup/Zorro"))
print(caf(go, 0, wait=80, wbenv="dopus", prep=prep))
