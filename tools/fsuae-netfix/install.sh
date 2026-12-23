#!/bin/sh
# Faster Amiga downloads in FS-UAE 3.2.35 on Linux (see fsuae-netfix.c).
#   install.sh          for this user: the library, and menu entries that use it
#   install.sh remove   takes them away again
# FS-UAE itself is not changed. Start FS-UAE (Launcher) from the menu after it.
set -e
cd "$(dirname "$0")"
LIB="$HOME/.local/lib/fsuae-netfix.so"
APPS="$HOME/.local/share/applications"
MARK="X-Zorro-NetFix=true"
if [ "$1" = remove ]; then
    for n in fs-uae fs-uae-launcher; do
        if grep -qs "^$MARK" "$APPS/$n.desktop"; then rm "$APPS/$n.desktop"; fi
    done
    rm -f "$LIB"
    echo "removed"
    exit 0
fi
mkdir -p "$HOME/.local/lib" "$APPS"
gcc -O2 -Wall -shared -fPIC -o "$LIB.new" fsuae-netfix.c -ldl
mv "$LIB.new" "$LIB"
for n in fs-uae fs-uae-launcher; do
    src="/usr/share/applications/$n.desktop"
    dst="$APPS/$n.desktop"
    [ -f "$src" ] || continue
    if [ -f "$dst" ] && ! grep -q "^$MARK" "$dst"; then
        echo "$dst is your own: left alone"
        continue
    fi
    sed -e "s#^Exec=#Exec=env LD_PRELOAD=$LIB #" -e "/^\[Desktop Entry\]/a $MARK" "$src" > "$dst"
done
echo "installed: $LIB"
