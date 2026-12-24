/*
 * ZorroTheme: reading the theme. A tar archive (plain, .gz, .xz, .bz2)
 * is read as a stream from the start, once or a few times; a zip archive
 * through its directory; a folder file by file.
 *
 * Only what can matter is kept: index.theme, licence files and the files
 * (or links) named like the icons Zorro uses. Their contents are read in
 * the first pass while memory allows, else in a second one.
 */
#include <exec/memory.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include "zt.h"
#include "ext/zlib/zlib.h"
#include "ext/xz/xz.h"
#include "ext/bzip2/bzlib.h"

void bz_internal_error(int errcode)
{
    (void)errcode;
}

/* bzlib.c also packs; only unpacking is used here */
void BZ2_compressBlock(void *s, unsigned char last);
void BZ2_compressBlock(void *s, unsigned char last)
{
    (void)s;
    (void)last;
}

/* ------------------------------------------------------------------ */
/* the entries                                                         */

#define HB 4096
static Ent *hash[HB], *allents;
static ULONG budget;            /* bytes still allowed for contents in pass 1 */

static ULONG hstr(const char *s)
{
    ULONG h = 5381;
    while (*s)
        h = h * 33 + (UBYTE)*s++;
    return h & (HB - 1);
}

Ent *ent_find(const char *p)
{
    Ent *e;
    for (e = hash[hstr(p)]; e; e = e->next)
        if (!strcmp(e->path, p))
            return e;
    return NULL;
}

Ent *ent_add(const char *p)
{
    Ent *e = ent_find(p);
    ULONG h;
    if (e)
        return e;
    if (!(e = calloc(1, sizeof(Ent))) || !(e->path = strdup(p))) {
        free(e);
        return NULL;
    }
    h = hstr(p);
    e->next = hash[h];
    hash[h] = e;
    e->all = allents;
    allents = e;
    return e;
}

Ent *ent_first(void)
{
    return allents;
}

static int added;               /* entries newly wanted */

void ent_want(const char *p)
{
    Ent *e = ent_add(p);
    int hops = 0;
    while (e && hops++ < 8) {
        if (!e->want) {
            e->want = 1;
            added++;
        }
        if (!e->link)
            break;
        e = ent_add(e->link);
    }
}

const UBYTE *ent_data(const char *p, ULONG *len)
{
    Ent *e = ent_find(p);
    int hops = 0;
    while (e && e->link && hops++ < 8)
        e = ent_find(e->link);
    if (!e || !e->data)
        return NULL;
    *len = e->len;
    return e->data;
}

void ent_free_all(void)
{
    Ent *e, *n;
    for (e = allents; e; e = n) {
        n = e->all;
        free(e->path);
        free(e->link);
        free(e->data);
        free(e);
    }
    allents = NULL;
    memset(hash, 0, sizeof(hash));
}

