#!/bin/sh
# make.sh ISO DEST : build a plain AmigaOS 3.2 test machine (DEST/SYS + config)
# from the AmigaOS 3.2 CD image, the way its Installer sets up an A1200.
# Needs 7z and xdftool (amitools). The only addition is a hook in
# S:User-Startup that runs Work:autorun (the test agent), if it exists.
set -e
ISO=$1; DEST=$2; HERE=$(cd "$(dirname "$0")" && pwd)
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
for d in Install3.2 Workbench3.2 DiskDoctor Locale Extras3.2 Classes3.2 Fonts Storage3.2 Backdrops3.2 GlowIcons3.2 ModulesA1200_3.2; do
  7z e -y -o"$W" "$ISO" "ADF/$d.adf" >/dev/null
  mkdir -p "$W/x/$d"; (cd "$W/x/$d" && xdftool "$W/$d.adf" unpack . >/dev/null)
done
rm -rf "$DEST/SYS"; python3 -I "$HERE/build_sys.py" "$W/x" "$DEST/SYS"
US=$(ls "$DEST/SYS/S" | grep -ix user-startup)
printf '\n; Zorro test hook (the only addition to a plain AmigaOS 3.2 install)\nIf EXISTS Work:autorun\n  Run >NIL: Execute Work:autorun\nEndIf\n' >> "$DEST/SYS/S/$US"
[ -e "$DEST/zorro-clean.fs-uae" ] || cp "$HERE/zorro-clean.fs-uae" "$DEST/"
echo "built $DEST/SYS"
