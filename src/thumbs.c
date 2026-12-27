/*
 * Zorro - small pictures of the images in the icon view.
 *
 * A process of its own reads one picture at a time, one that is in sight,
 * and makes it small; the window can be used meanwhile. What was made is
 * kept in PROGDIR:Thumbs, one file for each folder, so that a slow Amiga
 * reads each picture once: there are up to 96 x 72 pixels of 16 bits each,
 * which do not depend on the screen. A picture is known by its name, size
 * and date: another one of that name is read again.
 */
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <graphics/gfx.h>
#include <graphics/rastport.h>
#include <intuition/intuition.h>
#include <datatypes/datatypes.h>
#include <datatypes/datatypesclass.h>
#include <datatypes/pictureclass.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/utility.h>
#include <proto/datatypes.h>
#include <clib/alib_protos.h>
#include <string.h>
#include <stdio.h>

#include "zorro.h"

#define TW 96
#define TH 72
#define KEEP_DIR  "PROGDIR:Thumbs"
#define KEEP_MAX  (12UL * 1024 * 1024)  /* all files together; the oldest go */
#define FILE_MAX  (24UL * 1024 * 1024)  /* bigger pictures are not tried */

typedef struct Small { UWORD w, h; UWORD px[1]; } Small;        /* w 0: it cannot be read */

/* the head of a picture in the file; its pixels follow */
typedef struct Rec {
    ULONG magic, hash, hash2, size;
    struct DateStamp date;
    UWORD w, h;
} Rec;
#define REC_MAGIC 0x5A544831            /* ZTH1 */

enum { R_IDLE, R_BUSY, R_DONE };
static struct {
    volatile UBYTE state;
    volatile BOOL quit;
    char   path[ZPATH_MAX];
    ULONG  size;
    struct DateStamp date;
    UWORD  tw, th;                      /* room for it on the screen */
    BOOL   flat;                        /* tall pixels */
    Pane  *p;                           /* for the main task: whose it is */
    ULONG  gen;
    ZEntry *e;
    ZThumb *out;
} rq;

static struct Process *volatile child;
static struct Task *owner;
static BYTE sig = -1;

/* ------------------------------------------------------------------ */
/* the process: the file with the pictures of a folder                 */

static char  kdir[ZPATH_MAX];           /* the folder krec is of */
static char  kfile[48];
static Rec  *krec;                      /* what is in the file ... */
static LONG *kpos;                      /* ... and where the pixels are */
static LONG  kn, kcap;
static BOOL  knofile;                   /* it cannot be written */

static ULONG hash_of(const char *s, ULONG n, ULONG h)
{
    while (n--)
        h = (h ^ ToLower((UBYTE)*s++)) * 16777619UL;
    return h;
}

static void keep_forget(void)
{
    if (krec) FreeVec(krec);
    if (kpos) FreeVec(kpos);
    krec = NULL;
    kpos = NULL;
    kn = kcap = 0;
    kdir[0] = 0;
}

static BOOL keep_note(const Rec *r, LONG pos)
{
    if (kn == kcap) {
        LONG c = kcap ? kcap * 2 : 64;
        Rec *a = AllocVec(c * sizeof(Rec), MEMF_ANY);
        LONG *b = AllocVec(c * sizeof(LONG), MEMF_ANY);
        if (!a || !b) {
            if (a) FreeVec(a);
            if (b) FreeVec(b);
            return FALSE;
        }
        if (kn) {
            memcpy(a, krec, kn * sizeof(Rec));
            memcpy(b, kpos, kn * sizeof(LONG));
            FreeVec(krec);
            FreeVec(kpos);
        }
        krec = a;
        kpos = b;
        kcap = c;
    }
    krec[kn] = *r;
    kpos[kn++] = pos;
    return TRUE;
}

/* what the file has of this folder. One that was not written to its end
 * (a reset) is thrown away */
