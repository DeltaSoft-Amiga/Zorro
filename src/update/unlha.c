/* unlha.c - see unlha.h */
#include <stdlib.h>
#include <string.h>
#include "unlha.h"

static unsigned short crctab[256];

unsigned short lha_crc(unsigned short crc, const unsigned char *p, long n)
{
    if (!crctab[255]) {              /* the last one: another process may be filling it now */
        int i, k;
        for (i = 0; i < 256; i++) {
            unsigned short c = i;
            for (k = 0; k < 8; k++)
                c = c & 1 ? (c >> 1) ^ 0xa001 : c >> 1;
            crctab[i] = c;
        }
    }
    while (n-- > 0)
        crc = crctab[(crc ^ *p++) & 255] ^ (crc >> 8);
    return crc;
}

static unsigned long le16(const unsigned char *p) { return p[0] | (unsigned long)p[1] << 8; }
static unsigned long le32(const unsigned char *p) { return le16(p) | le16(p + 2) << 16; }

int lha_entry(LhaRead rd, void *h, long pos, LhaEntry *e)
{
    unsigned char b[260], x[256];
    char file[256], dir[256];
    long n = rd(h, pos, b, sizeof(b)), at;
    unsigned long ext, skip = 0, len;
    int level;

    if (n <= 0 || b[0] == 0)
        return 0;
    if (n < 24 || b[2] != '-' || b[3] != 'l' || b[4] != 'h' || b[6] != '-')
        return -1;
    memset(e, 0, sizeof(*e));
    memcpy(e->method, b + 2, 5);
    e->csize = le32(b + 7);
    e->osize = le32(b + 11);
    level = b[20];
    file[0] = dir[0] = 0;
    if (level <= 1) {
        long hs = b[0] + 2, i;
        unsigned char sum = 0;
        if (hs > n || hs < 24 + b[21])
            return -1;
        for (i = 2; i < hs; i++)
            sum += b[i];
        if (sum != b[1])
            return -1;
        memcpy(file, b + 22, b[21]);
        file[b[21]] = 0;                /* Amiga: a comment may follow a 0 */
        e->crc = le16(b + 22 + b[21]);
        at = pos + hs;
        ext = 0;
        if (level == 1) {
            if (hs < 27 + b[21])
                return -1;
            ext = le16(b + hs - 2);
        }
    } else if (level == 2) {
        if (n < 26)
            return -1;
        e->crc = le16(b + 21);
        ext = le16(b + 24);
        at = pos + 26;
    } else
        return -1;
    while (ext) {
        if (ext < 3 || (skip += ext) > 65535)
            return -1;
        len = ext - 3;
        if (len > sizeof(x) - 1) {      /* nothing we want is as long */
            if (rd(h, at + ext - 2, x, 2) != 2)
                return -1;
            at += ext;
            ext = le16(x);
            continue;
        }
        if (rd(h, at, b, ext) != (long)ext)
            return -1;
        if (b[0] == 1) {
            memcpy(file, b + 1, len);
            file[len] = 0;
        } else if (b[0] == 2) {
            memcpy(dir, b + 1, len);
            dir[len] = 0;
        }
        at += ext;
        ext = le16(b + ext - 2);
    }
    if (level == 1) {
        if (skip > e->csize)
            return -1;
        e->csize -= skip;               /* it counts the extensions too */
    } else if (level == 2) {
        rd(h, pos, x, 2);
        at = pos + le16(x);
    }
    for (len = 0; dir[len]; len++)
        if ((unsigned char)dir[len] == 0xff || dir[len] == '\\')
            dir[len] = '/';
    if (len && dir[len - 1] == '/')
        dir[--len] = 0;
    if (len + strlen(file) + 2 > sizeof(e->name))
        return -1;
    if (len) {
        strcpy(e->name, dir);
        strcat(e->name, "/");
    }
    strcat(e->name, file);
    for (len = 0; e->name[len]; len++)
        if (e->name[len] == '\\')
            e->name[len] = '/';
    if (e->csize > 0x7fffffffUL - at)
        return -1;
    e->data = at;
    e->next = at + e->csize;
    return 1;
}

/* ------------------------------------------------------------------ */
/* -lh5-: Huffman codes for bytes and lengths, and for distances       */

#define NC   510                /* 256 bytes, lengths 3 to 256 */
#define NT   19
#define NPM  17
#define CBITS 11                /* found by table; longer codes bit by bit */
#define PBITS 8
#define INBUF 4096

typedef struct {
    unsigned short *tab;
    int bits, n;
    unsigned short first[17], count[17], off[17], sorted[NC];
} Code;

