#!/bin/bash
# the helpers inside the test Amiga
G="$HOME/opt/amiga/bin/m68k-amigaos-gcc -O2 -mcrt=nix20"; D=$(cd $(dirname "$0"); pwd)
$G -o $D/zagent $D/zagent.c; $G -o $D/zwatch $D/zwatch.c
# mksym.sh: build/sym/<program>: the same programs with the names of all functions
cd "$(dirname "$0")/../.."; CC=~/opt/amiga/bin/m68k-amigaos-gcc; F="-O2 -m68020 -noixemul -fomit-frame-pointer -w -Isrc -DNO_ASM -g"
mkdir -p build/sym/o; rm -f build/sym/o/*
sed -n 's/^SRCS := //p' Makefile | tr ' ' '\n' | xargs -P16 -I{} $CC $F -c -o build/sym/o/{}.o src/{}
$CC $F -o build/sym/Zorro $(sed -n 's/^SRCS := //p' Makefile | tr ' ' '\n' | sed 's|.*|build/sym/o/&.o|') -lamiga -lm &
$CC $F -o build/sym/ZorroMeter src/meter/zmeter.c -lamiga -lm & $CC $F -o build/sym/ZorroNet src/net/zorronet.c -lamiga -lm & wait
~/opt/amiga/bin/m68k-amigaos-size build/sym/Zorro Zorro build/sym/ZorroMeter ZorroMeter build/sym/ZorroNet ZorroNet | cut -f1,2,6