static void keep_open(const char *dir, ULONG len)
{
    BPTR f;
    LONG pos = 0, end;
    Rec r;
    BOOL bad = FALSE;

    if (kdir[0] && strlen(kdir) == len && !Strnicmp((STRPTR)kdir, (STRPTR)dir, len))
        return;
    keep_forget();
    memcpy(kdir, dir, len);
    kdir[len] = 0;
    snprintf(kfile, sizeof(kfile), KEEP_DIR "/%08lx%08lx", (unsigned long)hash_of(dir, len, 2166136261UL),
             (unsigned long)hash_of(dir, len, 0x5A6F7272UL));
    if (!(f = Open((STRPTR)kfile, MODE_OLDFILE)))
        return;
    Seek(f, 0, OFFSET_END);
    end = Seek(f, 0, OFFSET_BEGINNING);
    while (pos < end) {
        LONG n;
        if (Read(f, &r, sizeof(r)) != sizeof(r) || r.magic != REC_MAGIC || r.w > TW || r.h > TH ||
            (n = (LONG)r.w * r.h * 2, pos + (LONG)sizeof(r) + n > end)) {
            bad = TRUE;
            break;
        }
        pos += sizeof(r);
        if (!keep_note(&r, pos))
            break;
        pos += n;
        if (n && Seek(f, pos, OFFSET_BEGINNING) < 0) {
            bad = TRUE;
            break;
        }
    }
    Close(f);
    if (bad) {
        DeleteFile((STRPTR)kfile);
        kn = 0;
    }
}

static BOOL same_pic(const Rec *a, const Rec *b)
{
    return a->hash == b->hash && a->hash2 == b->hash2 && a->size == b->size &&
           a->date.ds_Days == b->date.ds_Days && a->date.ds_Minute == b->date.ds_Minute &&
           a->date.ds_Tick == b->date.ds_Tick;
}

static Small *keep_find(const Rec *want)
{
    LONG i;
    for (i = kn; i-- > 0; )
        if (same_pic(&krec[i], want)) {
            LONG n = (LONG)krec[i].w * krec[i].h * 2;
            Small *s = AllocVec(sizeof(Small) + n, MEMF_ANY);
            BPTR f;
            if (!s)
                return NULL;
            s->w = krec[i].w;
            s->h = krec[i].h;
            if (!n)
                return s;
            if ((f = Open((STRPTR)kfile, MODE_OLDFILE))) {
                BOOL ok = Seek(f, kpos[i], OFFSET_BEGINNING) >= 0 && Read(f, s->px, n) == n;
                Close(f);
                if (ok)
                    return s;
            }
            FreeVec(s);
            keep_forget();              /* somebody deleted it */
            return NULL;
        }
    return NULL;
}

/* all files together have a limit: the ones not written for the longest
 * time go */
static void keep_prune(void)
{
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
    int round;
    for (round = 0; fib && round < 50; round++) {
        BPTR l = Lock((STRPTR)KEEP_DIR, SHARED_LOCK);
        ULONG sum = 0;
        struct DateStamp old;
        char name[32], path[64];
        name[0] = 0;
        if (l && Examine(l, fib))
            while (ExNext(l, fib)) {
                if (fib->fib_DirEntryType >= 0 || strlen((char *)fib->fib_FileName) != 16)
                    continue;           /* not ours */
                sum += fib->fib_Size;
                if (!name[0] || CompareDates(&fib->fib_Date, &old) > 0) {
                    old = fib->fib_Date;
                    strcpy(name, (char *)fib->fib_FileName);
                }
            }
        if (l) UnLock(l);
        if (sum < KEEP_MAX || !name[0])
            break;
        snprintf(path, sizeof(path), KEEP_DIR "/%s", name);
        if (!DeleteFile((STRPTR)path))
            break;
        if (!Stricmp((STRPTR)path, (STRPTR)kfile))
            keep_forget();
    }
    if (fib) FreeDosObject(DOS_FIB, fib);
}

