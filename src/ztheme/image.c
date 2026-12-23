/*
 * ZorroTheme: pictures. PNG (all kinds, interlaced too) and SVG
 * (nanosvg) to RGBA; shrinking with an area average in whole numbers
 * (no FPU needed); 255 colours by median cut, edges blended with the
 * Workbench grey, as tools/mktheme.py does.
 */
#include <exec/types.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <math.h>
#include "zt.h"
#include "ext/zlib/zlib.h"

#define NANOSVG_IMPLEMENTATION
#define NANOSVGRAST_IMPLEMENTATION
#include "ext/nanosvg/nanosvg.h"
#include "ext/nanosvg/nanosvgrast.h"

#define MAXSIDE 1024

/* ------------------------------------------------------------------ */
/* PNG                                                                 */

static ULONG be32(const UBYTE *p) { return (ULONG)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

static int paeth(int a, int b, int c)
{
    int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
    return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

static BOOL unfilter(UBYTE *row, const UBYTE *prev, ULONG len, int bpp)
{
    int f = row[0];
    UBYTE *r = row + 1;
    ULONG i;
    switch (f) {
    case 0: break;
    case 1: for (i = bpp; i < len; i++) r[i] += r[i - bpp]; break;
    case 2: if (prev) for (i = 0; i < len; i++) r[i] += prev[i]; break;
    case 3:
        for (i = 0; i < len; i++)
            r[i] += ((i >= (ULONG)bpp ? r[i - bpp] : 0) + (prev ? prev[i] : 0)) >> 1;
        break;
    case 4:
        for (i = 0; i < len; i++)
            r[i] += paeth(i >= (ULONG)bpp ? r[i - bpp] : 0, prev ? prev[i] : 0,
                          (prev && i >= (ULONG)bpp) ? prev[i - bpp] : 0);
        break;
    default: return FALSE;
    }
    return TRUE;
}

/* one sample of a row (depth 1..16; 16 gives the high byte) */
static int sample(const UBYTE *r, ULONG idx, int depth)
{
    switch (depth) {
    case 8: return r[idx];
    case 16: return r[idx * 2];
    default: {
        ULONG bit = idx * depth;
        int v = (r[bit >> 3] >> (8 - depth - (bit & 7))) & ((1 << depth) - 1);
        return v;
    }
    }
}

UBYTE *png_decode(const UBYTE *d, ULONG len, int *pw, int *ph)
{
    static const int ax[7] = { 0, 4, 0, 2, 0, 1, 0 }, ay[7] = { 0, 0, 4, 0, 2, 0, 1 };
    static const int dx[7] = { 8, 8, 4, 4, 2, 2, 1 }, dy[7] = { 8, 8, 8, 4, 4, 2, 2 };
    ULONG w = 0, h = 0, pos = 8, idlen = 0, rawlen, i;
    int depth = 0, ctype = 0, lace = 0, ch, bpp, pass;
    UBYTE pal[256 * 4], *idat = NULL, *raw = NULL, *out = NULL, *p;
    BOOL trns = FALSE;
    UWORD tkey[3] = { 0xffff, 0xffff, 0xffff };
    z_stream z;

    if (len < 33 || memcmp(d, "\x89PNG\r\n\x1a\n", 8))
        return NULL;
    memset(pal, 255, sizeof(pal));
    /* the IDAT chunks, one after another */
    while (pos + 12 <= len) {
        ULONG n = be32(d + pos);
        const UBYTE *t = d + pos + 4, *c = d + pos + 8;
        if (n > len - pos - 12)
            break;
        if (!memcmp(t, "IHDR", 4) && n >= 13) {
            w = be32(c);
            h = be32(c + 4);
            depth = c[8];
            ctype = c[9];
            lace = c[12];
        } else if (!memcmp(t, "PLTE", 4)) {
            for (i = 0; i < n / 3 && i < 256; i++) {
                pal[i * 4] = c[i * 3];
                pal[i * 4 + 1] = c[i * 3 + 1];
                pal[i * 4 + 2] = c[i * 3 + 2];
            }
        } else if (!memcmp(t, "tRNS", 4)) {
            trns = TRUE;
            if (ctype == 3)
                for (i = 0; i < n && i < 256; i++)
                    pal[i * 4 + 3] = c[i];
            else if (ctype == 0 && n >= 2)
                tkey[0] = c[0] << 8 | c[1];
            else if (ctype == 2 && n >= 6)
                for (i = 0; i < 3; i++)
                    tkey[i] = c[i * 2] << 8 | c[i * 2 + 1];
        } else if (!memcmp(t, "IDAT", 4)) {
            UBYTE *ni = realloc(idat, idlen + n);
            if (!ni) {
                free(idat);
                return NULL;
            }
            idat = ni;
            memcpy(idat + idlen, c, n);
            idlen += n;
        } else if (!memcmp(t, "IEND", 4))
            break;
        pos += n + 12;
    }
    ch = ctype == 0 ? 1 : ctype == 2 ? 3 : ctype == 3 ? 1 : ctype == 4 ? 2 : ctype == 6 ? 4 : 0;
    if (!idat || !w || !h || w > MAXSIDE || h > MAXSIDE || !ch || lace > 1 ||
        !(depth == 1 || depth == 2 || depth == 4 || depth == 8 || depth == 16)) {
        free(idat);
        return NULL;
    }
    bpp = (ch * depth + 7) / 8;
    /* how much there is unpacked */
    rawlen = 0;
    for (pass = 0; pass < (lace ? 7 : 1); pass++) {
        ULONG pw = lace ? (w - ax[pass] + dx[pass] - 1) / dx[pass] : w;
        ULONG phh = lace ? (h - ay[pass] + dy[pass] - 1) / dy[pass] : h;
        if (pw && phh)
            rawlen += phh * (1 + (pw * ch * depth + 7) / 8);
    }
    if (!(raw = malloc(rawlen)) || !(out = calloc(w * h, 4))) {
        free(idat);
        free(raw);
        return NULL;
    }
    memset(&z, 0, sizeof(z));
    if (inflateInit(&z) != Z_OK) {
        free(idat);
        free(raw);
        free(out);
        return NULL;
    }
    z.next_in = idat;
    z.avail_in = idlen;
    z.next_out = raw;
    z.avail_out = rawlen;
    i = inflate(&z, Z_FINISH);
    inflateEnd(&z);
    free(idat);
    if (z.avail_out) {
        free(raw);
        free(out);
        return NULL;
    }
    p = raw;
    for (pass = 0; pass < (lace ? 7 : 1); pass++) {
        ULONG pw = lace ? (w - ax[pass] + dx[pass] - 1) / dx[pass] : w;
        ULONG phh = lace ? (h - ay[pass] + dy[pass] - 1) / dy[pass] : h;
        ULONG rl = (pw * ch * depth + 7) / 8, y, x;
        UBYTE *prev = NULL;
        if (!pw || !phh)
            continue;
        for (y = 0; y < phh; y++, prev = p + 1, p += rl + 1) {
            ULONG oy = lace ? ay[pass] + y * dy[pass] : y;
            if (!unfilter(p, prev, rl, bpp)) {
                free(raw);
                free(out);
                return NULL;
            }
            for (x = 0; x < pw; x++) {
                ULONG ox = lace ? ax[pass] + x * dx[pass] : x;
                UBYTE *o = out + (oy * w + ox) * 4;
                const UBYTE *r = p + 1;
                switch (ctype) {
                case 0: {
                    int v = sample(r, x, depth), g = depth == 16 ? v : v * 255 / ((1 << depth) - 1);
                    UWORD raw16 = depth == 16 ? (r[x * 2] << 8 | r[x * 2 + 1]) : v;
                    o[0] = o[1] = o[2] = g;
                    o[3] = trns && raw16 == tkey[0] ? 0 : 255;
                    break;
                }
                case 2:
                    o[0] = sample(r, x * 3, depth);
                    o[1] = sample(r, x * 3 + 1, depth);
                    o[2] = sample(r, x * 3 + 2, depth);
                    o[3] = 255;
                    if (trns) {
                        UWORD c0, c1, c2;
                        if (depth == 16) {
                            c0 = r[x * 6] << 8 | r[x * 6 + 1];
                            c1 = r[x * 6 + 2] << 8 | r[x * 6 + 3];
                            c2 = r[x * 6 + 4] << 8 | r[x * 6 + 5];
                        } else
                            c0 = o[0], c1 = o[1], c2 = o[2];
                        if (c0 == tkey[0] && c1 == tkey[1] && c2 == tkey[2])
                            o[3] = 0;
                    }
                    break;
                case 3: {
                    int v = sample(r, x, depth);
                    memcpy(o, pal + v * 4, 4);
                    break;
                }
                case 4:
                    o[0] = o[1] = o[2] = sample(r, x * 2, depth);
                    o[3] = sample(r, x * 2 + 1, depth);
                    break;
                case 6:
                    o[0] = sample(r, x * 4, depth);
                    o[1] = sample(r, x * 4 + 1, depth);
                    o[2] = sample(r, x * 4 + 2, depth);
                    o[3] = sample(r, x * 4 + 3, depth);
                    break;
                }
            }
        }
    }
    free(raw);
    *pw = w;
    *ph = h;
    return out;
}

/* ------------------------------------------------------------------ */
/* SVG                                                                 */

UBYTE *svg_render(const UBYTE *d, ULONG len, int size)
{
    char *txt = malloc(len + 1);
    NSVGimage *im;
    NSVGrasterizer *r;
    UBYTE *out = NULL;
    float sc, tx, ty;
    if (!txt)
        return NULL;
    memcpy(txt, d, len);
    txt[len] = 0;
    im = nsvgParse(txt, "px", 96.0f);
    free(txt);
    if (!im)
        return NULL;
    if (im->width > 0 && im->height > 0 && (out = calloc(size * size, 4)) && (r = nsvgCreateRasterizer())) {
        sc = (float)size / im->width;
        if ((float)size / im->height < sc)
            sc = (float)size / im->height;
        tx = (size - im->width * sc) / 2;
        ty = (size - im->height * sc) / 2;
        nsvgRasterize(r, im, tx, ty, sc, out, size, size, size * 4);
        nsvgDeleteRasterizer(r);
    }
    nsvgDelete(im);
    return out;
}

/* ------------------------------------------------------------------ */
/* size                                                                */

/* the source pixels under output pixel o, with weights in 1/4096 */
typedef struct { ULONG first, last, w0, wl; } Span;

static void span_of(ULONG n, ULONG nn, ULONG o, Span *sp)
{
    ULONG s0 = o * n * 4096 / nn, s1 = (o + 1) * n * 4096 / nn;
    sp->first = s0 >> 12;
    sp->last = (s1 - 1) >> 12;
    sp->w0 = 4096 - (s0 & 4095);        /* the first pixel's share */
    sp->wl = s1 - (sp->last << 12);     /* the last one's */
    if (sp->first == sp->last)
        sp->w0 = sp->wl = s1 - s0;
}

static ULONG weight(const Span *sp, ULONG i)
{
    return i == sp->first ? sp->w0 : i == sp->last ? sp->wl : 4096;
}

/* shrinking (nw <= w, nh <= h): the average of the area under each new
 * pixel, with premultiplied alpha; values x16 in between */
UBYTE *shrink(const UBYTE *src, int w, int h, int nw, int nh)
{
    UWORD *tmp = malloc((ULONG)nw * h * 4 * sizeof(UWORD));
    UBYTE *out = malloc((ULONG)nw * nh * 4);
    int x, y, c;
    if (!tmp || !out) {
        free(tmp);
        free(out);
        return NULL;
    }
    for (x = 0; x < nw; x++) {
        Span sp;
        ULONG tot = 0, i;
        span_of(w, nw, x, &sp);
        for (i = sp.first; i <= sp.last; i++)
            tot += weight(&sp, i);
        tot >>= 4;
        if (!tot)
            tot = 1;
        for (y = 0; y < h; y++) {
            ULONG acc[4] = { 0, 0, 0, 0 };
            for (i = sp.first; i <= sp.last; i++) {
                const UBYTE *p = src + (y * w + i) * 4;
                ULONG wt = weight(&sp, i);
                acc[0] += p[0] * p[3] / 255 * wt;
                acc[1] += p[1] * p[3] / 255 * wt;
                acc[2] += p[2] * p[3] / 255 * wt;
                acc[3] += p[3] * wt;
            }
            for (c = 0; c < 4; c++)
                tmp[(y * nw + x) * 4 + c] = acc[c] / tot;      /* 0..4080 */
        }
    }
    for (y = 0; y < nh; y++) {
        Span sp;
        ULONG tot = 0, i;
        span_of(h, nh, y, &sp);
        for (i = sp.first; i <= sp.last; i++)
            tot += weight(&sp, i) >> 4;
        if (!tot)
            tot = 1;
        for (x = 0; x < nw; x++) {
            ULONG acc[4] = { 0, 0, 0, 0 }, a;
            UBYTE *o = out + (y * nw + x) * 4;
            for (i = sp.first; i <= sp.last; i++) {
                ULONG wt = weight(&sp, i) >> 4;
                for (c = 0; c < 4; c++)
                    acc[c] += tmp[(i * nw + x) * 4 + c] * wt;
            }
            for (c = 0; c < 4; c++)
                acc[c] /= tot;                                  /* x16 */
            a = acc[3];
            o[3] = (a + 8) / 16 > 255 ? 255 : (a + 8) / 16;
            for (c = 0; c < 3; c++) {
                ULONG v = a ? acc[c] * 255 / a : 0;
                o[c] = v > 255 ? 255 : v;
            }
        }
    }
    free(tmp);
    return out;
}

/* size x size: shrunk to fit if bigger (never made bigger), centred */
UBYTE *fit(UBYTE *rgba, int w, int h, int size)
{
    UBYTE *s = rgba, *out;
    int nw = w, nh = h, y;
    if (w == size && h == size)
        return rgba;
    if (w > size || h > size) {
        if (w >= h) {
            nw = size;
            nh = (h * size + w / 2) / w;
        } else {
            nh = size;
            nw = (w * size + h / 2) / h;
        }
        if (nw < 1) nw = 1;
        if (nh < 1) nh = 1;
        if (!(s = shrink(rgba, w, h, nw, nh))) {
            free(rgba);
            return NULL;
        }
        free(rgba);
    }
    if (nw == size && nh == size)
        return s;
    if (!(out = calloc(size * size, 4))) {
        free(s);
        return NULL;
    }
    for (y = 0; y < nh; y++)
        memcpy(out + (((size - nh) / 2 + y) * size + (size - nw) / 2) * 4, s + y * nw * 4, nw * 4);
    free(s);
    return out;
}

/* the icon is in shades of one colour (the symbolic panel style) */
BOOL is_grey(const UBYTE *p, int n)
{
    ULONG sum = 0, cnt = 0;
    int i;
    for (i = 0; i < n; i++, p += 4)
        if (p[3] > 128) {
            int mx = p[0], mn = p[0];
            if (p[1] > mx) mx = p[1];
            if (p[2] > mx) mx = p[2];
            if (p[1] < mn) mn = p[1];
            if (p[2] < mn) mn = p[2];
            sum += mx - mn;
            cnt++;
        }
    return !cnt || sum < 25 * cnt;
}

/* ------------------------------------------------------------------ */
/* 256 colours                                                         */

typedef struct { ULONG key, n; } Col;     /* key = 0x00RRGGBB */
static Col *cols;
static int chan_sel;

static int cmp_key(const void *a, const void *b)
{
    ULONG x = ((const Col *)a)->key, y = ((const Col *)b)->key;
    return x < y ? -1 : x > y;
}

static int cmp_chan(const void *a, const void *b)
{
    int x = (((const Col *)a)->key >> chan_sel) & 255, y = (((const Col *)b)->key >> chan_sel) & 255;
    return x - y;
}

typedef struct { int s, e; } Box;

static int range(int s, int e, int *ch)
{
    int c, best = -1;
    for (c = 16; c >= 0; c -= 8) {
        int mn = 255, mx = 0, i;
        for (i = s; i < e; i++) {
            int v = (cols[i].key >> c) & 255;
            if (v < mn) mn = v;
            if (v > mx) mx = v;
        }
        if (mx - mn > best) {
            best = mx - mn;
            *ch = c;
        }
    }
    return best;
}

/* data: w*h indexes (0 = transparent); pal: 3 * the count; the count */
int to_indexed(const UBYTE *rgba, int w, int h, const UBYTE *matte, UBYTE *data, UBYTE *pal)
{
    int n = w * h, i, nc = 0, nb, b;
    ULONG *px = malloc(n * sizeof(ULONG));
    Box box[255];
    Col *map;
    if (!px || !(cols = malloc(n * sizeof(Col)))) {
        free(px);
        return 0;
    }
    for (i = 0; i < n; i++) {
        const UBYTE *p = rgba + i * 4;
        ULONG a = p[3], r, g, bl;
        if (a < 96) {
            px[i] = 0xffffffff;
            continue;
        }
        r = (p[0] * a + matte[0] * (255 - a)) / 255;
        g = (p[1] * a + matte[1] * (255 - a)) / 255;
        bl = (p[2] * a + matte[2] * (255 - a)) / 255;
        px[i] = r << 16 | g << 8 | bl;
        cols[nc].key = px[i];
        cols[nc++].n = 1;
    }
    /* the colours, each once, with how often */
    qsort(cols, nc, sizeof(Col), cmp_key);
    {
        int j = 0;
        for (i = 0; i < nc; i++)
            if (j && cols[j - 1].key == cols[i].key)
                cols[j - 1].n++;
            else
                cols[j++] = cols[i];
        nc = j;
    }
    /* median cut: the box with the widest range split at its median */
    nb = 0;
    if (nc) {
        box[0].s = 0;
        box[0].e = nc;
        nb = 1;
        while (nb < 255) {
            int bi = -1, br = 0, ch = 16, bch = 16;
            for (b = 0; b < nb; b++) {
                int r;
                if (box[b].e - box[b].s < 2)
                    continue;
                r = range(box[b].s, box[b].e, &ch);
                if (r > br) {
                    br = r;
                    bi = b;
                    bch = ch;
                }
            }
            if (bi < 0)
                break;
            {
                int s = box[bi].s, e = box[bi].e, m;
                ULONG tot = 0, half = 0;
                chan_sel = bch;
                qsort(cols + s, e - s, sizeof(Col), cmp_chan);
                for (i = s; i < e; i++)
                    tot += cols[i].n;
                for (m = s; m < e - 1; m++) {
                    half += cols[m].n;
                    if (half * 2 >= tot)
                        break;
                }
                m++;
                if (m >= e)
                    m = e - 1;
                box[nb].s = m;
                box[nb].e = e;
                box[bi].e = m;
                nb++;
            }
        }
    }
    /* each box: its average colour; colour -> index table */
    map = malloc((nc ? nc : 1) * sizeof(Col));
    if (!map) {
        free(px);
        free(cols);
        return 0;
    }
    pal[0] = pal[1] = pal[2] = 0;
    for (b = 0; b < nb; b++) {
        ULONG r = 0, g = 0, bl = 0, t = 0;
        for (i = box[b].s; i < box[b].e; i++) {
            r += ((cols[i].key >> 16) & 255) * cols[i].n;
            g += ((cols[i].key >> 8) & 255) * cols[i].n;
            bl += (cols[i].key & 255) * cols[i].n;
            t += cols[i].n;
            map[i].key = cols[i].key;
            map[i].n = b + 1;
        }
        pal[(b + 1) * 3] = (r + t / 2) / t;
        pal[(b + 1) * 3 + 1] = (g + t / 2) / t;
        pal[(b + 1) * 3 + 2] = (bl + t / 2) / t;
    }
    qsort(map, nc, sizeof(Col), cmp_key);
    for (i = 0; i < n; i++) {
        int lo = 0, hi = nc - 1;
        if (px[i] == 0xffffffff) {
            data[i] = 0;
            continue;
        }
        while (lo < hi) {
            int mid = (lo + hi) / 2;
            if (map[mid].key < px[i])
                lo = mid + 1;
            else
                hi = mid;
        }
        data[i] = map[lo].n;
    }
    free(map);
    free(px);
    free(cols);
    cols = NULL;
    return nb + 1;
}
