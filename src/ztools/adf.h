/*
 * An empty AmigaDOS floppy disk, block by block, as Format QUICK leaves it (without boot code: it does not start an
 * Amiga). Plain C, so that the same code is checked on the PC too (tests/adf_test.c).
 *
 * Block 0-1 the boot block with the kind of file system, the root block in the middle, its bitmap right after it; all
 * the others are empty.
 */
#ifndef ZT_ADF_H
#define ZT_ADF_H

#define ADF_BLOCK 512
#define ADF_DD    1760          /* blocks of 880 KB, 1.76 MB */
#define ADF_HD    3520

static void adf_long(unsigned char *b, unsigned long v)
{
    b[0] = v >> 24; b[1] = v >> 16; b[2] = v >> 8; b[3] = v;
}

/* the longs of a block must add up to 0 */
static void adf_sum(unsigned char *b, int at)
{
    unsigned long s = 0;
    int i;
    adf_long(b + at, 0);
    for (i = 0; i < ADF_BLOCK; i += 4)
        s += ((unsigned long)b[i] << 24) | ((unsigned long)b[i + 1] << 16) | ((unsigned long)b[i + 2] << 8) | b[i + 3];
    adf_long(b + at, (0 - s) & 0xFFFFFFFFUL);
}

static int adf_name_ok(const char *s)
{
    int n = 0;
    for (; s[n]; n++)
        if ((unsigned char)s[n] < 32 || s[n] == ':' || s[n] == '/' || (unsigned char)s[n] == 127)
            return 0;
    return n >= 1 && n <= 30 && s[0] != ' ' && s[n - 1] != ' ';
}

/* block no of an empty disk of so many blocks; ffs: 0 OFS, 1 FFS; date: days since 1978, minutes, 1/50 seconds */
static void adf_block(unsigned char *b, unsigned long no, unsigned long blocks, int ffs, const char *name, const unsigned long *date)
{
    unsigned long root = blocks / 2, i;
    for (i = 0; i < ADF_BLOCK; i++)
        b[i] = 0;
    if (no == 0) {
        b[0] = 'D'; b[1] = 'O'; b[2] = 'S'; b[3] = ffs ? 1 : 0;
        adf_long(b + 8, root);
    } else if (no == root) {
        adf_long(b, 2);                         /* T_HEADER */
        adf_long(b + 12, 72);                   /* the size of its hash table */
        adf_long(b + 312, 0xFFFFFFFFUL);        /* the bitmap is right */
        adf_long(b + 316, root + 1);
        for (i = 0; i < 3; i++) {
            adf_long(b + 420 + 4 * i, date[i]); /* the root drawer changed, the disk changed, was made */
            adf_long(b + 472 + 4 * i, date[i]);
            adf_long(b + 484 + 4 * i, date[i]);
        }
        for (i = 0; name[i] && i < 30; i++)
            b[433 + i] = name[i];
        b[432] = i;
        adf_long(b + 508, 1);                   /* ST_ROOT */
        adf_sum(b, 20);
    } else if (no == root + 1) {                /* one bit for each block from 2 on, 1: free */
        for (i = 2; i < blocks; i++)
            if (i != root && i != root + 1) {
                unsigned long k = i - 2;
                b[4 + (k >> 5) * 4 + 3 - ((k & 31) >> 3)] |= 1 << (k & 7);
            }
        adf_sum(b, 0);
    }
}

#endif
