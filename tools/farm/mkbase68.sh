#!/bin/bash
# mkbase68.sh - ~/Amiga/base68, the disks of the 68020 test machine: a plain AmigaOS 3.2 (~/Amiga/clean32, made by
# tools/plain32) with the TCP/IP stack, AmiSSL and the archivers of Zorro-Test
T=~/FS-UAE/Zorro-Test/SYS; B=~/Amiga/base68
rm -rf $B; mkdir -p $B; cp -a ~/Amiga/clean32 $B/SYS; cp -a ~/FS-UAE/Zorro-Test/Work $B/Work; S=$B/SYS
rm -rf $B/Work/Zorro-*.lha* $B/Work/pkg
mkdir -p $S/Devs/{Networks,NetInterfaces,Internet}
cp -a $T/AmiSSL $S/; cp -a $T/Devs/Networks/a2065.device $S/Devs/Networks/; cp -a $T/Devs/NetInterfaces/A2065 $S/Devs/NetInterfaces/; cp -a $T/Devs/Internet/. $S/Devs/Internet/
for f in Libs/bsdsocket.library Libs/usergroup.library Libs/xadmaster.library Libs/xad C/LhA C/Zip S/Network-Startup; do cp -a $T/$f $S/$f; done
for f in AddNetInterface ShowNetStatus NetShutdown ConfigureNetInterface GetNetStatus RoadshowControl Stack Execute rx; do [ -e $T/C/$f ] && cp -a $T/C/$f $S/C/; done
python3 -I - $S/S/User-startup <<'P'
import sys, os
p = sys.argv[1]
p = next(x for x in (p, p.replace("User-startup", "User-Startup"), p.replace("User-startup", "user-startup")) if os.path.exists(x))
s = open(p, encoding="latin-1").read(); i = s.index("; Zorro test hook")
open(p, "w", encoding="latin-1").write(s[:i] + 'Assign T: RAM:T\nPath SYS:Rexxc ADD\nExecute S:Network-Startup\nAssign AmiSSL: "SYS:AmiSSL"\nAssign LIBS: AmiSSL:Libs ADD\n' + s[i:])
P
