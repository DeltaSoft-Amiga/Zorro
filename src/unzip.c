/* unzip.c - see unzip.h */
#ifdef __amigaos__
#include <exec/memory.h>
#include <proto/exec.h>
#define malloc(n) AllocVec(n, MEMF_ANY)
#define free(p) FreeVec(p)
#else
#include <stdlib.h>
#endif
#include <string.h>
#include "unzip.h"

static unsigned long le16(const unsigned char *p) { return p[0] | (unsigned long)p[1] << 8; }
static unsigned long le32(const unsigned char *p) { return le16(p) | le16(p + 2) << 16; }

/* ------------------------------------------------------------------ */
/* the directory                                                       */

#define DIR_MAX (4L << 20)

int zip_open(LhaRead rd, void *h, long size, ZipDir *d)
{
    unsigned char b[1024 + 22];
    long pos, n, i;
    memset(d, 0, sizeof(*d));
    /* the end record: at the end, or a comment follows it */
    for (pos = size - 22; pos >= 0 && pos > size - 22 - 65536 - 1024; pos -= 1024) {
        long from = pos >= 1023 ? pos - 1023 : 0;
        n = pos + 22 - from;
        if (rd(h, from, b, n) != n)
            return 0;
        for (i = n - 22; i >= 0; i--)
            if (b[i] == 'P' && b[i + 1] == 'K' && b[i + 2] == 5 && b[i + 3] == 6 &&
                from + i + 22 + (long)le16(b + i + 20) <= size) {
                unsigned long len = le32(b + i + 12), off = le32(b + i + 16);
                long end = from + i;
                if (le16(b + i + 4) || le16(b + i + 6) || !len || len > DIR_MAX || len > (unsigned long)end ||
                    off > (unsigned long)end - len)     /* in parts, or bigger than 4 GB */
                    return 0;
                if (!(d->dir = malloc(len)))
                    return 0;
                d->len = len;
                d->base = end - len - off;
                if (rd(h, end - len, d->dir, len) == (long)len)
                    return 1;
                zip_close(d);
                return 0;
            }
    }
    return 0;
}

void zip_close(ZipDir *d)
{
    if (d->dir)
        free(d->dir);
    d->dir = 0;
}

int zip_next(const ZipDir *d, long *at, char *name, long len, int *latin, unsigned long *csize, unsigned long *osize)
{
    const unsigned char *p = d->dir + *at;
    long nl, n;
    if (!d->dir || *at + 46 > d->len || p[0] != 'P' || p[1] != 'K' || p[2] != 1 || p[3] != 2)
        return 0;
    nl = le16(p + 28);
    if (*at + 46 + nl > d->len)
        return 0;
    for (n = 0; n < nl && n < len - 1; n++)
        name[n] = p[46 + n] ? p[46 + n] : '?';
    name[n] = 0;
    *latin = !(le16(p + 8) & 0x800);
    *csize = le32(p + 20);
    *osize = le32(p + 24);
    *at += 46 + nl + le16(p + 30) + le16(p + 32);
    return 1;
}