static void keep_add(Rec *r, const Small *s)
{
    static int written;
    static struct InfoData id __attribute__((aligned(4)));
    LONG i, old = 0, n = (LONG)s->w * s->h * 2, pos;
    BPTR f, l;

    if (knofile || !kdir[0])
        return;
    r->magic = REC_MAGIC;
    r->w = s->w;
    r->h = s->h;
    /* many that were changed since: a new file */
    for (i = 0; i < kn; i++)
        old += krec[i].hash == r->hash && krec[i].hash2 == r->hash2;
    if (old > 8) {
        DeleteFile((STRPTR)kfile);
        kn = 0;
    }
    if (!(l = Lock((STRPTR)KEEP_DIR, SHARED_LOCK)) && !(l = CreateDir((STRPTR)KEEP_DIR))) {
        knofile = TRUE;
        return;
    }
    /* not on a disk that is nearly full */
    i = Info(l, &id) && id.id_NumBlocks - id.id_NumBlocksUsed > (5UL << 20) / (id.id_BytesPerBlock ? id.id_BytesPerBlock : 512);
    UnLock(l);
    if (!i)
        return;
    if (!(f = Open((STRPTR)kfile, MODE_READWRITE))) {
        knofile = TRUE;
        return;
    }
    Seek(f, 0, OFFSET_END);
    pos = Seek(f, 0, OFFSET_CURRENT);
    i = Write(f, r, sizeof(*r)) == sizeof(*r) && (!n || Write(f, (APTR)s->px, n) == n);
    Close(f);
    if (!i) {
        DeleteFile((STRPTR)kfile);
        keep_forget();
        knofile = TRUE;
        return;
    }
    if (!keep_note(r, pos + sizeof(*r)))
        keep_forget();
    if (++written % 40 == 1)
        keep_prune();
}

/* ------------------------------------------------------------------ */
/* the process: a picture made small                                   */

/* some pixels of each place, not all: that is as good to look at, and a
 * big picture has millions */
#define STEPS 3

static Small *read_pic(const char *path)
{
    struct BitMapHeader *bmh = NULL;
    ULONG w, h, ow, oh, x, y, i, *creg = NULL, mode = 0;
    UBYTE *row = NULL;
    UWORD *sum = NULL, *cnt = NULL;
    Small *s = NULL;
    BOOL lut, ok = FALSE;
    Object *o = NewDTObject((APTR)path,
                            DTA_GroupID, GID_PICTURE,
                            PDTA_Remap, FALSE,
                            PDTA_DestMode, PMODE_V43,
                            TAG_DONE);
    if (!o)
        return NULL;
    if (GetDTAttrs(o, PDTA_BitMapHeader, (ULONG)&bmh, TAG_DONE) != 1 || !bmh || !bmh->bmh_Width || !bmh->bmh_Height)
        goto out;
    GetDTAttrs(o, PDTA_ModeID, (ULONG)&mode, TAG_DONE);
    ow = w = bmh->bmh_Width;
    oh = h = bmh->bmh_Height;
    if (w > TW || h > TH) {
        if (w * TH > h * TW) {
            h = h * TW / w;
            w = TW;
        } else {
            w = w * TH / h;
            h = TH;
        }
        if (!w) w = 1;
        if (!h) h = 1;
    }
    lut = bmh->bmh_Depth <= 8 && !(mode != INVALID_ID && (mode & (HAM_KEY | EXTRAHALFBRITE_KEY)));
    if (lut && (GetDTAttrs(o, PDTA_CRegs, (ULONG)&creg, TAG_DONE) != 1 || !creg))
        goto out;
    s = AllocVec(sizeof(Small) + w * h * 2, MEMF_ANY);
    row = AllocVec(ow * 3 + 16, MEMF_ANY | MEMF_CLEAR);
    sum = AllocVec(w * 3 * sizeof(UWORD), MEMF_ANY);
    cnt = AllocVec(w * sizeof(UWORD), MEMF_ANY);
    if (!s || !row || !sum || !cnt)
        goto out;
    s->w = w;
    s->h = h;
    for (y = 0; y < h; y++) {
        ULONG y0 = y * oh / h, y1 = (y + 1) * oh / h, sy, k;
        ULONG ny = y1 > y0 ? y1 - y0 : 1;
        if (ny > STEPS) ny = STEPS;
        memset(sum, 0, w * 3 * sizeof(UWORD));
        memset(cnt, 0, w * sizeof(UWORD));
        for (k = 0; k < ny; k++) {
            sy = y0 + (y1 > y0 ? (y1 - y0) * k / ny : 0);
            if (!DoMethod(o, PDTM_READPIXELARRAY, (ULONG)row, (ULONG)(lut ? PBPAFMT_LUT8 : PBPAFMT_RGB),
                          lut ? ow : ow * 3, 0UL, sy, ow, 1UL))
                goto out;
            for (x = 0; x < w; x++) {
                ULONG x0 = x * ow / w, x1 = (x + 1) * ow / w, nx = x1 > x0 ? x1 - x0 : 1, m;
                if (nx > STEPS) nx = STEPS;
                for (m = 0; m < nx; m++) {
                    ULONG sx = x0 + (x1 > x0 ? (x1 - x0) * m / nx : 0);
                    if (lut) {
                        ULONG *c = creg + row[sx] * 3;
                        sum[x * 3] += c[0] >> 24;
                        sum[x * 3 + 1] += c[1] >> 24;
                        sum[x * 3 + 2] += c[2] >> 24;
                    } else {
                        UBYTE *c = row + sx * 3;
                        sum[x * 3] += c[0];
                        sum[x * 3 + 1] += c[1];
                        sum[x * 3 + 2] += c[2];
                    }
                }
                cnt[x] += nx;
            }
        }
        for (x = 0; x < w; x++) {
            i = cnt[x];
            s->px[y * w + x] = (sum[x * 3] / i >> 3) << 11 | (sum[x * 3 + 1] / i >> 2) << 5 | sum[x * 3 + 2] / i >> 3;
        }
    }
    ok = TRUE;
out:
    if (row) FreeVec(row);
    if (sum) FreeVec(sum);
    if (cnt) FreeVec(cnt);
    if (!ok && s) {
        FreeVec(s);
        s = NULL;
    }
    DisposeDTObject(o);
    return s;
}

