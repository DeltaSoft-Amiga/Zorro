"""cafi.py - Zorro installed on CaffeineOS as a user would, restarted, used, and taken back"""
from caf import *
import subprocess
def pack(a):
    p = a.work + "/Z"; os.makedirs(p + "/Themes"); d = ZORRO + "/dist/"
    for f in ("Zorro", "Zorro.sftp", "Zorro.smb", "Zorro.text", "Zorro.tools", "ZorroNet", "ZorroMeter", "ZorroTheme", "ZorroUpdate", "ZorroClip"): shutil.copy(ZORRO + "/" + f, p)
    for f in ("Zorro", "ZorroNet", "ZorroMeter", "ZorroTheme", "ZorroUpdate", "ZorroClip"): shutil.copy(d + "Zorro.info", p + "/%s.info" % f)
    for f in ("Zorro.guide", "Zorro.guide.info", "Install-on-CaffeineOS", "Install-on-CaffeineOS.info"): shutil.copy(d + f, p)
    shutil.copytree(ZORRO + "/C", p + "/C"); shutil.copytree(d + "caffeine", p + "/CaffeineOS"); shutil.copy(d + "Zorro.info", p + "/Themes/x.info")
    mode = H + "/FS-UAE/Zorro-Test/SYS/Prefs/Env-Archive/Sys/screenmode.prefs"; shutil.copy(mode, a.sys + "/Prefs/Env-Archive/Sys/screenmode.prefs.UAE")
def restart(a):
    """another start of the same disks"""
    if a.p and a.p.poll() is None: os.killpg(a.p.pid, signal.SIGTERM); a.p.wait(8)
    a.start(80); a.watch()
E2 = lambda a, n: open(a.sys + "/Prefs/Env-Archive/" + n, encoding="latin-1").read().strip() if os.path.exists(a.sys + "/Prefs/Env-Archive/" + n) else "none"
def go(a):
    o = ["before: WBENV=" + E2(a, "WBENV")]
    o.append(a.do("CD Work:Z", "Execute Install-on-CaffeineOS quiet", "Echo RC=$RC", t=60)); o.append("ZorroClip: %s" % [f for f in sorted(os.listdir(a.sys + "/Utilities")) if f.startswith("ZorroClip")]); o.append("after: WBENV=%s before=%s, %d files" % (E2(a, "WBENV"), E2(a, "Zorro/Desktop-before"), len(os.listdir(a.sys + "/Utilities/Zorro-CaffeineOS"))))
    restart(a); a.do("Wait 6"); o.append("ZorroClip runs: %s" % ("ZorroClip" in a.do("Status"))); a.shot(OUT + "/caf-i-desk.png"); o.append(a.do("@wins")); m = a.menus(); o.append(" / ".join("%s:%s" % (x["menu"], x["t"]) for x in m if x["menu"] == "Programs" and x["s"] < 0)[:900] or str(m[:6])); o.append("%d lines in Programs" % len([x for x in m if x["menu"] == "Programs"]))
    def pick(t, w=5, shot=None):
        x = [x for x in m if x["t"] == t and x["menu"] == "Programs"][0]; a.click(1200, 660); a.pick(x["m"], x["i"], x["s"]); a.do("Wait %d" % w, t=30)
        if shot: a.shot(OUT + "/caf-i-%s.png" % shot)
        return t + " -> " + "; ".join(y["t"] for y in a.wins() if y["t"])
    o.append(pick("System Tools", 5, "open")); o.append(pick("Fonts", 5, "wb")); o.append(pick("Device Tree", 4, "cli")); o.append(pick("System Info", 5, "sysinfo"))
    o.append(a.do("Execute SYS:Utilities/Zorro-CaffeineOS/Desktop-Magellan quiet", "Echo RC=$RC")); o.append("back: WBENV=%s before=%s startup=%s" % (E2(a, "WBENV"), E2(a, "Zorro/Desktop-before"), os.path.exists(a.sys + "/WBStartup/Zorro")))
    restart(a); a.shot(OUT + "/caf-i-back.png"); return "\n".join(o)
if __name__ == "__main__": print(caf(go, 0, wait=80, wbenv="dopus", prep=pack))