int zip_find(LhaRead rd, void *h, ZipDir *d, long data, unsigned long csize, unsigned long osize, ZipEntry *e)
{
    int round;
    long at = d->at, end = d->len;
    if (!d->dir)
        return 0;
    /* mostly the one after the last one */
    for (round = 0; round < 2; round++) {
        while (at + 46 <= end) {
            const unsigned char *p = d->dir + at;
            unsigned long off, nl;
            if (p[0] != 'P' || p[1] != 'K' || p[2] != 1 || p[3] != 2)
                break;
            nl = le16(p + 28);
            at += 46 + nl + le16(p + 30) + le16(p + 32);
            off = le32(p + 42);
            /* the packed bytes come after its own header, that has the name and extras */
            if (le32(p + 20) == csize && le32(p + 24) == osize && off < 0x7FFFFFFFUL - d->base &&
                (long)off + d->base + 30 + (long)nl <= data && data - (long)off - d->base <= 30 + 65535 + 65535) {
                unsigned char b[30];
                long pos = off + d->base;
                if (rd(h, pos, b, 30) != 30 || b[0] != 'P' || b[1] != 'K' || b[2] != 3 || b[3] != 4 ||
                    pos + 30 + (long)le16(b + 26) + (long)le16(b + 28) != data)
                    continue;
                e->method = le16(p + 10);
                if ((le16(p + 8) & 0x2061) || (e->method != 0 && e->method != 8) || (!e->method && csize != osize))
                    return 0;           /* with a password, patches, another method */
                e->crc = le32(p + 16);
                e->csize = csize;
                e->osize = osize;
                e->data = data;
                d->at = at;
                return 1;
            }
        }
        if (!d->at)
            break;
        end = d->at < d->len ? d->at : d->len;
        at = 0;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* inflate                                                             */

#define WIN  32768L
#define IN   8192
#define LBITS 9
#define DBITS 7

typedef struct {
    unsigned short fast[1 << LBITS];    /* symbol << 4 | length of the code; 0: a longer one */
    unsigned short count[16], symbol[288];
    int bits;                           /* of fast */
} Tab;

typedef struct {
    LhaRead rd;
    LhaWrite wr;
    void *h, *wh;
    long pos, left;                     /* packed bytes not read yet */
    unsigned long out, osize;           /* unpacked, and how many it should be */
    unsigned long b;                    /* bits, the next one lowest */
    int n, over;                        /* how many; bytes asked for after the end */
    const unsigned char *ip, *ie;
    unsigned long crc;
    long w;                             /* place in win */
    Tab lit, dist;
    unsigned char in[IN], win[WIN];
} St;

static unsigned long crctab[256];

static unsigned long crc32(unsigned long c, const unsigned char *p, long n)
{
    if (!crctab[255]) {                 /* the last one: another process may be filling it now */
        int i, k;
        for (i = 0; i < 256; i++) {
            unsigned long x = i;
            for (k = 0; k < 8; k++)
                x = x & 1 ? (x >> 1) ^ 0xEDB88320UL : x >> 1;
            crctab[i] = x;
        }
    }
    while (n-- > 0)
        c = crctab[(c ^ *p++) & 255] ^ (c >> 8);
    return c;
}

static int more(St *s)                  /* the next packed byte; after the end zeros, but not for ever */
{
    long n = s->left < IN ? s->left : IN;
    if (n > 0 && (n = s->rd(s->h, s->pos, s->in, n)) > 0) {
        s->pos += n;
        s->left -= n;
        s->ip = s->in + 1;
        s->ie = s->in + n;
        return s->in[0];
    }
    s->left = 0;
    s->over++;
    return 0;
}

#define NEED(s, k) while ((s)->n < (k)) { \
        (s)->b |= (unsigned long)((s)->ip < (s)->ie ? *(s)->ip++ : more(s)) << (s)->n; (s)->n += 8; }
#define DROP(s, k) ((s)->b >>= (k), (s)->n -= (k))

static unsigned bits(St *s, int k)      /* 0 to 16 */
{
    unsigned v;
    NEED(s, k);
    v = s->b & ((1UL << k) - 1);
    DROP(s, k);
    return v;
}

/* the codes for these lengths: 0 = fine, 1 = some codes mean nothing, -1 = wrong */
static int make(Tab *t, const unsigned char *len, int n, int fbits)
{
    unsigned short offs[16], next[16];
    int i, k, left = 1;
    unsigned code = 0;
    memset(t->count, 0, sizeof(t->count));
    memset(t->fast, 0, sizeof(t->fast[0]) << fbits);
    t->bits = fbits;
    for (i = 0; i < n; i++)
        t->count[len[i]]++;
    t->count[0] = 0;
    offs[1] = 0;
    for (i = 1; i < 16; i++) {
        left = (left << 1) - t->count[i];
        if (left < 0)
            return -1;
        if (i < 15)
            offs[i + 1] = offs[i] + t->count[i];
        code = (code + (i > 1 ? t->count[i - 1] : 0)) << 1;
        next[i] = code;
    }
    for (i = 0; i < n; i++)
        if ((k = len[i])) {
            unsigned c = next[k]++, r = 0, j;
            t->symbol[offs[k]++] = i;
            if (k > fbits)
                continue;
            for (j = 0; j < (unsigned)k; j++, c >>= 1)
                r = r << 1 | (c & 1);
            for (; r < 1U << fbits; r += 1U << k)
                t->fast[r] = i << 4 | k;
        }
    return left > 0;
}

/* a code longer than the fast table; 15 bits are there */
static int slow(St *s, const Tab *t)
{
    unsigned long b = s->b;
    int k, code = 0, first = 0, index = 0;
    for (k = 1; k < 16; k++) {
        int c = t->count[k];
        code |= b & 1;
        b >>= 1;
        if (code - c < first) {
            DROP(s, k);
            return t->symbol[index + (code - first)];
        }
        index += c;
        first = (first + c) << 1;
        code <<= 1;
    }
    return -1;
}

static int sym(St *s, const Tab *t)
{
    unsigned e;
    NEED(s, 15);
    if ((e = t->fast[s->b & ((1U << t->bits) - 1)])) {
        DROP(s, e & 15);
        return e >> 4;
    }
    return slow(s, t);
}

static int flush(St *s)                 /* 0: it cannot be written */
{
    long n = s->w;
    s->w = 0;
    if (!n)
        return 1;
    s->crc = crc32(s->crc, s->win, n);
    return s->wr(s->wh, s->win, n);
}

static const char bad[] = "the archive is damaged", nowrite[] = "it cannot be written";

static const char *codes(St *s)
{
    static const unsigned short lbase[] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59,
                                            67, 83, 99, 115, 131, 163, 195, 227, 258 };
    static const unsigned char lext[] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
    static const unsigned short dbase[] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769,
                                            1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
    for (;;) {
        int c = sym(s, &s->lit), d;
        long len, from;
        if (c < 256) {
            if (c < 0 || s->over > 8 || s->out >= s->osize)
                return bad;
            s->out++;
            s->win[s->w] = c;
            if (++s->w == WIN && !flush(s))
                return nowrite;
            continue;
        }
        if (c == 256)
            return 0;
        if ((c -= 257) > 28)
            return bad;
        len = lbase[c] + (lext[c] ? bits(s, lext[c]) : 0);
        d = sym(s, &s->dist);
        if (d < 0 || d > 29 || s->over > 8)
            return bad;
        from = dbase[d] + (d > 3 ? bits(s, (d >> 1) - 1) : 0);
        if ((unsigned long)from > s->out || s->osize - s->out < (unsigned long)len)
            return bad;
        s->out += len;
        from = s->w - from;
        if (from < 0)
            from += WIN;
        while (len > 0) {
            long k = WIN - (from > s->w ? from : s->w);
            unsigned char *q = s->win + s->w;
            const unsigned char *p = s->win + from;
            if (k > len)
                k = len;
            len -= k;
            s->w += k;
            from += k;
            do *q++ = *p++; while (--k);
            if (from == WIN)
                from = 0;
            if (s->w == WIN && !flush(s))
                return nowrite;
        }
    }
}

