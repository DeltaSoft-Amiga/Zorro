#!/bin/bash
# fuzz.sh SECONDS [JOBS] - the parsers of ZorroUpdate and ZorroTheme with broken files, on Linux with AddressSanitizer
# (clang's libFuzzer). Finds go to ~/Amiga/fuzz/<parser>/
cd "$(dirname "$0")"; W=~/Amiga/fuzz; E=../../src/ztheme/ext; X=$E/xz; mkdir -p $W/{lha,image,stream}/in
F="-g -O1 -w -fsanitize=fuzzer,address,undefined -fno-sanitize=shift,alignment,float-cast-overflow -Ishim -I../../src -I../../src/ztheme"
Z="-DBZ_NO_STDIO -DXZ_USE_CRC64 -DXZ_DEC_ANY_CHECK -DNO_GZCOMPRESS -I$E/zlib -I$X"
S="$(ls $E/zlib/*.c $E/bzip2/*.c $X/*.c)"
clang $F -DLHA fuzz.c -o $W/lha/f & clang $F $Z -DIMAGE fuzz.c $E/zlib/*.c -lm -o $W/image/f & clang $F $Z -DSTREAM fuzz.c $S -o $W/stream/f & wait
python3 - $W <<'P'
import sys,os,io,zipfile,tarfile,glob,subprocess,shutil
W=sys.argv[1]; from PIL import Image
i=W+"/image/in/"
for m in ("RGB","RGBA","L","LA","P","1","I;16"):
    im=Image.linear_gradient("L").resize((40,30)); im=im.convert(m) if m!="I;16" else im.convert("I").convert("I;16"); b=io.BytesIO(); im.save(b,"PNG"); open(i+"p"+m.replace(";",""),"wb").write(b"\1"+b.getvalue())
open(i+"s1","w").write('0<svg width="48" height="48" viewBox="0 0 24 24"><defs><linearGradient id="a" x1="0" x2="1"><stop offset="0" stop-color="#f00"/><stop offset="1" style="stop-color:#00f;stop-opacity:.5"/></linearGradient></defs><g transform="translate(1 2) rotate(20) scale(1.5,1)"><path fill="url(#a)" stroke="red" stroke-width="2" stroke-dasharray="3 1" d="M1 1h9v9q2 3 4 1t5 5A3 3 0 0 1 9 9c1 2 3 4 5 6s1 1 2 2z"/><circle cx="5" cy="5" r="3"/><rect x="1" y="2" width="9" height="4" rx="1"/><polygon points="1,1 5,5 3,9"/></g></svg>')
d=W+"/tree"; shutil.rmtree(d,ignore_errors=True); os.makedirs(d+"/T/48/places"); open(d+"/T/index.theme","w").write("[Icon Theme]\nName=T\nDirectories=48/places\n[48/places]\nSize=48\n"); open(d+"/T/48/places/folder.png","wb").write(open(i+"pRGBA","rb").read()[1:]); open(d+"/T/a.txt","w").write("hello "*3000)
if not os.path.lexists(d+"/T/48/places/user-home.png"): os.symlink("folder.png",d+"/T/48/places/user-home.png")
o=W+"/stream/in/"
for x in ("","gz","bz2","xz"):
    with tarfile.open(o+"t"+x,"w:"+x) as t: t.add(d+"/T","T")
with zipfile.ZipFile(o+"z","w",zipfile.ZIP_DEFLATED) as z:
    for r,_,fs in os.walk(d):
        for f in fs: z.write(r+"/"+f,os.path.relpath(r+"/"+f,d))
P
for f in $(find ~/Zorro/tools ~/Amiga -name "*.lh[az]" -size -60k -not -path "*/fuzz/*" 2>/dev/null | head -20); do cp $f $W/lha/in/; done
J=${2:-8}
for p in lha image stream; do ( cd $W/$p; mkdir -p c; ./f -max_total_time=$1 -rss_limit_mb=3000 -timeout=20 -max_len=60000 -fork=$((J/3+1)) -ignore_crashes=1 -ignore_timeouts=1 -ignore_ooms=1 c in > log 2>&1 ) & done; wait
for p in lha image stream; do echo "== $p: $(grep -E "^#" $W/$p/log | tail -1 | cut -c1-150)"; ls $W/$p | grep -E "^(crash|oom|timeout|leak)" | wc -l; grep -hE "SUMMARY|runtime error" $W/$p/log | sort | uniq -c | sort -rn | head -12; done
