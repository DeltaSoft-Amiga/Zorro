# Zorro - cross build with bebbo's amiga-gcc + NDK 3.2 (libnix)
PREFIX  ?= $(HOME)/opt/amiga
CC      := $(PREFIX)/bin/m68k-amigaos-gcc
VASM    := $(PREFIX)/bin/vasmm68k_mot
CPU     ?= 68020
CFLAGS  := $(EXTRA) -O2 -m$(CPU) -noixemul -fomit-frame-pointer -Wall -Wno-pointer-sign \
           -Wno-missing-braces -Isrc
# SFTP: libssh2 (tools/build-libssh2.sh) + AmiSSL SDK headers
LIBSSH2_SRC ?= $(HOME)/Amiga/third_party/libssh2-1.11.1
AMISSL_SDK  ?= $(HOME)/Amiga/third_party/amissl-sdk/AmiSSL/Developer
SSLFLAGS := -I$(LIBSSH2_SRC)/include -I$(AMISSL_SDK)/include
# SMB: libsmb2 (tools/build-libsmb2.sh)
LIBSMB2_SRC ?= $(HOME)/Amiga/third_party/libsmb2-7.0.0
SMBFLAGS := -I$(LIBSMB2_SRC)/include -I$(LIBSMB2_SRC)/include/amiga_os -Wno-unused-function
LDFLAGS := -noixemul -s
LIBS    := -lamiga
ASFLAGS := -Fhunk -m$(CPU) -quiet -I$(PREFIX)/m68k-amigaos/ndk-include

