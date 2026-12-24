"""cafw.py - what a tool gets (WBArgs, current drawer) from Workbench, WBRun and OpenWorkbenchObject for the project icon
SYS:Prefs/Pointer of CaffeineOS, whose tool sys:c/clicon is replaced by a program that writes it down"""
from cafi import *
def prep(a):
    pack(a); shutil.copy(CAF + "/t/owo", a.sys + "/C/")
    if a.fake: shutil.copy(CAF + "/t/wbargs", a.sys + "/C/CLICon")
def f(a):
    r = []
    for t in (("CD SYS:Prefs", "C:owo Pointer"), ("CD SYS:C", "C:owo CLICon SYS:Prefs Pointer"), ("CD SYS:S", "C:owo SYS:C/CLICon SYS:Prefs Pointer")):
        if a.fake: open(a.work + "/wbargs.txt", "w").close()
        r.append(a.do(*t, "Echo RC=$RC", "Wait 5", t=40).strip() + " " + t[1] + "\n" + (open(a.work + "/wbargs.txt").read() if a.fake else str([w["t"] for w in a.wins()])))
        a.shot(OUT + "/caf-w%d.png" % len(r))
    return "\n".join(r)
import threading
ts = [threading.Thread(target=lambda k=k: print(caf(f, k, wait=70, wbenv="workbench", prep=prep, fake=k))) for k in (0, 1)]
for t in ts: t.start()
for t in ts: t.join()