static const char *stored(St *s)
{
    unsigned long n;
    DROP(s, s->n & 7);
    n = bits(s, 16);
    if ((bits(s, 16) ^ 0xFFFF) != n || n > s->osize - s->out)
        return bad;
    s->out += n;
    while (n > 0) {
        long k;
        if (s->n) {                     /* bytes already among the bits */
            s->win[s->w] = s->b;
            DROP(s, 8);
            k = 1;
        } else if (s->ip < s->ie) {
            k = s->ie - s->ip;
            if (k > (long)n) k = n;
            if (k > WIN - s->w) k = WIN - s->w;
            memcpy(s->win + s->w, s->ip, k);
            s->ip += k;
        } else {
            s->win[s->w] = more(s);
            k = 1;
        }
        if (s->over)
            return bad;
        s->w += k;
        n -= k;
        if (s->w == WIN && !flush(s))
            return nowrite;
    }
    return 0;
}

static const char *dynamic(St *s)
{
    static const unsigned char order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
    unsigned char len[320];
    int nl = bits(s, 5) + 257, nd = bits(s, 5) + 1, nc = bits(s, 4) + 4, i, c, r;
    if (nl > 286 || nd > 30)
        return bad;
    memset(len, 0, 19);
    for (i = 0; i < nc; i++)
        len[order[i]] = bits(s, 3);
    if (make(&s->lit, len, 19, 7))
        return bad;
    for (i = 0; i < nl + nd; ) {
        if ((c = sym(s, &s->lit)) < 0 || s->over > 8)
            return bad;
        if (c < 16) {
            len[i++] = c;
            continue;
        }
        if (c == 16) {
            if (!i)
                return bad;
            c = len[i - 1];
            r = 3 + bits(s, 2);
        } else {
            r = c == 17 ? 3 + bits(s, 3) : 11 + bits(s, 7);
            c = 0;
        }
        if (i + r > nl + nd)
            return bad;
        while (r--)
            len[i++] = c;
    }
    if (!len[256])
        return bad;
    /* codes that mean nothing: only where there is a single one */
    r = make(&s->dist, len + nl, nd, DBITS);
    if (r < 0 || (r && s->dist.count[1] != 1 && s->dist.count[1]))
        return bad;
    r = make(&s->lit, len, nl, LBITS);
    return r < 0 || (r && s->lit.count[1] != 1) ? bad : codes(s);
}