SRCS := main.c gui.c pane.c dir.c places.c icons.c icons16.c util.c arexx.c fileops.c preview.c archive.c net.c netmod.c grid.c prefs.c virt.c desktop.c wbpatch.c theme.c dnd.c flist.c deps.c ctxmenu.c tabs.c search.c openwith.c wallpaper.c session.c palette.c tabbar.c toolbar.c thumbs.c find.c keep.c login.c lha.c programs.c utext.c unzip.c strfield.c conn.c sshcfg.c layout.c guidetext.c
OBJS := $(addprefix build/,$(SRCS:.c=.o))
ASMS := $(wildcard src/asm/*.s)
AOBJS := $(patsubst src/asm/%.s,build/%.o,$(ASMS))
ifeq ($(ASMS),)
CFLAGS += -DNO_ASM
endif

TESTDIR := /Storage/FS-UAE/Zorro-Test/Work

ZTOOLS := ZorroDisk ZorroHistory ZorroShot ZorroKeys
ZCMDS := $(addprefix C/,zopen zsel zdel zps zdu zweb zreport)

all: Zorro Zorro.sftp Zorro.smb Zorro.text Zorro.tools ZorroMeter ZorroNet ZorroTheme ZorroUpdate ZorroClip ZorroReport $(ZTOOLS) $(ZCMDS)

# the z-commands: small Shell commands that work with Zorro
C/%: src/zcmd/%.c src/zcmd/zcmd.h src/webpaths.h
	@mkdir -p C
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS) $(LIBS)

C/zreport: src/zorro.h
# the same program next to Zorro, for its menus and for ZorroUpdate
ZorroReport: C/zreport
	cp C/zreport $@

Zorro: $(OBJS) $(AOBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(AOBJS) $(LDFLAGS) $(LIBS)
	@ls -l $@ | awk '{print "Zorro:", $$5, "bytes"}'

build/deps.o: src/webpaths.h

build/gui.o build/login.o build/palette.o build/rename.o: src/strfield.h
build/gui.o build/strfield.o: src/keylatin.h
build/strfield.o: src/cliptext.h

build/utext.o: src/utf8.h src/mod/modapi.h
build/archive.o build/unzip.o build/fileops.o: src/unzip.h
build/utdraw.o: third_party/stb/stb_truetype.h src/indic.h src/utf8.h
build/indic.o: src/indic.h
build/indic.o: CFLAGS += -Os
build/%.o: src/%.c src/zorro.h src/utext.h src/cmd.h src/fileops.h src/archive.h src/net.h src/icons16.h src/desktop.h src/wbpatch.h src/ctxmenu.h src/find.h src/progpaths.h src/webpaths.h | build
	$(CC) $(CFLAGS) -c -o $@ $<

# SFTP and SMB: files of their own, loaded when needed (src/mod/modapi.h)
build/netmod.o: src/mod/modapi.h src/mod/imp_sftp.h src/mod/imp_smb.h src/mod/imp_text.h src/mod/imp_tools.h

build/mod_%.o: src/mod/modmain.c src/mod/modapi.h src/mod/imp_%.h src/zorro.h src/net.h | build
	$(CC) $(CFLAGS) $(if $(filter sftp,$*),-DZMOD_SFTP) $(if $(filter text,$*),-DZMOD_TEXT) $(if $(filter tools,$*),-DZMOD_TOOLS $(TOOLVARS)) -DZMOD_IMPORTS='"imp_$*.h"' \
	  -DZMOD_NIMP=$$(grep -c '^[XDB](' src/mod/imp_$*.h) -c -o $@ $<

Zorro.sftp: build/mod_sftp.o build/sftp.o build/zssl.o build/libssh2.a
	$(CC) -nostdlib -nostartfiles -m$(CPU) -noixemul -s -o $@ $^ -lgcc
	@ls -l $@ | awk '{print "Zorro.sftp:", $$5, "bytes"}'

Zorro.smb: build/mod_smb.o build/smb.o build/libsmb2.a
	$(CC) -nostdlib -nostartfiles -m$(CPU) -noixemul -s -o $@ $^ -lgcc
	@ls -l $@ | awk '{print "Zorro.smb:", $$5, "bytes"}'

# four windows that are seldom opened. Zorro's variables are reached by their address (modmain.c)
TOOLVARS := $(foreach v,zscr zdri zcur zjob zwaiting zhold zheld zprefs ztheme,'-D$(v)=(*imp_$(v))')
TOOLOBJS := $(addprefix build/,rename.o sync.o wallwin.o themewin.o opswin.o connwin.o)
$(TOOLOBJS): CFLAGS += $(TOOLVARS)
Zorro.tools: build/mod_tools.o $(TOOLOBJS)
	$(CC) -nostdlib -nostartfiles -m$(CPU) -noixemul -s -o $@ $^ -lamiga -lgcc
	@ls -l $@ | awk '{print "Zorro.tools:", $$5, "bytes"}'

# the names in other alphabets
Zorro.text: build/mod_text.o build/utdraw.o build/indic.o
	$(CC) -nostdlib -nostartfiles -m$(CPU) -noixemul -s -o $@ $^ -lgcc -lm -lgcc
	@ls -l $@ | awk '{print "Zorro.text:", $$5, "bytes"}'

build/sftp.o build/zssl.o: CFLAGS += $(SSLFLAGS)

build/smb.o: CFLAGS += $(SMBFLAGS)

build/libssh2.a:
	CPU=$(CPU) tools/build-libssh2.sh $(CPU)

build/libsmb2.a: tools/build-libsmb2.sh
	CPU=$(CPU) tools/build-libsmb2.sh $(CPU)

ZorroMeter: src/meter/zmeter.c src/net/stack.h src/visinfo.h | build
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS) $(LIBS) -lm
	@ls -l $@ | awk '{print "ZorroMeter:", $$5, "bytes"}'

ZorroNet: src/net/zorronet.c src/strfield.c src/net/stack.h src/strfield.h src/cliptext.h src/keylatin.h | build
	$(CC) $(CFLAGS) -DSF_ALONE -o $@ $(filter %.c,$^) $(LDFLAGS) $(LIBS) -lm
	@ls -l $@ | awk '{print "ZorroNet:", $$5, "bytes"}'

# ZorroClip: a commodity, the clipboard on Ctrl in the text fields of all programs
ZorroClip: src/clip/zorroclip.c src/cliptext.h src/keylatin.h | build
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS) $(LIBS)
	@ls -l $@ | awk '{print "ZorroClip:", $$5, "bytes"}'

# the small tools (src/ztools)
$(ZTOOLS): src/ztools/zt.h src/zcmd/zcmd.h src/strfield.c src/strfield.h src/cliptext.h src/keylatin.h
ZorroDisk: src/ztools/zorrodisk.c src/ztools/hash.h
ZorroHistory: src/ztools/zorrohistory.c
ZorroShot: src/ztools/zorroshot.c src/ztools/png.h
ZorroKeys: src/ztools/zorrokeys.c
$(ZTOOLS):
	$(CC) $(CFLAGS) -DSF_ALONE -o $@ src/ztools/$(shell echo $@ | tr A-Z a-z).c src/strfield.c $(LDFLAGS) $(LIBS)
	@ls -l $@ | awk '{print "$@:", $$5, "bytes"}'

# ZorroUpdate: new versions from GitHub, over AmiSSL
ZorroUpdate: src/update/zupdate.c src/update/unlha.c src/update/catalogue.c src/update/ghlatest.c src/update/ghlatest.h src/update/unlha.h src/update/catalogue.h src/update/keys.h src/webpaths.h src/progpaths.h src/zcmd/zcmd.h | build
	$(CC) $(CFLAGS) $(SSLFLAGS) -o $@ $(filter %.c,$^) $(LDFLAGS) $(LIBS)
	@ls -l $@ | awk '{print "ZorroUpdate:", $$5, "bytes"}'

# ZorroTheme: Linux icon themes converted on the Amiga (zlib, xz-embedded,
# bzip2 and nanosvg in src/ztheme/ext, each with its licence)
ZT_EXT := src/ztheme/ext
ZT_SRC := src/ztheme/ztheme.c src/ztheme/stream.c src/ztheme/image.c \
          $(addprefix $(ZT_EXT)/zlib/,adler32.c crc32.c inffast.c inflate.c inftrees.c zutil.c) \
          $(addprefix $(ZT_EXT)/xz/,xz_crc32.c xz_crc64.c xz_dec_lzma2.c xz_dec_stream.c) \
          $(addprefix $(ZT_EXT)/bzip2/,bzlib.c decompress.c huffman.c randtable.c crctable.c)
ZT_OBJ := $(patsubst src/ztheme/%.c,build/zt/%.o,$(ZT_SRC))
ZT_FLAGS := -DBZ_NO_STDIO -DXZ_USE_CRC64 -DXZ_DEC_ANY_CHECK -DNO_GZCOMPRESS -I$(ZT_EXT)/zlib -I$(ZT_EXT)/xz

build/zt/ext/%.o: src/ztheme/ext/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(ZT_FLAGS) -w -c -o $@ $<

build/zt/%.o: src/ztheme/%.c src/ztheme/zt.h $(wildcard $(ZT_EXT)/nanosvg/*.h)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(ZT_FLAGS) -c -o $@ $<

ZorroTheme: $(ZT_OBJ)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS) $(LIBS) -lm
	@ls -l $@ | awk '{print "ZorroTheme:", $$5, "bytes"}'

build/%.o: src/asm/%.s | build
	$(VASM) $(ASFLAGS) -o $@ $<

build:
	mkdir -p build

src/icons16.c src/icons16.h: tools/mkicons.py
	$(HOME)/Amiga/tools/venv/bin/python -I tools/mkicons.py

test: Zorro
	cp Zorro Zorro.sftp Zorro.smb Zorro.text Zorro.tools $(TESTDIR)/

clean:
	rm -rf build Zorro Zorro.sftp Zorro.smb Zorro.text Zorro.tools ZorroMeter ZorroNet ZorroTheme ZorroUpdate ZorroClip ZorroReport $(ZTOOLS) C

.PHONY: all test clean