/* cybergraphics.library: Picasso96 has it as well */
static struct Library *CgfxBase;

static void write_rgb(struct RastPort *rp, UBYTE *rgb, ULONG w, ULONG h)
{
    register struct Library *a6 __asm("a6") = CgfxBase;
    register APTR a0 __asm("a0") = rgb;
    register struct RastPort *a1 __asm("a1") = rp;
    register ULONG d0 __asm("d0") = 0, d1 __asm("d1") = 0, d2 __asm("d2") = w * 3, d3 __asm("d3") = 0,
                   d4 __asm("d4") = 0, d5 __asm("d5") = w, d6 __asm("d6") = h, d7 __asm("d7") = 0;     /* RECTFMT_RGB */
    __asm volatile ("jsr a6@(-126:W)" : "+r"(d0), "+r"(d1), "+r"(a0), "+r"(a1)
                    : "r"(a6), "r"(d2), "r"(d3), "r"(d4), "r"(d5), "r"(d6), "r"(d7) : "cc", "memory");
}

/* the colours of a screen with few of them, mixed (ordered dither) */
static const UBYTE bayer[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };

static UBYTE pen_for(WORD *cube, struct ColorMap *cm, UBYTE *c, ULONG x, ULONG y)
{
    ULONG t = bayer[y & 3][x & 3] * 255 / 16;
    ULONG r = (c[0] * 7 + t) / 255, g = (c[1] * 7 + t) / 255, b = (c[2] * 7 + t) / 255;
    WORD *p = &cube[r << 6 | g << 3 | b];
    if (*p < 0)
        *p = FindColor(cm, r * 0x24924924UL, g * 0x24924924UL, b * 0x24924924UL, -1);
    return *p;
}

