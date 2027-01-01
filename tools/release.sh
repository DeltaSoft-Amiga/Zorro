#!/bin/sh
# release.sh - build release/Zorro-<version>.lha: the program, the manual,
# the installer and the icon themes. The theme .info files and the LhA
# archive are made inside the Zorro-Test emulator (it must be running, see
# ~/Amiga/tools/amictl.py), as only icon.library and C:LhA write them right.
set -e
cd "$(dirname "$0")/.."
V=$(sed -n 's/^#define ZORRO_VERSION *"\(.*\)"/\1/p' src/zorro.h)
PY="$HOME/Amiga/tools/venv/bin/python"
AMIRUN=${AMIRUN:-$HOME/Amiga/tools/amirun.sh}      # with ZT_WORK: another test Amiga
W=${ZT_WORK:-$HOME/FS-UAE/Zorro-Test/Work}
THEMES="Adwaita Mint-Y Papirus"
SIZE=48

make clean >/dev/null && make >/dev/null
mkdir -p release
# the converted themes and their licences are kept in TD: another computer
# needs only that folder, not the Linux themes
TD=${THEMES_SRC:-$HOME/Amiga/third_party/themes}
mkdir -p $TD
for t in $THEMES; do
    [ -f $TD/$t-$SIZE.ztb ] || $PY -I tools/mktheme.py $t $SIZE $TD/$t-$SIZE.ztb >/dev/null
    [ -f $TD/$t-16.ztb ] || $PY -I tools/mktheme.py $t 16 $TD/$t-16.ztb >/dev/null
    [ -f $TD/$t.license ] || {
        pkg=$(dpkg -S /usr/share/icons/$t/index.theme | cut -d: -f1)
        { echo "The $t icon theme, converted for Zorro (${SIZE}x${SIZE} and 16x16, 256 colours) from"
          echo "the Linux package $pkg. Its licence:"; echo
          cat /usr/share/doc/$pkg/copyright; } > $TD/$t.license; }
done

P=$W/pkg/Zorro-$V
rm -rf $W/pkg && mkdir -p $P/Themes
cp dist/Zorro.info $P/ZorroMeter.info
cp dist/Zorro.info $P/ZorroNet.info
cp dist/Zorro.info $P/ZorroTheme.info
cp dist/Zorro.info $P/ZorroUpdate.info
cp dist/Zorro.info $P/ZorroClip.info
for t in ZorroDisk ZorroHistory ZorroShot ZorroKeys ZorroReport; do cp dist/Zorro.info $P/$t.info; done
cp Zorro Zorro.sftp Zorro.smb Zorro.text Zorro.tools ZorroMeter ZorroNet ZorroTheme ZorroUpdate ZorroClip ZorroDisk ZorroHistory ZorroShot ZorroKeys ZorroReport dist/Zorro.info dist/Zorro.guide dist/Zorro.guide.info dist/Install-Zorro \
   dist/Install-Zorro.info dist/Zorro-Startup.info $P/
