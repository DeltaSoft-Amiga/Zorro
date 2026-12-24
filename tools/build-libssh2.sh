#!/bin/sh
# Build libssh2 for AmigaOS 3.x/68k with the AmiSSL backend -> build/libssh2.a
# usage: tools/build-libssh2.sh [CPU]   (default 68020)
set -e
CPU=${1:-68020}
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SSH=${LIBSSH2_SRC:-$HOME/Amiga/third_party/libssh2-1.11.1}
SSL=${AMISSL_SDK:-$HOME/Amiga/third_party/amissl-sdk/AmiSSL/Developer}
CC=${CC:-$HOME/opt/amiga/bin/m68k-amigaos-gcc}
AR=${AR:-$HOME/opt/amiga/bin/m68k-amigaos-ar}
OUT=$ROOT/build/ssh2
mkdir -p $OUT
SRCS="global session misc transport channel sftp kex userauth userauth_kbd_packet
      hostkey crypt mac comp packet keepalive knownhost crypto pem version
      bcrypt_pbkdf blowfish chacha cipher-chachapoly poly1305 agent"
cd $SSH/src                             # so __FILE__ is only the name
for s in $SRCS; do
  $CC -O2 -m$CPU -noixemul -fomit-frame-pointer -w -DHAVE_CONFIG_H -DLIBSSH2_LIBRARY \
      -I$ROOT/third_party/libssh2 -I$SSH/include -I$SSH/src -I$SSL/include \
      -c $s.c -o $OUT/$s.o
done
rm -f $ROOT/build/libssh2.a
$AR rcs $ROOT/build/libssh2.a $OUT/*.o
echo "libssh2.a: $(stat -c %s $ROOT/build/libssh2.a) bytes"
