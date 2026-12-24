/*
 * unlha - reads .lha archives (-lh0-, -lh4- to -lh7-; header levels 0 to 2)
 * Plain C, no Amiga calls: the tests run it on Linux too.
 */
#ifndef UNLHA_H
#define UNLHA_H

typedef struct {
    char name[256];             /* with its folders, '/' between them */
    char method[6];
    unsigned long csize, osize; /* packed, unpacked */
    unsigned short crc;         /* of the unpacked file */
    long data;                  /* where the packed bytes start */
    long next;                  /* the next header */
} LhaEntry;

/* n bytes at the position pos of the archive: how many came */
typedef long (*LhaRead)(void *h, long pos, void *buf, long n);
/* unpacked bytes: 0 stops */
typedef int (*LhaWrite)(void *h, const unsigned char *buf, long n);

/* the entry at pos: 1, 0 at the end, -1 when it is damaged */
int lha_entry(LhaRead rd, void *h, long pos, LhaEntry *e);
/* unpacks e: 0 = fine, or what is wrong */
const char *lha_unpack(LhaRead rd, void *h, const LhaEntry *e, LhaWrite wr, void *wh);

unsigned short lha_crc(unsigned short crc, const unsigned char *p, long n);

#endif
