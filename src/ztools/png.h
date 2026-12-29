/* A picture to a PNG or an IFF ILBM file. Pixels: rows of 1 + bytes (the first is PNG's filter, 0), one byte a pixel with
 * a palette, or three */
typedef struct {
    UBYTE *p;
    ULONG w, h, stride;                 /* stride: with the filter byte */
    int   colours;                      /* 0: three bytes a pixel */
    int   depth;                        /* bits of a palette's number */
    UBYTE pal[256][3];
    UWORD ax, ay;                       /* the shape of a pixel */
} Pic;

static BPTR pf;
static BOOL pbad;
static ULONG pcrc_t[256], pcrc;
static UBYTE zb[8192];                  /* one IDAT */
static ULONG zn, zbits;
static int znb;

static UBYTE pb[4096];                  /* not yet written */
static LONG pn;

static void pflush(void)
{
    if (pn && !pbad && Write(pf, pb, pn) != pn)
        pbad = TRUE;
    pn = 0;
}

static void pwrite(const void *p, LONG n)
{
    if (pn + n > (LONG)sizeof(pb))
        pflush();
    if (n > (LONG)sizeof(pb)) {
        if (!pbad && Write(pf, (APTR)p, n) != n)
            pbad = TRUE;
        return;
    }
    memcpy(pb + pn, p, n);
    pn += n;
}

static void crc_of(const UBYTE *p, ULONG n)
{
    ULONG c = pcrc;
    while (n--)
        c = pcrc_t[(c ^ *p++) & 255] ^ c >> 8;
    pcrc = c;
}

static void chunk(const char *type, const void *p, ULONG n)
{
    ULONG v = n;
    pwrite(&v, 4);
    pwrite(type, 4);
    pcrc = ~0UL;
    crc_of((const UBYTE *)type, 4);
    if (n) {
        pwrite(p, n);
        crc_of(p, n);
    }
    v = ~pcrc;
    pwrite(&v, 4);
}

static void zbyte(UBYTE b)
{
    zb[zn++] = b;
    if (zn == sizeof(zb)) {
        chunk("IDAT", zb, zn);
        zn = 0;
    }
}

static void zput(ULONG v, int n)        /* the low bits first */
{
    zbits |= v << znb;
    znb += n;
    while (znb >= 8) {
        zbyte(zbits);
        zbits >>= 8;
        znb -= 8;
    }
}

static UWORD litcode[288];
static UBYTE litlen[288], distcode[30];

static ULONG turned(ULONG v, int n)
{
    ULONG r = 0;
    while (n--) {
        r = r << 1 | (v & 1);
        v >>= 1;
    }
    return r;
}

/* deflate with the fixed codes, and the last place with the same three bytes as the only guess */
static BOOL deflate_all(const UBYTE *p, ULONG n, BOOL (*go)(ULONG at, ULONG of))
{
    static const UWORD lbase[29] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258 };
    static const UBYTE lext[29] = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0 };
    static const UWORD dbase[30] = { 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577 };
    static const UBYTE dext[30] = { 0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13 };
    ULONG *last = AllocVec(8192 * sizeof(ULONG), MEMF_ANY | MEMF_CLEAR), i, a = 1, b = 0, said = 0;
    int k;
    if (!last)
        return FALSE;
    for (k = 0; k < 288; k++) {
        litlen[k] = k < 144 ? 8 : k < 256 ? 9 : k < 280 ? 7 : 8;
        litcode[k] = turned(k < 144 ? 0x30 + k : k < 256 ? 0x190 + k - 144 : k < 280 ? k - 256 : 0xC0 + k - 280, litlen[k]);
    }
    for (k = 0; k < 30; k++)
        distcode[k] = turned(k, 5);
    zn = zbits = znb = 0;
    zbyte(0x78);
    zbyte(0x01);
    zput(1, 1);                         /* the only block, fixed codes */
    zput(1, 2);
    for (i = 0; i < n; ) {
        ULONG m = 0, from = 0;
        if (i - said > 40000 || i < said) {
            said = i;
            if (go && !go(i, n)) {
                FreeVec(last);
                return FALSE;
            }
        }
        if (i + 3 <= n) {
            ULONG h = ((ULONG)p[i] << 10 ^ (ULONG)p[i + 1] << 5 ^ p[i + 2]) & 8191;
            from = last[h];             /* + 1 */
            last[h] = i + 1;
            if (from && i + 1 - from <= 32768) {
                const UBYTE *x = p + from - 1, *y = p + i;
                ULONG most = n - i > 258 ? 258 : n - i;
                while (m < most && x[m] == y[m]) m++;
            }
        }
        if (m >= 3) {
            ULONG d = i + 1 - from;
            for (k = 28; lbase[k] > m; k--) ;
            zput(litcode[257 + k], litlen[257 + k]);
            if (lext[k]) zput(m - lbase[k], lext[k]);
            for (k = 29; dbase[k] > d; k--) ;
            zput(distcode[k], 5);
            if (dext[k]) zput(d - dbase[k], dext[k]);
            i += m;
        } else {
            zput(litcode[p[i]], litlen[p[i]]);
            i++;
        }
    }
    zput(litcode[256], litlen[256]);
    if (znb)
        zput(0, 8 - znb);
    for (i = 0; i < n; ) {              /* Adler-32 */
        ULONG e = n - i > 3800 ? i + 3800 : n;
        for (; i < e; i++) {
            a += p[i];
            b += a;
        }
        a %= 65521;
        b %= 65521;
    }
    zbyte(b >> 8); zbyte(b); zbyte(a >> 8); zbyte(a);
    if (zn)
        chunk("IDAT", zb, zn);
    FreeVec(last);
    return TRUE;
}

