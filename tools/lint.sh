#!/bin/bash
# lint.sh - clang's analyzer over all sources, on a copy in which the inline assembler is taken out (its macros
# would only show the Amiga's registers); the calls of the libraries keep their prototypes
cd "$(dirname "$0")/.."; I=~/opt/amiga/m68k-amigaos; T=$(mktemp -d); trap 'rm -rf $T' EXIT; cp -r src $T/; cd $T
python3 - <<'P'
import re,glob
for f in glob.glob("src/**/*.[ch]",recursive=True):
    s=open(f,encoding="latin-1").read(); o=s
    s=re.sub(r"\b(__)?asm(__)?\s+(__)?volatile(__)?\s*\((?:[^;\"]|\"[^\"]*\")*\)\s*;",";",s)
    if f.endswith("xad_inline.h"): s=re.sub(r"\s*\\\n\s*LP\d(NR)?\([^\n]*","",re.sub(r"#define (xad\w+)\([^)]*\)",r"\n//",s))
    if s!=o: open(f,"w",encoding="latin-1").write(s)
P
D=$(for l in $(ls $I/ndk*/inline/*.h | xargs -n1 basename | sed 's/\.h//' | sort -u); do echo -n "-D_INLINE_${l^^}_H "; done)
one() { clang --target=i386-linux-gnu --analyze -ferror-limit=0 -Xclang -analyzer-output=text -Xclang -analyzer-config -Xclang max-nodes=600000 \
  -Xclang -analyzer-checker=core,unix,deadcode.DeadStores,security.ArrayBound,alpha.unix.cstring.OutOfBounds \
  -nostdinc -isystem $I/ndk-include -isystem $I/sys-include -isystem $I/libnix/include -isystem $(ls -d ~/opt/amiga/lib/gcc/m68k-amigaos/*/include | head -1) \
  -Isrc $D -DNO_ASM "-Dasm(x)=" "-D__asm(x)=" "-D__asm__(x)=" -D__amigaos__ -D__chip= -D__saveds= -D__regargs= -D__stdargs= -D__interrupt= \
  -fgnu89-inline -w -Wno-implicit-function-declaration -Wno-int-conversion -Wno-incompatible-pointer-types $1 > out.${1//\//_} 2>&1; }
export -f one; export I D
ls src/*.c src/zcmd/*.c src/meter/*.c src/net/*.c src/update/*.c src/ztheme/*.c | xargs -P 16 -I{} bash -c 'one {}'
cat out.*
