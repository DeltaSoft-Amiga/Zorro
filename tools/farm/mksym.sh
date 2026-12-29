#!/bin/bash
# the helpers inside the test Amiga
G="$HOME/opt/amiga/bin/m68k-amigaos-gcc -O2 -mcrt=nix20"; D=$(cd $(dirname "$0"); pwd)
$G -o $D/zagent $D/zagent.c; $G -o $D/zwatch $D/zwatch.c; $G -o $D/zprof $D/../bench/zprof.c
${G% -mcrt*} -m68020 -noixemul -s -o $D/zapp $D/zapp.c -lamiga
${G% -mcrt*} -m68020 -noixemul -Wno-pointer-sign -s -o $D/zclip $D/zclip.c -lamiga
${G% -mcrt*} -m68020 -noixemul -Wno-pointer-sign -s -o $D/zwin $D/zwin.c -lamiga
${G% -mcrt*} -m68020 -noixemul -Wno-pointer-sign -w -s -o $D/zfield $D/zfield.c -lamiga
# mksym.sh: build/sym/<program>: the same programs with the names of all functions
cd "$(dirname "$0")/../.."; CC=~/opt/amiga/bin/m68k-amigaos-gcc; F="-O2 -m68020 -noixemul -fomit-frame-pointer -w -Isrc -DNO_ASM -g"
mkdir -p build/sym/o; rm -f build/sym/o/*
sed -n 's/^SRCS := //p' Makefile | tr ' ' '\n' | xargs -P16 -I{} python3 tools/farm/symcc.py $CC ${F/ -g/} src/{} build/sym/o/{}.o
$CC $F -o build/sym/Zorro $(sed -n 's/^SRCS := //p' Makefile | tr ' ' '\n' | sed 's|.*|build/sym/o/&.o|') -lamiga -lm &
$CC $F -DSF_ALONE -c -o build/sym/o/sfalone.o src/strfield.c
for x in ZorroMeter:src/meter/zmeter.c ZorroNet:src/net/zorronet.c; do
  (python3 tools/farm/symcc.py $CC ${F/ -g/} ${x#*:} build/sym/o/${x%%:*}.o && $CC $F -o build/sym/${x%%:*} build/sym/o/${x%%:*}.o $([ ${x%%:*} = ZorroNet ] && echo build/sym/o/sfalone.o) -lamiga -lm) &
done; wait
~/opt/amiga/bin/m68k-amigaos-size build/sym/Zorro Zorro build/sym/ZorroMeter ZorroMeter build/sym/ZorroNet ZorroNet | cut -f1,2,6