static ZThumb *to_screen(const Small *s, UWORD tw, UWORD th, BOOL flat)
{
    ULONG w = s->w, h = flat && s->w <= s->h * 2 ? (s->h + 1) / 2 : s->h, x, y;     /* 640x256 was made for them */
    ULONG depth = GetBitMapAttr(zscr->RastPort.BitMap, BMA_DEPTH);
    UBYTE *rgb = NULL, *q;
    ZThumb *t = NULL;
    struct RastPort rp;
    BOOL ok = FALSE;

    if (!s->w || !s->h)
        return NULL;
    if (w > tw || h > th) {
        if (w * th > h * tw) {
            h = h * tw / w;
            w = tw;
        } else {
            w = w * th / h;
            h = th;
        }
        if (!w) w = 1;
        if (!h) h = 1;
    }
    if (depth > 8 && !CgfxBase && !(CgfxBase = OpenLibrary((STRPTR)"cybergraphics.library", 40)))
        return NULL;
    if (!(rgb = AllocVec(w * h * 3, MEMF_ANY)) || !(t = AllocVec(sizeof(*t), MEMF_ANY | MEMF_CLEAR)) ||
        !(t->bm = AllocBitMap(w, h, depth, BMF_MINPLANES, zscr->RastPort.BitMap)))
        goto out;
    t->w = w;
    t->h = h;
    t->bytes = (((w + 15) & ~15) * h * (depth > 16 ? 32 : depth > 8 ? 16 : depth) >> 3) + 64;
    for (q = rgb, y = 0; y < h; y++) {
        ULONG y0 = y * s->h / h, y1 = ((y + 1) * s->h + h - 1) / h;
        for (x = 0; x < w; x++) {
            ULONG x0 = x * s->w / w, x1 = ((x + 1) * s->w + w - 1) / w, r = 0, g = 0, b = 0, n = 0, i, k;
            for (i = y0; i < y1; i++)
                for (k = x0; k < x1; k++, n++) {
                    UWORD c = s->px[i * s->w + k];
                    r += c >> 11;
                    g += c >> 5 & 63;
                    b += c & 31;
                }
            *q++ = r * 255 / (n * 31);
            *q++ = g * 255 / (n * 63);
            *q++ = b * 255 / (n * 31);
        }
    }
    InitRastPort(&rp);
    rp.BitMap = t->bm;
    if (depth > 8) {
        write_rgb(&rp, rgb, w, h);
        ok = TRUE;
    } else {
        WORD *cube = AllocVec(512 * sizeof(WORD), MEMF_ANY);
        UBYTE *pens = AllocVec(w * h, MEMF_ANY);
        if (cube && pens) {
            memset(cube, 0xFF, 512 * sizeof(WORD));
            for (q = rgb, y = 0; y < h; y++)
                for (x = 0; x < w; x++, q += 3)
                    pens[y * w + x] = pen_for(cube, zscr->ViewPort.ColorMap, q, x, y);
            WriteChunkyPixels(&rp, 0, 0, w - 1, h - 1, pens, w);
            ok = TRUE;
        }
        if (cube) FreeVec(cube);
        if (pens) FreeVec(pens);
    }
    WaitBlit();
out:
    if (rgb) FreeVec(rgb);
    if (!ok && t) {
        thumb_free(t);
        t = NULL;
    }
    return t;
}

static void one(void)
{
    Rec r;
    Small *s;
    const char *f = path_file(rq.path);
    ULONG dl = f - rq.path;

    memset(&r, 0, sizeof(r));
    r.hash = hash_of(f, strlen(f), 2166136261UL);
    r.hash2 = hash_of(f, strlen(f), 0x5A6F7272UL);
    r.size = rq.size;
    r.date = rq.date;
    keep_open(rq.path, dl);
    if (!(s = keep_find(&r))) {
        Small none = { 0, 0, { 0 } };
        /* it takes some times its size to unpack: leave the memory to others */
        if (rq.size > FILE_MAX || rq.size * 4 + (512UL << 10) > AvailMem(MEMF_ANY))
            return;
        s = read_pic(rq.path);
        if (s || AvailMem(MEMF_ANY) > (4UL << 20))      /* not for want of memory: do not try again */
            keep_add(&r, s ? s : &none);
        if (!s)
            return;
    }
    rq.out = to_screen(s, rq.tw, rq.th, rq.flat);
    FreeVec(s);
}