static const char *fixed(St *s)
{
    unsigned char len[288];
    memset(len, 8, 144);
    memset(len + 144, 9, 112);
    memset(len + 256, 7, 24);
    memset(len + 280, 8, 8);
    make(&s->lit, len, 288, LBITS);
    memset(len, 5, 30);
    make(&s->dist, len, 30, DBITS);
    return codes(s);
}

const char *zip_unpack(LhaRead rd, void *h, const ZipEntry *e, LhaWrite wr, void *wh)
{
    const char *err = 0;
    St *s;
    int last = 0;
    if (!e->osize)
        return e->crc ? bad : 0;
    if (!(s = malloc(sizeof(*s))))
        return "not enough memory";
    s->rd = rd; s->h = h; s->wr = wr; s->wh = wh;
    s->pos = e->data; s->left = e->csize;
    s->out = 0; s->osize = e->osize;
    s->b = 0; s->n = s->over = 0;
    s->ip = s->ie = s->in;
    s->crc = 0xFFFFFFFFUL;
    s->w = 0;
    if (!e->method) {
        while (!err && s->left > 0) {
            long n = s->left < WIN ? s->left : WIN;
            if (rd(h, s->pos, s->win, n) != n)
                err = bad;
            else {
                s->pos += n;
                s->left -= n;
                s->out += n;
                s->w = n;
                if (!flush(s))
                    err = nowrite;
            }
        }
    } else
        while (!err && !last) {
            last = bits(s, 1);
            switch (bits(s, 2)) {
            case 0: err = stored(s); break;
            case 1: err = fixed(s); break;
            case 2: err = dynamic(s); break;
            default: err = bad;
            }
        }
    if (!err && !flush(s))
        err = nowrite;
    if (!err && (s->out != e->osize || (s->crc ^ 0xFFFFFFFFUL) != e->crc))
        err = bad;
    free(s);
    return err;
}
