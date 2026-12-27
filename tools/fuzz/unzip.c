/* unzip.c ARCHIVE [OUT] - every entry of a .zip through src/unzip.c; found as Zorro does it, by where the packed bytes start */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "unzip.h"
static long rd(void *h, long pos, void *b, long n) { return fseek(h, pos, SEEK_SET) ? -1 : (long)fread(b, 1, n, h); }
static int wr(void *h, const unsigned char *b, long n) { return !h || (long)fwrite(b, 1, n, h) == n; }
static unsigned long l2(unsigned char *p) { return p[0] | p[1] << 8; }
static unsigned long l4(unsigned char *p) { return l2(p) | l2(p + 2) << 16; }
int main(int c, char **v)
{
    FILE *f = fopen(v[1], "rb"), *o = c > 2 ? fopen(v[2], "wb") : 0;
    ZipDir d; ZipEntry e; long at, n = 0, bad = 0, size;
    fseek(f, 0, SEEK_END); size = ftell(f);
    if (!zip_open(rd, f, size, &d)) { puts("no archive"); return 1; }
    for (at = 0; at + 46 <= d.len && d.dir[at] == 'P'; at += 46 + l2(d.dir + at + 28) + l2(d.dir + at + 30) + l2(d.dir + at + 32)) {
        unsigned char b[30]; long pos = l4(d.dir + at + 42) + d.base; const char *r = "not found";
        n++;
        if (rd(f, pos, b, 30) == 30 && zip_find(rd, f, &d, pos + 30 + l2(b + 26) + l2(b + 28), l4(d.dir + at + 20), l4(d.dir + at + 24), &e))
            r = zip_unpack(rd, f, &e, wr, o);
        if (r) { bad++; if (c > 3) puts(r); }
    }
    zip_close(&d); printf("%ld entries, %ld bad\n", n, bad); if (o) fclose(o); return bad != 0;
}