static BOOL write_png(Pic *c, BPTR f, BOOL (*go)(ULONG, ULONG))
{
    struct { ULONG w, h; UBYTE depth, type, z, fi, il; } __attribute__((packed)) ih;
    struct { ULONG x, y; UBYTE unit; } __attribute__((packed)) ph;
    ULONG i, j, v;
    pf = f;
    pn = 0;
    pbad = FALSE;
    if (!pcrc_t[1])
        for (i = 0; i < 256; i++) {
            for (v = i, j = 0; j < 8; j++)
                v = v & 1 ? v >> 1 ^ 0xEDB88320 : v >> 1;
            pcrc_t[i] = v;
        }
    pwrite("\211PNG\r\n\032\n", 8);
    ih.w = c->w; ih.h = c->h; ih.depth = 8; ih.type = c->colours ? 3 : 2; ih.z = ih.fi = ih.il = 0;
    chunk("IHDR", &ih, 13);
    if (c->ax && c->ay && c->ax != c->ay) {
        ph.x = c->ay; ph.y = c->ax; ph.unit = 0;
        chunk("pHYs", &ph, 9);
    }
    if (c->colours)
        chunk("PLTE", c->pal, c->colours * 3);
    if (!deflate_all(c->p, c->stride * c->h, go))
        return FALSE;
    chunk("IEND", NULL, 0);
    pflush();
    return !pbad;
}

/* one row of a plane, ByteRun1 */
static ULONG run1(const UBYTE *s, ULONG n, UBYTE *d)
{
    ULONG o = 0, i = 0;
    while (i < n) {
        ULONG r = 1, k;
        while (i + r < n && r < 128 && s[i + r] == s[i]) r++;
        if (r >= 3) {
            d[o++] = 257 - r;
            d[o++] = s[i];
            i += r;
            continue;
        }
        for (k = i; k < n && k - i < 128 && !(k + 2 < n && s[k] == s[k + 1] && s[k] == s[k + 2]); k++) ;
        d[o++] = k - i - 1;
        while (i < k) d[o++] = s[i++];
    }
    return o;
}

static BOOL write_iff(Pic *c, BPTR f, BOOL (*go)(ULONG, ULONG))
{
    struct { UWORD w, h; WORD x, y; UBYTE planes, mask, comp, pad; UWORD tr; UBYTE ax, ay; WORD pw, ph; } bm;
    ULONG row = (c->w + 15) / 16 * 2, planes = c->colours ? c->depth : 24, y, body = 0, v, all;
    UBYTE *line = AllocVec(row, MEMF_ANY), *out = AllocVec(row * 2 + 8, MEMF_ANY);
    ULONG ax = c->ax ? c->ax : 1, ay = c->ay ? c->ay : 1;
    BOOL ok = line && out;
    pf = f;
    pn = 0;
    pbad = FALSE;
    while (ax > 255 || ay > 255) {
        ax = (ax + 1) >> 1;
        ay = (ay + 1) >> 1;
    }
    memset(&bm, 0, sizeof(bm));
    bm.w = bm.pw = c->w; bm.h = bm.ph = c->h; bm.planes = planes; bm.comp = 1; bm.ax = ax; bm.ay = ay;
    pwrite("FORM\0\0\0\0ILBMBMHD\0\0\0\024", 20);
    pwrite(&bm, 20);
    if (c->colours) {
        v = c->colours * 3;
        pwrite("CMAP", 4);
        pwrite(&v, 4);
        pwrite(c->pal, v + (v & 1));
    }
    pwrite("BODY\0\0\0\0", 8);
    for (y = 0; ok && y < c->h && !pbad; y++) {
        const UBYTE *s = c->p + y * c->stride + 1;
        ULONG b, x, n;
        if (go && !(y & 7) && !go(y, c->h))
            ok = FALSE;
        for (b = 0; b < planes; b++) {
            const UBYTE *q = c->colours ? s : s + b / 8;
            ULONG step = c->colours ? 1 : 3;
            UBYTE bit = 1 << (b & 7);
            memset(line, 0, row);
            for (x = 0; x < c->w; x++, q += step)
                if (*q & bit)
                    line[x >> 3] |= 0x80 >> (x & 7);
            n = run1(line, row, out);
            pwrite(out, n);
            body += n;
        }
    }
    if (body & 1)
        pwrite("", 1);
    pflush();
    if (ok && !pbad) {                  /* the lengths */
        v = c->colours ? c->colours * 3 : 0;
        v = 40 + (v ? 8 + v + (v & 1) : 0);     /* where BODY is */
        all = v + body + (body & 1);
        if (Seek(f, 4, OFFSET_BEGINNING) < 0) ok = FALSE;
        pwrite(&all, 4);
        pflush();
        if (Seek(f, v + 4, OFFSET_BEGINNING) < 0) ok = FALSE;
        pwrite(&body, 4);
        pflush();
    }
    if (line) FreeVec(line);
    if (out) FreeVec(out);
    return ok && !pbad;
}
