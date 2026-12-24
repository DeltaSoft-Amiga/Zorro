/* Zorro - the parts for SFTP and SMB are files of their own (Zorro.sftp and
 * Zorro.smb, next to Zorro), loaded when a server is first opened: together
 * they are as big as half of Zorro. Each starts with a small header; what it
 * needs from Zorro (and from the C library, which must be the same one: one
 * malloc, one errno) it gets as a table of addresses. */
#ifndef ZORRO_MODAPI_H
#define ZORRO_MODAPI_H

#define ZMOD_MAGIC 0x5A4D4F44UL         /* "ZMOD" */
#define ZMOD_API   1                    /* with every change here or in the lists */

struct ZModImp {
    ULONG  size;                        /* of the table that follows */
    APTR   sys, dos, util;              /* library bases */
    const char *ctype;                  /* the C library's data */
    int   *err;
    APTR   fn[1];                       /* in the order of imp_sftp.h / imp_smb.h */
};

struct ZModHead {
    UWORD  code[2];                     /* moveq #20,d0; rts: started as a command */
    ULONG  magic, api;
    char   build[12];                   /* ZORRO_VERSION */
    APTR  *(*init)(const struct ZModImp *);     /* its functions, NULL: not this Zorro */
};

enum { ZX_OPEN, ZX_CLOSE, ZX_LIST, ZX_STAT, ZX_GET, ZX_PUT, ZX_OP, ZX_ERRTEXT, ZX_LOST,
       ZX_SSLCLOSE, ZX_COUNT };

#endif
