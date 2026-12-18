/* libssh2 configuration for AmigaOS 3.x (68k), AmiSSL backend, Zorro */
#ifndef LIBSSH2_CONFIG_H
#define LIBSSH2_CONFIG_H
#define HAVE_UNISTD_H 1
#define HAVE_INTTYPES_H 1
#define HAVE_SYS_TIME_H 1
#define HAVE_SELECT 1
#define HAVE_SNPRINTF 1
#define HAVE_STRTOLL 1
#define LIBSSH2_OPENSSL 1
#define LIBSSH2_NO_ZLIB 1
#define LIBSSH2_DH_GEX_NEW 1
#include "amiga_compat.h"
#endif