static void entry(void)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    me->pr_WindowPtr = (APTR)-1;        /* no "insert volume" requesters */
    while (!rq.quit) {
        if (rq.state == R_BUSY) {
            one();
            Forbid();
            rq.state = R_DONE;
            Signal(owner, 1UL << sig);
            Permit();
        } else
            Wait(SIGBREAKF_CTRL_F);
    }
    keep_forget();
    if (CgfxBase)
        CloseLibrary(CgfxBase);
    CgfxBase = NULL;
    Forbid();                           /* until this code is left */
    child = NULL;
}

/* ------------------------------------------------------------------ */
/* main task side                                                      */

/* The pictures of a planar screen are in chip memory, that is little and
 * everybody's; those of a graphics card are not. */
BOOL thumbs_room(ULONG *max)
{
    ULONG chip = GetBitMapAttr(zscr->RastPort.BitMap, BMA_FLAGS) & BMF_STANDARD ? MEMF_CHIP : MEMF_ANY;
    ULONG avail = AvailMem(chip);
    *max = avail / 16;
    if (*max > (1UL << 20))
        *max = 1UL << 20;
    return avail > (chip == MEMF_CHIP ? 192UL << 10 : 512UL << 10);
}

void thumb_free(ZThumb *t)
{
    if (!t)
        return;
    if (t->bm) {
        WaitBlit();
        FreeBitMap(t->bm);
    }
    FreeVec(t);
}

ULONG thumbs_sigmask(void)
{
    return sig >= 0 ? 1UL << sig : 0;
}

BOOL thumbs_idle(void)
{
    return rq.state == R_IDLE;
}

/* ask for the picture of e. thumbs_done() gives it to it */
BOOL thumbs_want(Pane *p, ZEntry *e, UWORD tw, UWORD th, BOOL flat)
{
    if (rq.state != R_IDLE)
        return FALSE;
    if (sig < 0 && (sig = AllocSignal(-1)) < 0)
        return FALSE;
    owner = FindTask(NULL);
    pane_entry_path(p, e, rq.path, sizeof(rq.path));
    rq.size = e->size;
    rq.date = e->date;
    rq.tw = tw;
    rq.th = th;
    rq.flat = flat;
    rq.p = p;
    rq.gen = p->gen;
    rq.e = e;
    rq.out = NULL;
    rq.quit = FALSE;
    rq.state = R_BUSY;
    if (!child) {
        Forbid();
        child = CreateNewProcTags(NP_Entry, (ULONG)entry, NP_Name, (ULONG)"Zorro Thumbnails",
                                  NP_StackSize, 32768, NP_Priority, -1, TAG_DONE);
        Permit();
        if (!child) {
            rq.state = R_IDLE;
            return FALSE;
        }
    } else
        Signal(&child->pr_Task, SIGBREAKF_CTRL_F);
    return TRUE;
}

/* the signal came: the picture, if the entry it is of is still there */
void thumbs_done(void)
{
    ZWinCtx *c;
    ZThumb *t = rq.out;
    ULONG n;
    int i;
    if (rq.state != R_DONE)
        return;
    rq.out = NULL;
    rq.state = R_IDLE;
    FOR_WINDOWS(c)
        for (i = 0; i < ZPANES; i++) {
            Pane *p = &c->pane[i];
            if (p != rq.p || p->gen != rq.gen)
                continue;
            for (n = 0; n < p->lst.count; n++)
                if (p->lst.ent[n] == rq.e) {
                    grid_thumb(p, rq.e, t, rq.tw);
                    return;
                }
        }
    thumb_free(t);
}

void thumbs_cleanup(void)
{
    if (child) {
        rq.quit = TRUE;
        Signal(&child->pr_Task, SIGBREAKF_CTRL_F);
        while (child)
            Delay(3);
    }
    thumb_free(rq.out);
    rq.out = NULL;
    rq.state = R_IDLE;
    if (sig >= 0)
        FreeSignal(sig);
    sig = -1;
}