typedef struct {
    LhaRead rd; void *h;
    long pos, left;             /* packed bytes not read yet */
    unsigned char in[INBUF];
    int ip, in_n;
    unsigned int acc;           /* the next bits, from the top */
    int have;
    int over;                   /* asked for more than there is */
    Code c, t, p;
    unsigned short ctab[1 << CBITS], ttab[1 << PBITS], ptab[1 << PBITS];
    unsigned char win[65536];
} St;

static void fill(St *s)                 /* 16 bits or more, nearly always two bytes at a time */
{
    while (s->have <= 16 && s->in_n - s->ip >= 2) {
#ifdef __mc68020__
        unsigned int w = *(unsigned short *)(s->in + s->ip);
#else
        unsigned int w = s->in[s->ip] << 8 | s->in[s->ip + 1];
#endif
        s->ip += 2;
        s->acc |= w << (16 - s->have);
        s->have += 16;
    }
    while (s->have <= 16) {
        unsigned long v = 0;
        if (s->ip >= s->in_n) {
            long n = s->left > INBUF ? INBUF : s->left;
            s->ip = s->in_n = 0;
            if (n > 0 && (n = s->rd(s->h, s->pos, s->in, n)) > 0) {
                s->in_n = n;
                s->pos += n;
                s->left -= n;
            }
        }
        if (s->ip < s->in_n)
            v = s->in[s->ip++];
        else
            s->over++;
        s->acc |= (unsigned int)v << (24 - s->have);
        s->have += 8;
    }
}

static unsigned bits(St *s, int n)      /* n: 0 to 16 */
{
    unsigned v;
    if (!n)
        return 0;
    if (s->have < n)
        fill(s);
    v = s->acc >> (32 - n);
    s->acc <<= n;
    s->have -= n;
    return v;
}

/* the codes of these lengths; 0 when they are no complete set */
static int make(Code *c, const unsigned char *len, int n, int tbits)
{
    unsigned long code = 0;
    int i, k, o = 0;
    unsigned short nxt[17];
    memset(c->count, 0, sizeof(c->count));
    c->bits = tbits;
    c->n = n;
    for (i = 0; i < n; i++)
        c->count[len[i]]++;
    c->count[0] = 0;
    for (k = 1; k <= 16; k++) {
        code <<= 1;
        c->first[k] = code;
        c->off[k] = nxt[k] = o;
        o += c->count[k];
        code += c->count[k];
        if (code > 1UL << k)
            return 0;
    }
    if (code != 65536UL)
        return 0;
    memset(c->tab, 0, sizeof(unsigned short) << tbits);
    for (i = 0; i < n; i++)
        if ((k = len[i])) {
            int idx = nxt[k]++;
            c->sorted[idx] = i;
            if (k <= tbits) {
                unsigned a = (unsigned)(c->first[k] + idx - c->off[k]) << (tbits - k);
                unsigned m = 1U << (tbits - k);
                while (m--)
                    c->tab[a++] = i << 5 | k;
            }
        }
    return 1;
}

/* only one value: it takes no bits */
static void single(Code *c, int v, int tbits)
{
    int i;
    c->bits = tbits;
    for (i = 0; i < 1 << tbits; i++)
        c->tab[i] = v << 5;
}

static int sym(St *s, Code *c)          /* -1: no such code */
{
    unsigned e, v;
    int k;
    if (s->have < 16)
        fill(s);
    e = c->tab[s->acc >> (32 - c->bits)];
    if (e || c->bits == 0) {
        k = e & 31;
        s->acc <<= k;
        s->have -= k;
        return e >> 5;
    }
    if (c->n == 0)                      /* the single value 0 */
        return 0;
    v = s->acc >> 16;
    for (k = c->bits + 1; k <= 16; k++) {
        unsigned d = (v >> (16 - k)) - c->first[k];
        if ((v >> (16 - k)) >= c->first[k] && d < c->count[k]) {
            s->acc <<= k;
            s->have -= k;
            return c->sorted[c->off[k] + d];
        }
    }
    return -1;
}

/* the lengths of the length codes (special 3), or of the distances (-1) */
static int read_pt(St *s, Code *c, int max, int nbit, int special)
{
    unsigned char len[32];
    int n = bits(s, nbit), i = 0;
    memset(len, 0, sizeof(len));
    if (n == 0) {
        int v = bits(s, nbit);
        c->n = 0;
        if (v >= max)
            return 0;
        single(c, v, PBITS);
        return 1;
    }
    if (n > max)
        return 0;
    while (i < n) {
        int l = bits(s, 3);
        if (l == 7)
            while (bits(s, 1)) {
                if (++l > 16)
                    return 0;
            }
        len[i++] = l;
        if (i == special) {
            int z = bits(s, 2);
            while (z-- > 0 && i < max)
                len[i++] = 0;
        }
    }
    return make(c, len, max, PBITS);
}

