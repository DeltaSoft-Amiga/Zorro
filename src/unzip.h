/*
 * unzip - unpacks files of .zip archives (stored and deflated)
 * Plain C, no Amiga calls: tools/fuzz/unzip.py runs it on Linux.
 */
#ifndef UNZIP_H
#define UNZIP_H

#include "update/unlha.h"               /* LhaRead, LhaWrite */

typedef struct {
    unsigned char *dir;                 /* the archive's directory */
    long len, at, base;                 /* at: after the last one found; base: what is in front of the archive */
} ZipDir;

typedef struct {
    int method;
    unsigned long crc, csize, osize;
    long data;                          /* where the packed bytes start */
} ZipEntry;

/* the directory of an archive of size bytes; 0: not one for us */
int zip_open(LhaRead rd, void *h, long size, ZipDir *d);
void zip_close(ZipDir *d);
/* the entry whose packed bytes start at data; 0: there is none, or it is packed in a way not known here */
int zip_find(LhaRead rd, void *h, ZipDir *d, long data, unsigned long csize, unsigned long osize, ZipEntry *e);
/* unpacks e: 0 = fine, or what is wrong */
const char *zip_unpack(LhaRead rd, void *h, const ZipEntry *e, LhaWrite wr, void *wh);

#endif