cp dist/Install-on-CaffeineOS dist/Install-on-CaffeineOS.info $P/; cp -r dist/caffeine $P/CaffeineOS
mkdir -p $P/C && cp C/* $P/C/          # the z-commands
# the libraries in Zorro.sftp and Zorro.smb, and their licences
mkdir -p $P/Licences
cp LICENSE $P/Licences/Zorro.txt
{ echo "Zorro.sftp contains libssh2 1.11.1 (https://libssh2.org) for SFTP. Its licence:"; echo
  cat ${LIBSSH2_SRC:-$HOME/Amiga/third_party/libssh2-1.11.1}/COPYING; } > $P/Licences/libssh2.txt
{ echo "Zorro.smb contains libsmb2 7.0.0 (https://github.com/sahlberg/libsmb2) for SMB,"
  echo "under the GNU Lesser General Public License 2.1 below. Zorro changes two"
  echo "things in it: guest logins are not signed, and the date of a file can be"
  echo "set; the changes are guest-nosign, guest-tree and write-time.patch in"
  echo "third_party/libsmb2 of Zorro's source:"; echo
  cat third_party/libsmb2/guest-nosign.patch third_party/libsmb2/guest-tree.patch third_party/libsmb2/write-time.patch; echo
  cat ${LIBSMB2_SRC:-$HOME/Amiga/third_party/libsmb2-7.0.0}/LICENCE-LGPL-2.1.txt; } > $P/Licences/libsmb2.txt
# Extras: the software of others that Zorro uses and may be passed on. The
# archives are as they were on Aminet (util/libs/AmiSSL-v5-OS3.lha and
# util/arc/ZIP232.lha), kept in EXTRAS_SRC; LhA and XAD have no licence for it.
E=${EXTRAS_SRC:-$HOME/Amiga/third_party/extras}
X=build/extras
rm -rf $X && mkdir -p $X/ssl $X/zip $P/Extras/Zip
(cd $X/ssl && lha xqf $E/AmiSSL-v5-OS3.lha)
(cd $X/zip && lha xqf $E/ZIP232.lha)
cp -r $X/ssl/AmiSSL $P/Extras/AmiSSL
# MUI, which Tachyon needs: its licence wants the whole archive, unchanged, with all its documentation and examples
# (https://github.com/amiga-mui/muidev/releases/tag/MUI-5.0-20210831)
echo "8a869a037db465828dbe42fa7854114121280ed2691afa61fe53a25bf427a847  $E/MUI-5.0-20210831-os3.lha" | sha256sum -c --quiet
mkdir -p $X/mui && (cd $X/mui && lha xqf $E/MUI-5.0-20210831-os3.lha)
cp -r $X/mui $P/Extras/MUI
{ echo "Extras/MUI is MUI 5.0-20210831, the Magic User Interface, complete and unchanged"
  echo "(https://github.com/amiga-mui/muidev). It is shareware, and not a part of Zorro."
  echo "(c) Copyright 1992-2006, Stefan Stuntz"
  echo "(c) Copyright 2006-2020, Thore Boeckelmann & Jens Maus"
  echo "Its licence, from MUI/Docs/English/MUI.guide:"; echo
  sed -n '/^@Node "POL_DISCLAIMER"/,/^@EndNode/p; /^@Node "POL_LICENSE"/,/^@EndNode/p' $X/mui/MUI/Docs/English/MUI.guide | grep -v '^@'; } > $P/Licences/MUI.txt
# Tachyon, the web browser: the drawer that tools/paquete_zorro.sh of our fork makes (Tachyon and Tachyon.info), kept
# in EXTRAS_SRC/tachyon
[ -f $E/tachyon/Tachyon/Tachyon ] || { echo "no $E/tachyon/Tachyon (tools/paquete_zorro.sh of tachyon-zorro)" >&2; exit 1; }
cp -r $E/tachyon/Tachyon $E/tachyon/Tachyon.info $P/Extras/
{ echo "Extras/Tachyon is the web browser Tachyon by Francisco Antonio Tapias Bravo"
  echo "(FreeMEM, https://github.com/FreeMEM/tachyon), changed by DeltaSoft-Amiga:"
  echo "https://github.com/DeltaSoft-Amiga/tachyon-zorro has the source. It is not a"
  echo "part of Zorro. The licences of what is inside it are in its drawer Licencias."
  echo "Its licence:"; echo; cat $E/tachyon/Tachyon/Licencias/Tachyon; } > $P/Licences/Tachyon.txt
# AmiPart, unchanged; its .lha has no drawer in it (https://github.com/ChuckyGang/AmiPart/releases/tag/v1.0)
echo "1e01b36ffe8591a7a1513f69434eaa800a5a8ef0bdeca5208b77e617bf100cd6  $E/AmiPart-1.0-20261207.lha" | sha256sum -c --quiet
mkdir -p $P/Extras/AmiPart && (cd $P/Extras/AmiPart && lha xqf $E/AmiPart-1.0-20261207.lha)
{ echo "Extras/AmiPart is AmiPart 1.0 by John Hertell, unchanged"
  echo "(https://github.com/ChuckyGang/AmiPart). It is not a part of Zorro."
  echo "Its README.md has its licence:"; echo; sed -n '/MIT License/,$p' $P/Extras/AmiPart/README.md; echo
  echo "The file system pfs3aio in it has this one:"; echo; cat $P/Extras/AmiPart/pfs3aio-LICENSE.txt; } > $P/Licences/AmiPart.txt
cp dist/Start-AmiSSL dist/Start-MUI $P/Extras/
cp $X/zip/ZIP232/Zip $X/zip/ZIP232/DOCS/MANUAL $P/Extras/Zip/
cp $X/zip/ZIP232/DOCS/LICENSE $P/Extras/Zip/LICENSE
{ echo "Extras/Zip is Zip 2.32 by Info-ZIP, unchanged (Aminet util/arc/ZIP232.lha)."
  echo "Its licence:"; echo; cat $X/zip/ZIP232/DOCS/LICENSE; } > $P/Licences/Zip.txt
{ echo "Extras/AmiSSL is AmiSSL 5 (https://github.com/jens-maus/amissl), unchanged"
  echo "(Aminet util/libs/AmiSSL-v5-OS3.lha). It is not a part of Zorro."; echo
  sed -n '/^AmiSSL v1 *Copyright/,/hyc@highlandsun/p' $X/ssl/AmiSSL/Doc/AmiSSL.doc; echo
  cat /usr/share/common-licenses/Apache-2.0; } > $P/Licences/AmiSSL.txt
# the letters of all alphabets (utext.c, and Tachyon's src_c/letras.c), kept in EXTRAS_SRC/fonts: the ones with
# numbers from 80 on are the big Asian ones, which the installer asks for
[ -f $E/fonts/60-DejaVuSans.ttf ] && [ -f $E/fonts/LICENCES.txt ] || { echo "no fonts in $E/fonts" >&2; exit 1; }
mkdir -p $P/Extras/Fonts $P/Extras/Fonts-Asian
cp $E/fonts/[1-7]*.ttf $P/Extras/Fonts/; for f in $E/fonts/*.ttf; do n=${f##*/}; [ ${#n} -le 30 ] || { echo "$n: an Amiga disk keeps only 30 characters" >&2; exit 1; }; done; cp $E/fonts/[89]*.ttf $P/Extras/Fonts-Asian/
cp $E/fonts/LICENCES.txt $P/Licences/Fonts.txt
# the libraries in ZorroTheme
for l in zlib:LICENSE xz:COPYING bzip2:LICENSE nanosvg:LICENSE.txt; do
    { echo "ZorroTheme contains ${l%%:*} (see src/ztheme/ext/README.md in Zorro's source"
      echo "for what Zorro changed in it). Its licence:"; echo
      cat src/ztheme/ext/${l%%:*}/${l#*:}; } > $P/Licences/ZorroTheme-${l%%:*}.txt
done
cp tools/amiga/zmktheme $W/zmktheme
cmds=""
# the parts that ZorroUpdate offers (update/parts.txt), each a package of its own; tools/catalogue.py signs the list of
# them afterwards, on the computer that has the key
PARTS=""
for a in $(sed -n 's#^part .* ../release/\([^ ]*\)\.lha .*#\1#p' update/parts.txt); do
    D=$W/pkg/parts/$a; mkdir -p $D; PARTS="$PARTS $a"
    case $a in
    Tachyon-*) cp -r $E/tachyon/Tachyon $E/tachyon/Tachyon.info $D/; mkdir $D/C; cp C/zweb $D/C/;;
    *)  cp $E/fonts/LICENCES.txt $D/
        for f in $(awk -v a="$a.lha" '$1 == "part" { on = index($0, "/" a " ") } on && $1 == "file" { print $2 }' update/parts.txt); do cp $E/fonts/$f $D/; done;;
    esac
    cmds="$cmds|CD Work:pkg/parts/$a|Delete >NIL: Work:$a.lha|C:LhA -r -a -q a Work:$a.lha #?|C:LhA -q t Work:$a.lha"
done
for t in $THEMES; do
    cp $TD/$t-$SIZE.ztb $TD/$t-16.ztb $W/pkg/
    cp $TD/$t.license $P/Themes/$t.license
    cmds="$cmds|Work:zmktheme Work:pkg/$t-$SIZE.ztb Work:pkg/Zorro-$V/Themes/$t|Work:zmktheme Work:pkg/$t-16.ztb Work:pkg/Zorro-$V/Themes/$t/16"
done
IFS='|'
AMIRUN_TIMEOUT=900 $AMIRUN $cmds 'Delete >NIL: Work:pkg/#?.ztb' 'CD Work:pkg' \
    "Delete >NIL: Work:Zorro-$V.lha Work:Zorro-$V-small.lha" \
    "C:LhA -r -a -q a Work:Zorro-$V.lha Zorro-$V" "C:LhA -q t Work:Zorro-$V.lha" \
    "Delete >NIL: Zorro-$V/Extras ALL" "Delete >NIL: Zorro-$V/Licences/AmiSSL.txt Zorro-$V/Licences/Zip.txt Zorro-$V/Licences/MUI.txt Zorro-$V/Licences/AmiPart.txt Zorro-$V/Licences/Tachyon.txt Zorro-$V/Licences/Fonts.txt" \
    "C:LhA -r -a -q a Work:Zorro-$V-small.lha Zorro-$V" "C:LhA -q t Work:Zorro-$V-small.lha"
unset IFS
# every icon of the themes must be there: 27 of each size
for f in Zorro-$V.lha Zorro-$V-small.lha; do
    n=$(lha lq $W/$f | grep -c 'Themes/.*\.info')
    [ "$n" = 162 ] || { echo "$f has $n theme icons, not 162: run it again" >&2; exit 1; }
done
cp $W/Zorro-$V.lha $W/Zorro-$V-small.lha release/       # small: without Extras
for a in $PARTS; do cp $W/$a.lha release/; done
ls -l release/Zorro-$V*.lha $(for a in $PARTS; do echo release/$a.lha; done)
