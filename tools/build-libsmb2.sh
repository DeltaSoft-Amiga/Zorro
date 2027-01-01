#!/bin/sh
# Build libsmb2 (SMB2/3 client) for AmigaOS 3.x/68k -> build/libsmb2.a
# usage: tools/build-libsmb2.sh [CPU]   (default 68020)
# Source: https://github.com/sahlberg/libsmb2 (LGPL 2.1), unpacked in LIBSMB2_SRC
set -e
CPU=${1:-68020}
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SMB=${LIBSMB2_SRC:-$HOME/Amiga/third_party/libsmb2-7.0.0}
CC=${CC:-$HOME/opt/amiga/bin/m68k-amigaos-gcc}
AR=${AR:-$HOME/opt/amiga/bin/m68k-amigaos-ar}
OUT=$ROOT/build/smb2
mkdir -p $OUT
SRCS="aes aes128ccm alloc errors init hmac hmac-md5 libsmb2 md4c md5 ntlmssp pdu sha1
      sha224-256 sha384-512 smb2-cmd-cancel smb2-cmd-close smb2-cmd-create smb2-cmd-echo
      smb2-cmd-error smb2-cmd-flush smb2-cmd-ioctl smb2-cmd-logoff smb2-cmd-negotiate
      smb2-cmd-query-directory smb2-cmd-query-info smb2-cmd-read smb2-cmd-session-setup
      smb2-cmd-set-info smb2-cmd-tree-connect smb2-cmd-tree-disconnect smb2-cmd-write
      smb2-data-file-info smb2-data-filesystem-info smb2-data-security-descriptor
      smb2-data-reparse-point smb2-share-enum smb3-seal smb2-signing socket sync
      timestamps unicode usha compat aes_reference asn1-ber smb2-cmd-lock
      smb2-cmd-notify-change smb2-cmd-oplock-break spnego-wrapper"
# Zorro's fixes to libsmb2 (third_party/libsmb2/*.patch), applied once
grep -q "Zorro: a guest" $SMB/lib/libsmb2.c ||
  patch -d $SMB -p1 < third_party/libsmb2/guest-nosign.patch || exit 1
grep -q "Zorro: nor its tree" $SMB/lib/libsmb2.c ||
  patch -d $SMB -p1 < third_party/libsmb2/guest-tree.patch || exit 1
grep -q "smb2_set_write_time" $SMB/lib/sync.c ||
  patch -d $SMB -p1 < third_party/libsmb2/write-time.patch || exit 1

cd $SMB/lib                              # so __FILE__ is only the name
for s in $SRCS; do
  # compat.c's stubs for programs without stdio clash with Zorro's stdio
  # (its poll() has a name of its own for the others: smb.c wraps it)
  X="-Dpoll=zsmb_poll"; [ $s = compat ] && X="-Ulibnix"
  $CC $X -O2 -m$CPU -noixemul -fno-common -fomit-frame-pointer -w \
      -include $ROOT/third_party/libsmb2/zsock.h \
      -I$SMB/lib -I$SMB/include -I$SMB/include/smb2 -I$SMB/include/amiga_os \
      -DHAVE_CONFIG_H "-D_U_=__attribute__((unused))" -DNEED_POLL -DNEED_GETADDRINFO \
      -DNEED_FREEADDRINFO -DNEED_GETLOGIN_R -DHAVE_LINGER -DHAVE_ADDRINFO -D__amigaos3__ \
      -Dfcntl=zsmb_fcntl -Dselect=zsmb_select \
      -c $s.c -o $OUT/$s.o
done
rm -f $ROOT/build/libsmb2.a
$AR rcs $ROOT/build/libsmb2.a $OUT/*.o
echo "libsmb2.a: $(stat -c %s $ROOT/build/libsmb2.a) bytes"