static int read_c(St *s)
{
    unsigned char len[NC];
    int n = bits(s, 9), i = 0;
    memset(len, 0, sizeof(len));
    if (n == 0) {
        int v = bits(s, 9);
        s->c.n = 0;
        if (v >= NC)
            return 0;
        single(&s->c, v, CBITS);
        return 1;
    }
    if (n > NC)
        return 0;
    while (i < n) {
        int c = sym(s, &s->t);
        if (c < 0)
            return 0;
        if (c <= 2) {
            int z = c == 0 ? 1 : c == 1 ? (int)bits(s, 4) + 3 : (int)bits(s, 9) + 20;
            if (i + z > n)
                return 0;
            i += z;                     /* they are 0 already */
        } else
            len[i++] = c - 2;
        if (s->over > 8)
            return 0;
    }
    return make(&s->c, len, NC, CBITS);
}

static const char bad[] = "the archive is damaged";

const char *lha_unpack(LhaRead rd, void *h, const LhaEntry *e, LhaWrite wr, void *wh)
{
    unsigned long out = 0;
    unsigned w = 0, wsize, from = 0;
    unsigned short crc = 0;
    const char *err = NULL;
    int np, pb, block = 0;
    St *s;

    if (!(s = malloc(sizeof(*s))))
        return "not enough memory";
    memset(s, 0, sizeof(*s) - sizeof(s->win));
    s->rd = rd; s->h = h;
    s->pos = e->data; s->left = e->csize;
    s->c.tab = s->ctab; s->t.tab = s->ttab; s->p.tab = s->ptab;

    if (!strcmp(e->method, "-lh0-")) {
        if (e->csize != e->osize)
            err = bad;
        while (!err && out < e->osize) {
            long n = e->osize - out > sizeof(s->win) ? (long)sizeof(s->win) : (long)(e->osize - out);
            if (rd(h, e->data + out, s->win, n) != n)
                err = bad;
            else {
                crc = lha_crc(crc, s->win, n);
                if (!wr(wh, s->win, n))
                    err = "stopped";
                out += n;
            }
        }
        goto done;
    }
    switch (e->method[0] == '-' && e->method[1] == 'l' && e->method[2] == 'h' ? e->method[3] : 0) {
    case '4': wsize = 4096;  np = 14; pb = 4; break;
    case '5': wsize = 8192;  np = 14; pb = 4; break;
    case '6': wsize = 32768; np = 16; pb = 5; break;
    case '7': wsize = 65536; np = 17; pb = 5; break;
    default:
        err = "packed in a way that is not known here";
        goto done;
    }
    memset(s->win, ' ', wsize);
    while (out < e->osize) {
        int c;
        if (!block) {
            block = bits(s, 16);
            if (!block || !read_pt(s, &s->t, NT, 5, 3) || !read_c(s) || !read_pt(s, &s->p, np, pb, -1)) {
                err = bad;
                break;
            }
        }
        block--;
        if ((c = sym(s, &s->c)) < 0 || s->over > 4) {
            err = bad;
            break;
        }
        if (c < 256) {
            s->win[w++] = c;
            out++;
        } else {
            int len = c - 253, d = sym(s, &s->p);
            unsigned src;
            if (d < 0 || out + len > e->osize) {
                err = bad;
                break;
            }
            if (d > 1)
                d = (1 << (d - 1)) + bits(s, d - 1);
            src = (w - d - 1) & (wsize - 1);
            out += len;
            if (w + len < wsize && src + len <= wsize) {        /* nearly always */
                unsigned char *to = s->win + w, *of = s->win + src;
                w += len;
                do
                    *to++ = *of++;
                while (--len);
                continue;
            }
            while (len--) {
                s->win[w++] = s->win[src];
                src = (src + 1) & (wsize - 1);
                if (w == wsize) {       /* full: out with it */
                    crc = lha_crc(crc, s->win + from, w - from);
                    if (!wr(wh, s->win + from, w - from))
                        err = "stopped";
                    w = from = 0;
                }
            }
            if (err)
                break;
            continue;
        }
        if (w == wsize) {
            crc = lha_crc(crc, s->win + from, w - from);
            if (!wr(wh, s->win + from, w - from)) {
                err = "stopped";
                break;
            }
            w = from = 0;
        }
    }
    if (!err && w > from) {
        crc = lha_crc(crc, s->win + from, w - from);
        if (!wr(wh, s->win + from, w - from))
            err = "stopped";
    }
done:
    free(s);
    if (!err && crc != e->crc)
        err = bad;
    return err;
}
