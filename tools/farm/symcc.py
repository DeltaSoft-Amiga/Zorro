"""symcc.py CC FLAGS... SRC OBJ - compile with a name for every static function too (name.file)"""
import os, re, subprocess, sys
*cc, src, obj = sys.argv[1:]; s = obj + ".s"
subprocess.run(cc + ["-S", "-o", s, src], check=True)
t = open(s, encoding="latin-1").read(); tag = "__" + os.path.basename(src).split(".")[0]
glob = set(re.findall(r"^\s*\.globl\s+(\S+)", t, re.M)); mine = [x for x in set(re.findall(r"^(_\w+):", t, re.M)) - glob]
if mine:
    t = re.sub(r"(?<![\w.$])(%s)(?![\w$])" % "|".join(sorted(map(re.escape, mine), key=len, reverse=True)), lambda m: m.group(1) + tag, t)
    t = "".join("\t.globl %s%s\n" % (m, tag) for m in mine) + t
open(s, "w", encoding="latin-1").write(t)
subprocess.run([cc[0], "-c", "-m68020", "-o", obj, s], check=True); os.remove(s)