/* "a/./b/../c" -> "a/c"; "" when it leaves the top */
static void normalize(char *p)
{
    char *parts[128], *s = p, *out;
    int n = 0, i;
    char buf[1024];
    strncpy(buf, p, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = 0;
    s = buf;
    while (*s == '/')
        s++;
    while (*s) {
        char *e = strchr(s, '/');
        if (e)
            *e = 0;
        if (!strcmp(s, "..")) {
            if (!n) {
                *p = 0;
                return;
            }
            n--;
        } else if (*s && strcmp(s, ".") && n < 128)
            parts[n++] = s;
        if (!e)
            break;
        s = e + 1;
    }
    out = p;
    for (i = 0; i < n; i++) {
        if (i)
            *out++ = '/';
        strcpy(out, parts[i]);
        out += strlen(parts[i]);
    }
    *out = 0;
}

static const char *base(const char *p)
{
    const char *s = strrchr(p, '/');
    return s ? s + 1 : p;
}

/* index.theme and licences: kept with their contents */
static BOOL meta_file(const char *p)
{
    const char *b = base(p);
    return !strcmp(b, "index.theme") || !strncasecmp(b, "LICENSE", 7) || !strncasecmp(b, "LICENCE", 7) ||
           !strncasecmp(b, "COPYING", 7);
}

/* ------------------------------------------------------------------ */
/* the source                                                          */

enum { SRC_DIR = 1, SRC_TAR, SRC_ZIP };
enum { ZT_PLAIN, ZT_GZ, ZT_XZ, ZT_BZ2 };

static int kind, ztype;
static char srcpath[512];
static ULONG srcsize;

BOOL src_is_dir(void)
{
    return kind == SRC_DIR;
}

#define IBUF 32768
static BPTR fh;
static UBYTE *ibuf;
static ULONG ipos, ilen, consumed;
static BOOL ieof;
static z_stream zs;
static struct xz_dec *xzd;
static struct xz_buf xb;
static bz_stream bzs;
static int sterr;               /* 0, or what went wrong */
static BOOL stend;

static BOOL fill(void)
{
    LONG n;
    if (ipos < ilen)
        return TRUE;
    if (ieof)
        return FALSE;
    n = Read(fh, ibuf, IBUF);
    if (n <= 0) {
        ieof = TRUE;
        return FALSE;
    }
    ilen = n;
    ipos = 0;
    consumed += n;
    zt_progress(consumed, srcsize);
    return TRUE;
}

enum { E_NONE, E_DATA, E_MEM, E_STOP };

static void st_close(void)
{
    if (ztype == ZT_GZ)
        inflateEnd(&zs);
    else if (ztype == ZT_XZ && xzd)
        xz_dec_end(xzd);
    else if (ztype == ZT_BZ2)
        BZ2_bzDecompressEnd(&bzs);
    xzd = NULL;
    if (fh)
        Close(fh);
    fh = 0;
}

static BOOL st_open(void)
{
    if (!(fh = Open((STRPTR)srcpath, MODE_OLDFILE)))
        return FALSE;
    ipos = ilen = consumed = 0;
    ieof = stend = FALSE;
    sterr = E_NONE;
    if (ztype == ZT_GZ) {
        memset(&zs, 0, sizeof(zs));
        if (inflateInit2(&zs, 15 + 32) != Z_OK)
            return FALSE;
    } else if (ztype == ZT_XZ) {
        xz_crc32_init();
        xz_crc64_init();
        memset(&xb, 0, sizeof(xb));
        if (!(xzd = xz_dec_init(XZ_DYNALLOC, (uint32_t)1 << 28))) {
            sterr = E_MEM;
            return FALSE;
        }
    } else if (ztype == ZT_BZ2) {
        int r;
        memset(&bzs, 0, sizeof(bzs));
        r = BZ2_bzDecompressInit(&bzs, 0, 0);
        if (r != BZ_OK) {
            sterr = E_MEM;
            return FALSE;
        }
    }
    return TRUE;
}

/* up to n bytes of the unpacked stream; fewer only at its end */
static LONG st_read(UBYTE *buf, LONG n)
{
    LONG got = 0;
    while (got < n && !stend && !sterr) {
        if (!fill()) {
            stend = TRUE;               /* the file ends (a cut one too) */
            break;
        }
        switch (ztype) {
        case ZT_PLAIN: {
            LONG k = ilen - ipos;
            if (k > n - got)
                k = n - got;
            memcpy(buf + got, ibuf + ipos, k);
            ipos += k;
            got += k;
            break;
        }
        case ZT_GZ: {
            int r;
            zs.next_in = ibuf + ipos;
            zs.avail_in = ilen - ipos;
            zs.next_out = buf + got;
            zs.avail_out = n - got;
            r = inflate(&zs, Z_NO_FLUSH);
            ipos = ilen - zs.avail_in;
            got = n - zs.avail_out;
            if (r == Z_STREAM_END) {
                /* a gzip file can be several, one after another */
                if (fill() && ibuf[ipos] == 0x1f)
                    inflateReset(&zs);
                else
                    stend = TRUE;
            } else if (r == Z_MEM_ERROR)
                sterr = E_MEM;
            else if (r != Z_OK && r != Z_BUF_ERROR)
                sterr = E_DATA;
            break;
        }
        case ZT_XZ: {
            enum xz_ret r;
            xb.in = ibuf;
            xb.in_pos = ipos;
            xb.in_size = ilen;
            xb.out = buf;
            xb.out_pos = got;
            xb.out_size = n;
            r = xz_dec_run(xzd, &xb);
            ipos = xb.in_pos;
            got = xb.out_pos;
            if (r == XZ_STREAM_END) {
                /* several, one after another (pixz, xz of parts), with
                 * zeros between them */
                while (fill() && !ibuf[ipos])
                    ipos++;
                if (fill() && ibuf[ipos] == 0xfd)
                    xz_dec_reset(xzd);
                else
                    stend = TRUE;
            }
            else if (r == XZ_MEM_ERROR || r == XZ_MEMLIMIT_ERROR)
                sterr = E_MEM;
            else if (r != XZ_OK && r != XZ_UNSUPPORTED_CHECK)
                sterr = E_DATA;
            break;
        }
        case ZT_BZ2: {
            int r;
            bzs.next_in = (char *)ibuf + ipos;
            bzs.avail_in = ilen - ipos;
            bzs.next_out = (char *)buf + got;
            bzs.avail_out = n - got;
            r = BZ2_bzDecompress(&bzs);
            ipos = ilen - bzs.avail_in;
            got = n - bzs.avail_out;
            if (r == BZ_STREAM_END) {
                /* pbzip2 writes many, one after another */
                if (fill() && ibuf[ipos] == 'B') {
                    BZ2_bzDecompressEnd(&bzs);
                    memset(&bzs, 0, sizeof(bzs));
                    if (BZ2_bzDecompressInit(&bzs, 0, 0) != BZ_OK)
                        sterr = E_MEM;
                } else
                    stend = TRUE;
            }
            else if (r == BZ_MEM_ERROR)
                sterr = E_MEM;
            else if (r != BZ_OK)
                sterr = E_DATA;
            break;
        }
        }
        if (!zt_poll())
            sterr = E_STOP;
    }
    return got;
}

static BOOL st_skip(ULONG n)
{
    static UBYTE junk[4096];
    while (n) {
        LONG k = n > sizeof(junk) ? sizeof(junk) : n;
        if (st_read(junk, k) != k)
            return FALSE;
        n -= k;
    }
    return TRUE;
}

static void say_err(char *err, int elen)
{
    if (sterr == E_MEM)
        snprintf(err, elen, "There is not enough free memory to unpack\n%s.\n"
                            "An .xz archive can need up to 64 MB; a .tar.gz\n"
                            "or .zip one much less, as does an unpacked folder.", base(srcpath));
    else if (sterr == E_STOP)
        snprintf(err, elen, "Stopped.");
    else
        snprintf(err, elen, "%s is damaged or cut short.", base(srcpath));
}

/* ------------------------------------------------------------------ */
/* tar                                                                 */

static ULONG octal(const UBYTE *s, int n)
{
    ULONG v = 0;
    if (s[0] & 0x80) {                  /* base-256, for big files */
        int i;
        for (i = 1; i < n; i++)
            v = (v << 8) | s[i];
        return v;
    }
    while (n && (*s == ' ' || *s == 0))
        s++, n--;
    while (n-- && *s >= '0' && *s <= '7')
        v = v * 8 + (*s++ - '0');
    return v;
}

static BOOL read_text(ULONG size, char *out, ULONG max)
{
    ULONG k = size < max - 1 ? size : max - 1;
    if (st_read((UBYTE *)out, k) != (LONG)k || !st_skip(size - k))
        return FALSE;
    out[k] = 0;
    return TRUE;
}

/* the contents of an entry, read now */
static BOOL keep_data(Ent *e, ULONG size)
{
    UBYTE *d = size < 16 * 1024 * 1024 ? malloc(size + 1) : NULL;
    if (!d)
        return st_skip(size);
    if (st_read(d, size) != (LONG)size) {
        free(d);
        return FALSE;
    }
    d[size] = 0;
    free(e->data);
    e->data = d;
    e->len = size;
    return TRUE;
}

static BOOL tar_pass(int pass)
{
    UBYTE h[512];
    static char name[1024], longname[1024], longlink[1024], linkp[1024];
    BOOL first = TRUE;
    longname[0] = longlink[0] = 0;
    for (;;) {
        ULONG size, pad;
        int type, i;
        Ent *e;
        if (st_read(h, 512) != 512)
            break;
        for (i = 0; i < 512 && !h[i]; i++)
            ;
        if (i == 512)
            break;                      /* the end */
        if (first) {
            ULONG sum = 0, want = octal(h + 148, 8);
            for (i = 0; i < 512; i++)
                sum += (i >= 148 && i < 156) ? ' ' : h[i];
            if (sum != want) {
                sterr = E_DATA;
                return FALSE;
            }
            first = FALSE;
        }
        size = octal(h + 124, 12);
        pad = (512 - (size & 511)) & 511;
        type = h[156];
        if (type == 'L' || type == 'K') {
            if (!read_text(size, type == 'L' ? longname : longlink, 1024) || !st_skip(pad))
                return FALSE;
            continue;
        }
        if (type == 'x') {
            /* pax: "len key=value\n" records */
            char *pax = size < 65536 ? malloc(size + 1) : NULL, *p;
            if (!pax) {
                if (!st_skip(size + pad))
                    return FALSE;
                continue;
            }
            if (st_read((UBYTE *)pax, size) != (LONG)size || !st_skip(pad)) {
                free(pax);
                return FALSE;
            }
            pax[size] = 0;
            for (p = pax; *p;) {
                ULONG len = strtoul(p, NULL, 10), room = pax + size - p;
                char *kv = strchr(p, ' '), *end = p + len;
                if (!len || len > room || !kv || kv >= end)
                    break;
                kv++;
                if (!strncmp(kv, "path=", 5) && end - kv >= 6 && end - kv - 6 < 1023) {
                    memcpy(longname, kv + 5, end - kv - 6);
                    longname[end - kv - 6] = 0;
                } else if (!strncmp(kv, "linkpath=", 9) && end - kv >= 10 && end - kv - 10 < 1023) {
                    memcpy(longlink, kv + 9, end - kv - 10);
                    longlink[end - kv - 10] = 0;
                }
                p = end;
            }
            free(pax);
            continue;
        }
        if (longname[0])
            strcpy(name, longname);
        else {
            name[0] = 0;
            if (!memcmp(h + 257, "ustar", 5) && h[345]) {
                memcpy(name, h + 345, 155);
                name[155] = 0;
                strcat(name, "/");
            }
            strncat(name, (char *)h, 100);
        }
        if (longlink[0])
            strcpy(linkp, longlink);
        else {
            memcpy(linkp, h + 157, 100);
            linkp[100] = 0;
        }
        longname[0] = longlink[0] = 0;
        normalize(name);
        e = NULL;
        if (name[0] && (type == '0' || type == 0 || type == '7' || type == '1' || type == '2')) {
            BOOL link = type == '1' || type == '2';
            char target[1024];
            if (link) {
                if (type == '2' && linkp[0] != '/') {
                    char *s;
                    strcpy(target, name);
                    s = strrchr(target, '/');
                    if (s)
                        s[1] = 0;
                    else
                        target[0] = 0;
                    strncat(target, linkp, sizeof(target) - strlen(target) - 1);
                } else
                    strcpy(target, linkp);
                normalize(target);
            }
            if (pass == 1) {
                if (meta_file(name) || zt_wanted(name) || ((e = ent_find(name)) && e->hint)) {
                    e = ent_add(name);
                    if (e)
                        e->seen = 1;
                } else
                    e = NULL;
            } else if ((e = ent_find(name)) && !e->want)
                e = NULL;
            if (e) {
                e->seen = 1;
                if (link) {
                    if (target[0] && !e->link)
                        e->link = strdup(target);
                    if (e->want && e->link)
                        ent_want(e->link);
                    if (pass == 1 && e->link) {
                        /* what it points to, if it comes later, is kept
                         * now: one pass less through the archive */
                        Ent *t = ent_add(e->link);
                        if (t)
                            t->hint = 1;
                    }
                } else if (!e->data && (meta_file(name) || e->want || (pass == 1 && size <= budget))) {
                    if (!keep_data(e, size))
                        return FALSE;
                    if (pass == 1 && !meta_file(name))
                        budget -= size < budget ? size : budget;
                    if (!st_skip(pad))
                        return FALSE;
                    continue;
                }
            }
        }
        if (!st_skip(size + pad))
            return FALSE;
        if (sterr)
            return FALSE;
    }
    return !sterr;
}

/* ------------------------------------------------------------------ */
/* zip                                                                 */

static UBYTE *zdir;             /* the central directory */
static ULONG zdirlen, zcount;

static ULONG le32(const UBYTE *p) { return p[0] | p[1] << 8 | p[2] << 16 | (ULONG)p[3] << 24; }
static UWORD le16(const UBYTE *p) { return p[0] | p[1] << 8; }

static BOOL zip_open(void)
{
    UBYTE *t;
    LONG n, i, tail = 65536 + 22;
    if (!(fh = Open((STRPTR)srcpath, MODE_OLDFILE)))
        return FALSE;
    if (tail > (LONG)srcsize)
        tail = srcsize;
    if (!(t = malloc(tail)))
        return FALSE;
    Seek(fh, srcsize - tail, OFFSET_BEGINNING);
    n = Read(fh, t, tail);
    for (i = n - 22; i >= 0; i--)
        if (le32(t + i) == 0x06054b50)
            break;
    if (i < 0) {
        free(t);
        return FALSE;
    }
    zcount = le16(t + i + 10);
    zdirlen = le32(t + i + 12);
    {
        ULONG off = le32(t + i + 16);
        free(t);
        if (zdirlen > 64 * 1024 * 1024 || !(zdir = malloc(zdirlen)))
            return FALSE;
        Seek(fh, off, OFFSET_BEGINNING);
        if (Read(fh, zdir, zdirlen) != (LONG)zdirlen)
            return FALSE;
    }
    return TRUE;
}

static UBYTE *zip_read(ULONG off, ULONG csize, ULONG usize, int method)
{
    UBYTE lh[30], *c, *u;
    Seek(fh, off, OFFSET_BEGINNING);
    if (Read(fh, lh, 30) != 30 || le32(lh) != 0x04034b50)
        return NULL;
    Seek(fh, le16(lh + 26) + le16(lh + 28), OFFSET_CURRENT);
    if (usize > 16 * 1024 * 1024 || !(u = malloc(usize + 1)))
        return NULL;
    u[usize] = 0;
    if (method == 0) {
        if (Read(fh, u, usize) != (LONG)usize) {
            free(u);
            return NULL;
        }
        return u;
    }
    if (method != 8 || csize > srcsize || !(c = malloc(csize))) {       /* a broken length: malloc() would wrap */
        free(u);
        return NULL;
    }
    if (Read(fh, c, csize) == (LONG)csize) {
        z_stream z;
        memset(&z, 0, sizeof(z));
        if (inflateInit2(&z, -15) == Z_OK) {
            z.next_in = c;
            z.avail_in = csize;
            z.next_out = u;
            z.avail_out = usize;
            if (inflate(&z, Z_FINISH) == Z_STREAM_END) {
                inflateEnd(&z);
                free(c);
                return u;
            }
            inflateEnd(&z);
        }
    }
    free(c);
    free(u);
    return NULL;
}

static BOOL zip_pass(int pass)
{
    ULONG i, pos = 0;
    static char name[1024];
    for (i = 0; i < zcount && pos + 46 <= zdirlen; i++) {
        UBYTE *c = zdir + pos;
        ULONG nl = le16(c + 28), xl = le16(c + 30), cl = le16(c + 32);
        ULONG csize = le32(c + 20), usize = le32(c + 24), off = le32(c + 42);
        int method = le16(c + 10);
        BOOL link = ((le32(c + 38) >> 16) & 0170000) == 0120000;
        Ent *e = NULL;
        if (le32(c) != 0x02014b50)
            break;
        pos += 46 + nl + xl + cl;
        if (pos > zdirlen)
            break;
        if (!nl || nl >= sizeof(name) || c[46 + nl - 1] == '/')
            continue;
        memcpy(name, c + 46, nl);
        name[nl] = 0;
        normalize(name);
        if (!name[0])
            continue;
        zt_progress(i, zcount);
        if (!zt_poll()) {
            sterr = E_STOP;
            return FALSE;
        }
        if (pass == 1) {
            if (meta_file(name) || zt_wanted(name))
                e = ent_add(name);
        } else if ((e = ent_find(name)) && !e->want)
            e = NULL;
        if (!e)
            continue;
        e->seen = 1;
        if (link) {
            UBYTE *t;
            if (!e->link && usize < 1024 && (t = zip_read(off, csize, usize, method))) {
                char target[1024];
                char *s;
                strcpy(target, name);
                s = strrchr(target, '/');
                if (s)
                    s[1] = 0;
                else
                    target[0] = 0;
                strncat(target, (char *)t, sizeof(target) - strlen(target) - 1);
                free(t);
                normalize(target);
                if (target[0])
                    e->link = strdup(target);
            }
            if (e->want && e->link)
                ent_want(e->link);
        } else if (!e->data && (meta_file(name) || e->want || (pass == 1 && usize <= budget))) {
            if ((e->data = zip_read(off, csize, usize, method))) {
                e->len = usize;
                if (pass == 1 && !meta_file(name))
                    budget -= usize < budget ? usize : budget;
            }
        }
    }
    return TRUE;
}

/* ------------------------------------------------------------------ */
/* a folder                                                            */

static void add_meta_in(const char *rel)
{
    char full[600];
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
    BPTR l;
    strcpy(full, srcpath);
    AddPart((STRPTR)full, (STRPTR)rel, sizeof(full));
    if (fib && (l = Lock((STRPTR)full, SHARED_LOCK))) {
        if (Examine(l, fib))
            while (ExNext(l, fib)) {
                char p[600];
                if (fib->fib_DirEntryType > 0 && fib->fib_DirEntryType != ST_SOFTLINK)
                    continue;
                snprintf(p, sizeof(p), "%s%s%s", rel, rel[0] ? "/" : "", (char *)fib->fib_FileName);
                if (meta_file(p)) {
                    Ent *e = ent_add(p);
                    if (e) {
                        e->seen = 1;
                        e->want = 1;
                    }
                }
            }
        UnLock(l);
    }
    if (fib)
        FreeDosObject(DOS_FIB, fib);
}

/* the folders inside, to the depth given */
static void subdirs(const char *rel, int depth)
{
    char full[600];
    struct FileInfoBlock *fib;
    BPTR l;
    add_meta_in(rel);
    snprintf(full, sizeof(full), "%s%sindex.theme", rel, rel[0] ? "/" : "");
    if (!depth || ent_find(full))
        return;                         /* inside a theme: its icon folders */
    strcpy(full, srcpath);
    AddPart((STRPTR)full, (STRPTR)rel, sizeof(full));
    if (!(fib = AllocDosObject(DOS_FIB, NULL)))
        return;
    if ((l = Lock((STRPTR)full, SHARED_LOCK))) {
        char names[32][108];
        int n = 0, i;
        if (Examine(l, fib))
            while (ExNext(l, fib) && n < 32)
                if (fib->fib_DirEntryType > 0 && fib->fib_DirEntryType != ST_SOFTLINK)
                    strcpy(names[n++], (char *)fib->fib_FileName);
        UnLock(l);
        for (i = 0; i < n; i++) {
            char p[600];
            snprintf(p, sizeof(p), "%s%s%s", rel, rel[0] ? "/" : "", names[i]);
            subdirs(p, depth - 1);
        }
    }
    FreeDosObject(DOS_FIB, fib);
}

/* the icons in one folder of a theme in a folder */
BOOL src_list_dir(const char *rel)
{
    char full[600];
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
    BPTR l;
    strcpy(full, srcpath);
    AddPart((STRPTR)full, (STRPTR)rel, sizeof(full));
    if (fib && (l = Lock((STRPTR)full, SHARED_LOCK))) {
        if (Examine(l, fib) && fib->fib_DirEntryType > 0)
            while (ExNext(l, fib)) {
                char p[600];
                snprintf(p, sizeof(p), "%s/%s", rel, (char *)fib->fib_FileName);
                if (zt_wanted(p)) {
                    Ent *e = ent_add(p);
                    if (e)
                        e->seen = 1;
                }
            }
        UnLock(l);
    }
    if (fib)
        FreeDosObject(DOS_FIB, fib);
    return zt_poll();
}

static void dir_fetch(void)
{
    Ent *e;
    for (e = allents; e; e = e->all) {
        char full[600];
        BPTR f;
        if (!e->want || e->data)
            continue;
        strcpy(full, srcpath);
        AddPart((STRPTR)full, (STRPTR)e->path, sizeof(full));
        if ((f = Open((STRPTR)full, MODE_OLDFILE))) {
            LONG n;
            Seek(f, 0, OFFSET_END);
            n = Seek(f, 0, OFFSET_BEGINNING);
            if (n >= 0 && n < 16 * 1024 * 1024 && (e->data = malloc(n + 1))) {
                if (Read(f, e->data, n) == n) {
                    e->data[n] = 0;
                    e->len = n;
                } else {
                    free(e->data);
                    e->data = NULL;
                }
            }
            Close(f);
        }
    }
}

/* ------------------------------------------------------------------ */

BOOL src_open(const char *path, char *err, int elen)
{
    BPTR l;
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
    UBYTE m[512];
    BOOL dir;
    strncpy(srcpath, path, sizeof(srcpath) - 1);
    if (!fib || !(l = Lock((STRPTR)path, SHARED_LOCK))) {
        if (fib)
            FreeDosObject(DOS_FIB, fib);
        snprintf(err, elen, "%s was not found.", path);
        return FALSE;
    }
    Examine(l, fib);
    dir = fib->fib_DirEntryType > 0;
    srcsize = fib->fib_Size;
    UnLock(l);
    FreeDosObject(DOS_FIB, fib);
    if (dir) {
        kind = SRC_DIR;
        return TRUE;
    }
    if (!(ibuf = malloc(IBUF))) {
        snprintf(err, elen, "Not enough memory.");
        return FALSE;
    }
    memset(m, 0, sizeof(m));
    if ((fh = Open((STRPTR)path, MODE_OLDFILE))) {
        Read(fh, m, sizeof(m));
        Close(fh);
        fh = 0;
    }
    kind = SRC_TAR;
    if (m[0] == 0x1f && m[1] == 0x8b)
        ztype = ZT_GZ;
    else if (!memcmp(m, "\xfd" "7zXZ", 6))
        ztype = ZT_XZ;
    else if (!memcmp(m, "BZh", 3))
        ztype = ZT_BZ2;
    else if (!memcmp(m, "PK\3\4", 4) || !memcmp(m, "PK\5\6", 4))
        kind = SRC_ZIP;
    else if (!memcmp(m + 257, "ustar", 5))
        ztype = ZT_PLAIN;
    else {
        snprintf(err, elen, "%s is not an icon theme Zorro can read.\n"
                            "It reads .tar.gz, .tar.xz, .tar.bz2, .tar and .zip\n"
                            "archives, unpacked theme folders and .ztheme files.", base(path));
        return FALSE;
    }
    return TRUE;
}

void src_close(void)
{
    st_close();
    free(ibuf);
    ibuf = NULL;
    free(zdir);
    zdir = NULL;
    kind = 0;
}

BOOL src_scan(char *err, int elen)
{
    /* contents of the icons in the first pass: up to a quarter of the
     * free memory, at most 4 MB */
    budget = AvailMem(MEMF_ANY | MEMF_LARGEST) / 4;
    if (budget > 4 * 1024 * 1024)
        budget = 4 * 1024 * 1024;
    if (kind == SRC_DIR) {
        subdirs("", 3);
        dir_fetch();                    /* the index.theme files, to know the themes */
        return TRUE;
    }
    if (kind == SRC_ZIP) {
        if (!zip_open()) {
            snprintf(err, elen, "%s is damaged, or a kind of zip\nZorro cannot read (Zip64).", base(srcpath));
            return FALSE;
        }
        if (!zip_pass(1)) {
            say_err(err, elen);
            return FALSE;
        }
        return TRUE;
    }
    strcpy(zt_passname, "Reading");
    if (!st_open() || !tar_pass(1)) {
        say_err(err, elen);
        st_close();
        return FALSE;
    }
    st_close();
    return TRUE;
}

/* the contents of what is wanted; links followed */
BOOL src_fetch(char *err, int elen)
{
    int pass;
    for (pass = 2; pass < 6; pass++) {
        Ent *e;
        BOOL missing = FALSE;
        for (e = allents; e; e = e->all)
            if (e->want && e->link)
                ent_want(e->link);
        /* want 1: not looked for in a whole pass yet; 2: looked for */
        for (e = allents; e; e = e->all)
            if (e->want == 1 && !e->link && !e->data)
                missing = TRUE;
        if (!missing)
            return TRUE;
        for (e = allents; e; e = e->all)
            if (e->want)
                e->want = 2;
        added = 0;
        if (kind == SRC_DIR)
            dir_fetch();
        else if (kind == SRC_ZIP) {
            if (!zip_pass(pass)) {
                say_err(err, elen);
                return FALSE;
            }
        } else {
            strcpy(zt_passname, "Reading the icons from");
            if (!st_open() || !tar_pass(pass)) {
                say_err(err, elen);
                st_close();
                return FALSE;
            }
            st_close();
        }
        if (!added)
            return TRUE;                /* nothing new to look for */
    }
    return TRUE;
}
