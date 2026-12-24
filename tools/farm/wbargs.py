"""wbargs.py - AmigaOS 3.2: what a program gets (WBArgs, current drawer) when Zorro's zopen opens its icon and Workbench does"""
from farm import *
def main():
    a = Amiga("wa0", 400); a.reset()
    os.makedirs(a.work + "/T")
    shutil.copy(H + "/Amiga/caffeine/t/wbargs", a.work + "/T/Prog One"); shutil.copy(a.sys + "/Tools/Calculator.info", a.work + "/T/Prog One.info")
    shutil.copy(ZORRO + "/C/zopen", a.work + "/zopen")
    a.start(60); time.sleep(8)
    a.do("CD S:", 'Work:zopen "Work:T/Prog One"', "Echo RC=$RC", "Wait 3")
    open(a.work + "/o.rexx", "w").write("/**/\naddress WORKBENCH\n'WINDOW \"Work:T\" OPEN'\naddress command 'Wait 3'\n'ICON WINDOW \"Work:T\" NAMES \"Prog One\" SELECT'\n'MENU INVOKE ICONS.OPEN'\n")
    a.do("SYS:Rexxc/RexxMast >NIL:", "SYS:Rexxc/Rx Work:o.rexx", "Wait 5", t=40)
    print(open(a.work + "/wbargs.txt").read()); a.stop()
main()
