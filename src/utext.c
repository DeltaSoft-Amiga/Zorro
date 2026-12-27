/* utext.c - names in any alphabet
 *
 * The system's fonts have 256 letters. A string that is valid UTF-8 with
 * something beyond ASCII is drawn here: what Latin-1 has, with the font of
 * the RastPort; the rest, with the first TrueType font of UT_DIR that has the
 * letter. No language is chosen anywhere: a new font in the drawer is a new
 * alphabet. All other strings go to Text() untouched, and nothing is loaded
 * until the first such name is seen.
 *
 * Right-to-left runs (Hebrew, Arabic) are turned round and Arabic letters
 * joined. The syllables of the Indian alphabets are made by indic.c: they
 * come as signs of a font (SIGN), not as letters. */
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <graphics/rastport.h>
#include <graphics/text.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <proto/utility.h>
#include <devices/keymap.h>
#include <proto/keymap.h>
#include "utext.h"
#include "indic.h"

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../third_party/stb/stb_truetype.h"
#pragma GCC diagnostic pop

#define MAXFONTS  48
#define MAXCHARS  256           /* of one string */
#define HASH      256
#define MAXGLYPHS 1500

/* what is drawn: a letter, or SIGN | font << 16 | the font's number of the sign */
#define SIGN 0x80000000UL
struct UText {
    ULONG v[MAXCHARS];
    struct { WORD x, y, adv; } at[MAXCHARS];    /* of signs only: from the pen, up; and the pen's way */
};

struct UFont {
    char  name[108];
    LONG  size;
    UBYTE *data;                /* the whole file, once one of its letters is wanted */
    BOOL  bad, looked;
    UBYTE *cmap;                /* its table of letters: enough to know what it has */
    LONG  cmaplen, sub;
    stbtt_fontinfo fi;
    WORD  px;                   /* size of the letters for this height of the system's font: */
    LONG  k;                    /* pixels << 14 for one unit of the font */
    InPlan *plan;               /* of an Indian script */
    BOOL  noplan;
};
/* a word of an Indian script, ready */
struct UWordy {
    struct UWordy *next;
    WORD  px, k, n;                     /* height, letters, signs */
    ULONG *raw;                         /* the letters */
    struct USign { ULONG v; WORD x, y, adv, first; } sg[1];     /* first: the letter its syllable begins with */
};
struct UGlyph {
    struct UGlyph *next;
    ULONG cp;
    WORD  px, adv, x, y, w, h, mod;     /* px: height of the font it goes with */
    UBYTE *bits;                        /* chip memory: BltTemplate() */
};

static struct UFont *fonts;
static WORD   nfonts = -1;              /* -1: drawer not read yet */
static struct UGlyph *hash[HASH];
static WORD   nglyphs;
#define WHASH 128
#define MAXWORDS 1000
static struct UWordy *words[WHASH];
static WORD   nwords;

/* The list and the icons are also drawn by input.device (the wheel): no DOS
 * there and little stack, so other tasks only use what is made already
 * (ut_prepare). A letter goes into the table when it is complete; to take
 * letters out, the owner waits until nobody draws. */
static struct Task *owner;
static struct SignalSemaphore busy;

static BOOL mine(void)
{
    struct Task *me = FindTask(NULL);
    if (!owner && me->tc_Node.ln_Type == NT_PROCESS) {
        InitSemaphore(&busy);
        owner = me;
    }
    return me == owner;
}

/* one character of s; FALSE if it is not UTF-8 */
static BOOL get(const UBYTE **sp, const UBYTE *end, ULONG *cp)
{
    static const ULONG least[4] = { 0, 0x80, 0x800, 0x10000 };
    const UBYTE *s = *sp;
    ULONG c = *s++;
    WORD k, i;
    if (c >= 0x80) {
        if ((c & 0xE0) == 0xC0)      { c &= 0x1F; k = 1; }
        else if ((c & 0xF0) == 0xE0) { c &= 0x0F; k = 2; }
        else if ((c & 0xF8) == 0xF0) { c &= 0x07; k = 3; }
        else return FALSE;
        for (i = 0; i < k; i++) {
            if (s >= end || (*s & 0xC0) != 0x80)
                return FALSE;
            c = (c << 6) | (*s++ & 0x3F);
        }
        if (c < least[k] || c > 0x10FFFF || (c >= 0xD800 && c < 0xE000))
            return FALSE;
    }
    *cp = c;
    *sp = s;
    return TRUE;
}

/* TRUE: UTF-8 with something beyond ASCII. Half a character at the end is
 * no fault of the string: names are cut at a number of bytes */
BOOL ut_wide(const char *str, LONG n)
{
    const UBYTE *s = (const UBYTE *)str, *end = s + n;
    BOOL wide = FALSE;
    ULONG c;
    while (s < end) {
        if (*s < 0x80) { s++; continue; }
        if (!get(&s, end, &c))
            return wide && end - s < 4 && *s >= 0xC2;
        wide = TRUE;
    }
    return wide;
}

static int by_name(const void *a, const void *b)
{
    return Stricmp((STRPTR)((const struct UFont *)a)->name, (STRPTR)((const struct UFont *)b)->name);
}

static void read_drawer(void)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    struct FileInfoBlock *fib;
    APTR win = me->pr_WindowPtr;
    BPTR l;
    nfonts = 0;
    if (!(fonts = AllocVec(MAXFONTS * sizeof(*fonts), MEMF_CLEAR)))
        return;
    me->pr_WindowPtr = (APTR)-1;
    if ((l = Lock((STRPTR)UT_DIR, ACCESS_READ))) {
        if ((fib = AllocDosObject(DOS_FIB, NULL))) {
            if (Examine(l, fib))
                while (nfonts < MAXFONTS && ExNext(l, fib)) {
                    LONG k = strlen(fib->fib_FileName);
                    if (fib->fib_DirEntryType < 0 && k > 4 && k < 100 &&
                        !Stricmp(fib->fib_FileName + k - 4, (STRPTR)".ttf")) {
                        strcpy(fonts[nfonts].name, (char *)fib->fib_FileName);
                        fonts[nfonts++].size = fib->fib_Size;
                    }
                }
            FreeDosObject(DOS_FIB, fib);
        }
        UnLock(l);
    }
    me->pr_WindowPtr = win;
    qsort(fonts, nfonts, sizeof(*fonts), by_name);
}

#define W16(p) (((ULONG)(p)[0] << 8) | (p)[1])
#define W32(p) ((W16(p) << 16) | W16((p) + 2))

static BPTR open_font(struct UFont *f)
{
    char path[160];
    strcpy(path, UT_DIR);
    AddPart((STRPTR)path, (STRPTR)f->name, sizeof(path));
    return Open((STRPTR)path, MODE_OLDFILE);
}

/* only the cmap table, so that a font of 4 MB is not read for a letter it has not got */
static void look(struct UFont *f)
{
    UBYTE h[12 + 16 * 40];
    LONG n, i, tabs, best = 0;
    BPTR fh;
    f->looked = TRUE;
    if (!(fh = open_font(f)))
        return;
    n = Read(fh, h, sizeof(h));
    tabs = n >= 12 ? W16(h + 4) : 0;
    for (i = 0; i < tabs && 28 + 16 * i <= n; i++) {
        UBYTE *t = h + 12 + 16 * i;
        ULONG off = W32(t + 8), len = W32(t + 12);
        if (memcmp(t, "cmap", 4) || len < 12 || len > 512 * 1024 || off > (ULONG)f->size || off + len > (ULONG)f->size)
            continue;
        if ((f->cmap = AllocVec(len, MEMF_ANY))) {
            Seek(fh, off, OFFSET_BEGINNING);
            if (Read(fh, f->cmap, len) != (LONG)len) {
                FreeVec(f->cmap);
                f->cmap = NULL;
            }
            f->cmaplen = len;
        }
        break;
    }
    Close(fh);
    if (!f->cmap)
        return;
    tabs = W16(f->cmap + 2);
    for (i = 0; i < tabs && 12 + 8 * i <= f->cmaplen; i++) {
        UBYTE *t = f->cmap + 4 + 8 * i;
        LONG pl = W16(t), en = W16(t + 2), good = pl == 3 && en == 10 ? 3 : pl == 0 && en != 5 ? 1 : pl == 3 && en == 1 ? 2 : 0;
        if (good > best && W32(t + 4) + 16 < (ULONG)f->cmaplen) {
            best = good;
            f->sub = W32(t + 4);
        }
    }
}

static BOOL has(struct UFont *f, ULONG cp)
{
    static stbtt_fontinfo q;
    if (!f->looked) look(f);
    if (!f->cmap || !f->sub || f->bad) return FALSE;
    stbtt_ini = f->cmap; stbtt_largo = f->cmaplen; stbtt_hondo = 0;
    q.data = f->cmap;
    q.index_map = f->sub;
    return stbtt_FindGlyphIndex(&q, cp) != 0;
}

/* the file in memory; it stays there */
static BOOL load(struct UFont *f)
{
    BPTR fh;
    if (f->data) return TRUE;
    if (f->bad) return FALSE;
    f->bad = TRUE;
    /* never the last memory of the machine */
    if (f->size < 1024 || AvailMem(MEMF_LARGEST) < (ULONG)f->size + 512 * 1024)
        return FALSE;
    if (!(f->data = AllocVec(f->size, MEMF_ANY)))
        return FALSE;
    if ((fh = open_font(f))) {
        if (Read(fh, f->data, f->size) == f->size) {
            stbtt_ini = f->data;
            stbtt_largo = f->size;
            stbtt_hondo = 0;
            if (stbtt_InitFont(&f->fi, f->data, stbtt_GetFontOffsetForIndex(f->data, 0)))
                f->bad = FALSE;
        }
        Close(fh);
    }
    if (f->bad) {
        FreeVec(f->data);
        f->data = NULL;
        return FALSE;
    }
    return TRUE;
}

/* number of a letter's sign, without stb_truetype: its limits are variables,
 * and input.device asks too */
static ULONG sign_of(void *ref, ULONG c)
{
    struct UFont *f = ref;
    UBYTE *t = f->cmap + f->sub;
    ULONG room = f->cmaplen - f->sub, n, i;
    if (W16(t) == 4) {
        ULONG e = 14, sg = W16(t + 6);
        for (i = 0; i < sg && e + i + 2 <= room; i += 2)
            if (c <= W16(t + e + i)) {
                ULONG st = e + sg + 2 + i, dl = st + sg, ro = dl + sg, g;
                if (ro + 2 > room || c < W16(t + st)) return 0;
                if (!W16(t + ro)) return (c + W16(t + dl)) & 0xFFFF;
                g = ro + W16(t + ro) + 2 * (c - W16(t + st));
                if (g + 2 > room) return 0;
                g = W16(t + g);
                return g ? (g + W16(t + dl)) & 0xFFFF : 0;
            }
    } else if (W16(t) == 12) {
        n = W32(t + 12);
        for (i = 0; i < n && 28 + 12 * i <= room; i++)
            if (c <= W32(t + 20 + 12 * i))
                return c >= W32(t + 16 + 12 * i) ? W32(t + 24 + 12 * i) + c - W32(t + 16 + 12 * i) : 0;
    }
    return 0;
}

static void free_glyphs(void)
{
    WORD i;
    if (!owner)
        return;
    ObtainSemaphore(&busy);
    for (i = 0; i < HASH; i++)
        while (hash[i]) {
            struct UGlyph *g = hash[i];
            hash[i] = g->next;
            if (g->bits) FreeVec(g->bits);
            FreeVec(g);
        }
    nglyphs = 0;
    for (i = 0; i < WHASH; i++)
        while (words[i]) {
            struct UWordy *w = words[i];
            words[i] = w->next;
            FreeVec(w);
        }
    nwords = 0;
    ReleaseSemaphore(&busy);
}

void ut_free(void)
{
    WORD i;
    free_glyphs();
    for (i = 0; i < nfonts; i++) {
        if (fonts[i].data) FreeVec(fonts[i].data);
        if (fonts[i].cmap) FreeVec(fonts[i].cmap);
        if (fonts[i].plan) FreeVec(fonts[i].plan);
    }
    if (fonts) FreeVec(fonts);
    fonts = NULL;
    nfonts = -1;
}

/* the letter for a font px high with this baseline; NULL: no memory */
static void make(struct UGlyph *g, ULONG cp, WORD px, WORD baseline);

static struct UGlyph *glyph(ULONG cp, WORD px, WORD baseline)
{
    struct UGlyph *g, **at = &hash[(cp ^ (cp >> 8) ^ px) & (HASH - 1)];
    for (g = *at; g; g = g->next)
        if (g->cp == cp && g->px == px)
            return g;
    if (!mine() || !(g = AllocVec(sizeof(*g), MEMF_CLEAR)))
        return NULL;
    g->cp = cp;
    g->px = px;
    make(g, cp, px, baseline);
    g->next = *at;
    *at = g;
    nglyphs++;
    return g;
}

static void make(struct UGlyph *g, ULONG cp, WORD px, WORD baseline)
{
    struct UFont *f = NULL;
    int i, gi = 0, x0, y0, x1, y1, adv, lsb;
    float k;

    if (nfonts < 0)
        read_drawer();
    if ((cp & SIGN) && (WORD)((cp >> 16) & 0xFF) < nfonts && fonts[(cp >> 16) & 0xFF].data) {
        f = &fonts[(cp >> 16) & 0xFF];
        stbtt_ini = f->data; stbtt_largo = f->size; stbtt_hondo = 0;
        gi = cp & 0xFFFF;
    }
    for (i = 0; i < nfonts && !gi; i++)
        if (has(&fonts[i], cp) && load(&fonts[i])) {
            f = &fonts[i];
            stbtt_ini = f->data; stbtt_largo = f->size; stbtt_hondo = 0;
            gi = stbtt_FindGlyphIndex(&f->fi, cp);
        }
    if (!gi) {                          /* no font has it: a box */
        g->w = px / 2; g->h = baseline > 2 ? baseline - 1 : 1;
        g->adv = g->w + 2; g->x = 1; g->y = -g->h;
        g->mod = ((g->w + 15) >> 4) << 1;
        if ((g->bits = AllocVec(g->mod * g->h, MEMF_CHIP | MEMF_CLEAR)))
            for (y0 = 0; y0 < g->h; y0++)
                for (x0 = 0; x0 < g->w; x0++)
                    if (!x0 || !y0 || x0 == g->w - 1 || y0 == g->h - 1)
                        g->bits[y0 * g->mod + (x0 >> 3)] |= 0x80 >> (x0 & 7);
        return;
    }
    k = stbtt_ScaleForMappingEmToPixels(&f->fi, UT_LINE(px) * 0.88f);
    stbtt_GetGlyphHMetrics(&f->fi, gi, &adv, &lsb);
    stbtt_GetGlyphBitmapBox(&f->fi, gi, k, k, &x0, &y0, &x1, &y1);
    g->adv = (WORD)(adv * k + 0.5f);
    if (x1 <= x0 || y1 <= y0 || x1 - x0 > 8 * px || y1 - y0 > 4 * px)
        return;
    g->x = x0; g->y = y0; g->w = x1 - x0; g->h = y1 - y0;
    g->mod = ((g->w + 15) >> 4) << 1;
    {
        UBYTE *grey = AllocVec(g->w * g->h, MEMF_CLEAR);
        if (grey && (g->bits = AllocVec(g->mod * g->h, MEMF_CHIP | MEMF_CLEAR))) {
            int x, y;
            stbtt_MakeGlyphBitmap(&f->fi, grey, g->w, g->h, g->w, k, k, gi);
            for (y = 0; y < g->h; y++)
                for (x = 0; x < g->w; x++) {
                    /* a thin stroke between two pixels: the darker one */
                    UBYTE *p = grey + y * g->w + x;
                    int v = *p, r = x < g->w - 1 ? p[1] : 0, l = x ? p[-1] : 0;
                    int d = y < g->h - 1 ? p[g->w] : 0, u = y ? p[-g->w] : 0;
                    if (v >= 112 || (v >= 40 &&
                        ((r < 112 && v + r >= 150 && v >= r) || (l < 112 && v + l >= 150 && v > l) ||
                         (d < 112 && v + d >= 150 && v >= d) || (u < 112 && v + u >= 150 && v > u))))
                        g->bits[y * g->mod + (x >> 3)] |= 0x80 >> (x & 7);
                }
        }
        if (grey) FreeVec(grey);
    }
}

/* the letters nobody sees: joiners, marks of direction, BOM */
static BOOL unseen(ULONG c)
{
    return c < 32 || (c >= 0x7F && c < 0xA0) || c == 0xAD || (c >= 0x200B && c <= 0x200F) || (c >= 0x202A && c <= 0x202E) ||
           (c >= 0x2060 && c <= 0x2069) || (c >= 0xFE00 && c <= 0xFE0F) || c == 0xFEFF;
}

/* a mark that goes on the letter before it */
static BOOL mark(ULONG c)
{
    return (c >= 0x300 && c < 0x370) || (c >= 0x591 && c <= 0x5BD) || c == 0x5BF || c == 0x5C1 || c == 0x5C2 ||
           (c >= 0x64B && c <= 0x65F) || c == 0x670;
}

/* Arabic: the first of the letter's forms in Unicode (alone, end, start,
 * middle) and how many it has; 0: not a letter that joins */
static ULONG forms(ULONG c, WORD *n)
{
    static const UBYTE at[] = {         /* 0x621.., less 0xFE00 */
        0x80,0x81,0x83,0x85,0x87,0x89,0x8D,0x8F,0x93,0x95,0x99,0x9D,0xA1,0xA5,0xA9,0xAB,0xAD,0xAF,0xB1,0xB5,0xB9,0xBD,0xC1,0xC5,0xC9,0xCD,
        0,0,0,0,0,0, 0xD1,0xD5,0xD9,0xDD,0xE1,0xE5,0xE9,0xED,0xEF,0xF1,0xF5 };
    *n = 4;
    if (c >= 0x621 && c <= 0x64A && at[c - 0x621]) {
        *n = c == 0x64A ? 4 : at[c - 0x620] ? at[c - 0x620] - at[c - 0x621] : 4;
        return 0xFE00 + at[c - 0x621];
    }
    switch (c) {                        /* Persian, Urdu */
    case 0x67E: return 0xFB56;
    case 0x686: return 0xFB7A;
    case 0x698: *n = 2; return 0xFB8A;
    case 0x6A9: return 0xFB8E;
    case 0x6AF: return 0xFB92;
    case 0x6CC: return 0xFBFC;
    }
    *n = 0;
    return 0;
}

static BOOL any_has(ULONG cp)
{
    WORD i;
    struct UGlyph *g;
    if (!mine()) {                      /* no DOS here: what was made before says it */
        for (i = 0; i < HASH; i++)
            for (g = hash[i]; g; g = g->next)
                if (g->cp == cp) return TRUE;
        return FALSE;
    }
    if (nfonts < 0) read_drawer();
    for (i = 0; i < nfonts; i++)
        if (has(&fonts[i], cp)) return TRUE;
    return FALSE;
}

/* the letters of v as they are drawn, still in the order they are read */
static WORD shape(ULONG *v, WORD k)
{
    WORD i, j, out = 0, n, pn;
    BOOL joined = FALSE;                /* the letter before holds out its hand */
    for (i = 0; i < k; i++) {
        ULONG f, c = v[i];
        BOOL next;
        if (mark(c)) { v[out++] = c; continue; }
        if (!(f = forms(c, &n))) {
            joined = c == 0x640;
            v[out++] = c;
            continue;
        }
        for (j = i + 1; j < k && mark(v[j]); j++) ;
        if (c == 0x644 && j == i + 1 && j < k &&
            (v[j] == 0x622 || v[j] == 0x623 || v[j] == 0x625 || v[j] == 0x627)) {       /* lam and alef: one sign */
            ULONG la = (v[j] == 0x622 ? 0xFEF5 : v[j] == 0x623 ? 0xFEF7 : v[j] == 0x625 ? 0xFEF9 : 0xFEFB) + (joined ? 1 : 0);
            if (any_has(la)) {
                v[out++] = la;
                joined = FALSE;
                i = j;
                continue;
            }
        }
        next = FALSE;
        if (n == 4 && j < k) {
            forms(v[j], &pn);
            next = pn > 1 || v[j] == 0x640;
        }
        if (n > 1) {
            f += joined ? (next ? 3 : 1) : next ? 2 : 0;
            if (any_has(f)) c = f;
        }
        v[out++] = c;
        joined = next;
    }
    return out;
}

static BOOL rtl(ULONG c)
{
    return (c >= 0x590 && c < 0x900) || (c >= 0xFB1D && c < 0xFE00) || (c >= 0xFE70 && c < 0xFEFF);
}

static WORD width_of(struct RastPort *rp, ULONG c)
{
    struct UGlyph *g;
    if (unseen(c)) return 0;
    if (c < 256) {
        UBYTE b = c;
        return TextLength(rp, (STRPTR)&b, 1);
    }
    return (g = glyph(c, rp->TxHeight, rp->TxBaseline)) ? g->adv : rp->TxHeight / 2;
}

/* a run of one Indian script from i on: where it ends (i: none begins here) */
static WORD run_end(const ULONG *raw, WORD i, WORD k)
{
    ULONG script = 0, c;
    WORD j;
    if (!in_letter(raw[i])) return i;
    for (j = i; j < k; j++) {
        c = raw[j];
        if (c == 0x200C || c == 0x200D || (in_common(c) && c < 0x964)) continue;
        if (!in_letter(c) || in_common(c) || (script && script != c >> 7)) break;
        script = c >> 7;
    }
    return script ? j : i;
}

/* the signs of a run of k letters; NULL: it cannot be done. Only the owner makes them, the others find what is ready */
static struct UWordy *signs(const ULONG *raw, WORD k, WORD px)
{
    struct UFont *f = NULL;
    struct UWordy *w, **at;
    InGlyph *g;
    void *work;
    LONG was = 0, now;
    ULONG h = px, c = 0;
    WORD j, a, n;
    for (j = 0; j < k; j++) h = h * 31 + raw[j];
    at = &words[(h ^ (h >> 9)) & (WHASH - 1)];
    for (w = *at; w; w = w->next)
        if (w->px == px && w->k == k && !memcmp(w->raw, raw, k * sizeof(*raw))) return w->n > 0 ? w : NULL;
    if (!mine()) return NULL;
    if (nfonts < 0) read_drawer();
    for (a = 0; a < nfonts && !f; a++) {
        struct UFont *x = &fonts[a];
        if (!x->looked) look(x);
        if (!x->cmap || !x->sub || x->bad || x->noplan) continue;
        for (j = 0; j < k && (raw[j] == 0x200C || raw[j] == 0x200D || sign_of(x, raw[j])); j++) ;
        if (j == k && load(x)) f = x;
    }
    n = -1;
    if (f && (g = AllocVec(MAXCHARS * sizeof(*g) + in_worksize(MAXCHARS), MEMF_ANY))) {
        work = g + MAXCHARS;
        for (j = 0; j < k && (!c || in_common(c)); j++) if (in_letter(raw[j])) c = raw[j];
        if (!f->plan && (f->plan = AllocVec(in_plansize(), MEMF_ANY)) && !in_open(f->plan, f->data, f->size, c, sign_of, f, work)) {
            FreeVec(f->plan);
            f->plan = NULL;
            f->noplan = TRUE;
        }
        if (f->px != px) {
            stbtt_ini = f->data; stbtt_largo = f->size; stbtt_hondo = 0;
            f->k = (LONG)(stbtt_ScaleForMappingEmToPixels(&f->fi, UT_LINE(px) * 0.88f) * 16384.0f + 0.5f);
            f->px = px;
        }
        if (f->plan) n = in_shape(f->plan, raw, k, sign_of, f, g, MAXCHARS, work);
    } else if (f) return NULL;
    else g = NULL;
    /* (also when it cannot be done: that is not tried again for every line of the list) */
    a = n > 0 ? n : 0;
    if ((w = AllocVec(sizeof(*w) + a * sizeof(w->sg[0]) + k * sizeof(*raw), MEMF_ANY))) {
        w->px = px; w->k = k; w->n = n;
        w->raw = (ULONG *)&w->sg[a + 1];
        memcpy(w->raw, raw, k * sizeof(*raw));
        for (j = 0; j < n; j++) {
            struct USign *q = &w->sg[j];
            q->v = SIGN | ((ULONG)(f - fonts) << 16) | g[j].g;
            now = (g[j].end * f->k + 8192) >> 14;
            q->x = ((g[j].x * f->k + 8192) >> 14) - was;
            q->y = (g[j].y * f->k + 8192) >> 14;
            q->adv = now - was;
            q->first = g[j].first;
            was = now;
        }
        w->next = *at;
        *at = w;
        nwords++;
    }
    if (g) FreeVec(g);
    return w && w->n > 0 ? w : NULL;
}

/* the characters of str as they are drawn */
static WORD read_text(const char *str, LONG n, struct UText *t, WORD px)
{
    const UBYTE *s = (const UBYTE *)str, *end = s + n;
    WORD k = 0, i, j, a, m;
    BOOL india = FALSE;
    ULONG c, *raw;
    while (s < end && k < MAXCHARS && get(&s, end, &c)) {
        if (in_letter(c)) india = TRUE;
        if (!unseen(c) || ((c == 0x200C || c == 0x200D) && k && in_letter(t->v[k - 1]))) t->v[k++] = c;
    }
    k = shape(t->v, k);
    if (!india || !(raw = AllocVec(MAXCHARS * sizeof(*raw), MEMF_ANY)))
        return k;
    memcpy(raw, t->v, k * sizeof(*raw));
    for (i = a = 0; i < k && a < MAXCHARS; i = j) {
        struct UWordy *w;
        if ((j = run_end(raw, i, k)) > i && (w = signs(raw + i, j - i, px))) {
            for (m = 0; m < w->n && a < MAXCHARS; m++, a++) {
                t->v[a] = w->sg[m].v;
                t->at[a].x = w->sg[m].x;
                t->at[a].y = w->sg[m].y;
                t->at[a].adv = w->sg[m].adv;
            }
            continue;
        }
        if (j == i) j++;
        for (m = i; m < j && a < MAXCHARS; m++)
            if (!unseen(raw[m])) t->v[a++] = raw[m];
    }
    FreeVec(raw);
    return a;
}

/* the way of the pen for letter i */
static WORD way(struct RastPort *rp, struct UText *t, WORD i)
{
    return t->v[i] & SIGN ? t->at[i].adv : width_of(rp, t->v[i]);
}

LONG ut_length(struct RastPort *rp, const char *str, LONG n)
{
    LONG w = 0;
    struct UText *v;
    WORD k, i;
    if (!ut_wide(str, n) || !(v = AllocVec(sizeof(*v), MEMF_ANY)))
        return TextLength(rp, (STRPTR)str, n);
    mine();
    if (owner) ObtainSemaphoreShared(&busy);
    k = read_text(str, n, v, rp->TxHeight);
    for (i = 0; i < k; i++)
        w += way(rp, v, i);
    if (owner) ReleaseSemaphore(&busy);
    FreeVec(v);
    return w;
}

static BOOL has_india(const char *str, LONG n)
{
    const UBYTE *s = (const UBYTE *)str, *end = s + n;
    ULONG c;
    while (s < end && get(&s, end, &c)) if (in_letter(c)) return TRUE;
    return FALSE;
}

/* ut_fit() for a string with Indian letters: cut between syllables only */
static LONG fit_india(struct RastPort *rp, const char *str, LONG n, LONG width)
{
    const UBYTE *s = (const UBYTE *)str, *end = s + n;
    struct { ULONG raw[MAXCHARS]; LONG at[MAXCHARS + 1]; } *b = AllocVec(sizeof(*b), MEMF_ANY);
    WORD k = 0, i, j, m, first;
    LONG w = 0, good = 0;
    if (!b) return 0;
    while (s < end && k < MAXCHARS) {
        b->at[k] = s - (const UBYTE *)str;
        if (!get(&s, end, &b->raw[k])) break;
        k++;
    }
    b->at[k] = s - (const UBYTE *)str;
    if (owner) ObtainSemaphoreShared(&busy);
    for (i = 0; i < k && w <= width; i = j) {
        struct UWordy *y;
        if ((j = run_end(b->raw, i, k)) > i && (y = signs(b->raw + i, j - i, rp->TxHeight))) {
            for (m = first = 0; m < y->n && w <= width; m++) {
                if (y->sg[m].first != first) good = b->at[i + (first = y->sg[m].first)];
                w += y->sg[m].adv;
            }
        } else
            w += width_of(rp, b->raw[(j = i + 1) - 1]);
        if (w <= width) good = b->at[j];
    }
    if (owner) ReleaseSemaphore(&busy);
    FreeVec(b);
    return good;
}

LONG ut_fit(struct RastPort *rp, const char *str, LONG n, LONG width)
{
    const UBYTE *s = (const UBYTE *)str, *end = s + n, *was = s;
    LONG w = 0;
    ULONG c;
    if (n > 0 && ut_wide(str, n) && ut_length(rp, str, n) <= width)
        return n;                       /* (joined letters are narrower than their sum) */
    if (width <= 0 || n <= 0)
        return 0;
    if (!ut_wide(str, n)) {
        struct TextExtent te;
        return TextFit(rp, (STRPTR)str, n, &te, NULL, 1, width, rp->TxHeight + 1);
    }
    if (has_india(str, n))
        return fit_india(rp, str, n, width);
    while (s < end && get(&s, end, &c)) {
        if ((w += width_of(rp, c)) > width)
            break;
        was = s;
    }
    return was - (const UBYTE *)str;
}

/* the letters of s for this font, before anyone else has to draw them */
void ut_prepare(struct TextFont *tf, const char *str, LONG n)
{
    struct UText *v;
    WORD k, i;
    if (!tf || !ut_wide(str, n) || !(v = AllocVec(sizeof(*v), MEMF_ANY)))
        return;
    if ((nglyphs >= MAXGLYPHS || nwords >= MAXWORDS) && mine())
        free_glyphs();
    k = read_text(str, n, v, tf->tf_YSize);
    for (i = 0; i < k; i++)
        if (v->v[i] > 255) glyph(v->v[i], tf->tf_YSize, tf->tf_Baseline);
    FreeVec(v);
}

void ut_text(struct RastPort *rp, const char *str, LONG n)
{
    struct UText *t;
    ULONG *v, c;
    WORD up = rp->TxBaseline + UT_UP(rp->TxHeight), down = rp->TxHeight - rp->TxBaseline + UT_DOWN(rp->TxHeight);
    UBYTE mode = rp->DrawMode;
    WORD k, i, j, x, y;
    if (n <= 0)
        return;
    if (!ut_wide(str, n) || !(t = AllocVec(sizeof(*t), MEMF_ANY))) {
        Text(rp, (STRPTR)str, n);
        return;
    }
    v = t->v;
    mine();                             /* (the semaphore is there from the first time) */
    if (owner) ObtainSemaphoreShared(&busy);
    k = read_text(str, n, t, rp->TxHeight);
    /* a run of right-to-left letters and the blanks between them, turned round */
    for (i = 0; i < k; i = j) {
        WORD last;
        if (!rtl(v[i])) { j = i + 1; continue; }
        for (j = last = i; j < k && (rtl(v[j]) || v[j] == ' '); j++)
            if (rtl(v[j])) last = j;
        for (j = 0; j < (last - i + 1) / 2; j++) {
            c = v[i + j]; v[i + j] = v[last - j]; v[last - j] = c;
        }
        for (j = i; j <= last; j++)     /* a mark stays behind its letter */
            if (mark(v[j])) {
                WORD b = j;
                while (b < last && mark(v[b])) b++;
                c = v[b];
                for (; b > j; b--) v[b] = v[b - 1];
                v[j] = c;
                while (j < last && mark(v[j + 1])) j++;
            }
        j = last + 1;
    }
    x = rp->cp_x;
    y = rp->cp_y;
    if (rp->DrawMode & JAM2) {          /* the ground of the whole string first */
        LONG w = ut_length(rp, str, n);
        UBYTE fg = rp->FgPen;
        SetDrMd(rp, JAM1);
        if (w > 0) {
            SetAPen(rp, rp->BgPen);
            RectFill(rp, x, y - rp->TxBaseline, x + w - 1, y - rp->TxBaseline + rp->TxHeight - 1);
            SetAPen(rp, fg);
        }
    }
    for (i = 0; i < k; i++) {
        struct UGlyph *g;
        if (v[i] < 256) {               /* a run of the system's font at once */
            UBYTE b[64];
            for (j = 0; i < k && v[i] < 256 && j < 64; i++) b[j++] = v[i];
            i--;
            Move(rp, x, y);
            Text(rp, (STRPTR)b, j);
            x = rp->cp_x;
        } else if ((g = glyph(v[i], rp->TxHeight, rp->TxBaseline))) {
            WORD gx = x + g->x, gy = g->y;
            if (v[i] & SIGN) { gx += t->at[i].x; gy -= t->at[i].y; }
            if (g->bits) {
                /* nothing above or below UT_LINE: the caller clears no more than that */
                WORD top = gy < -up ? -up - gy : 0, h = g->h - top;
                WORD room = down - (gy + top);
                if (h > room) h = room;
                if (h > 0) {
                    BltTemplate((PLANEPTR)(g->bits + top * g->mod), 0, g->mod, rp, gx, y + gy + top, g->w, h);
                    if (rp->AlgoStyle & FSF_BOLD)
                        BltTemplate((PLANEPTR)(g->bits + top * g->mod), 0, g->mod, rp, gx + 1, y + gy + top, g->w, h);
                }
            }
            x += v[i] & SIGN ? t->at[i].adv : g->adv + ((rp->AlgoStyle & FSF_BOLD) && g->adv ? 1 : 0);
        } else
            x += rp->TxHeight / 2;
    }
    if (owner) ReleaseSemaphore(&busy);
    Move(rp, x, y);
    SetDrMd(rp, mode);
    FreeVec(t);
}

/* ------------------------------------------------------------------ */
/* the keyboard                                                        */

/* The upper half of the character sets that keyboards write in (generated from Python's codecs) */
static const UWORD sets[4][128] = {
  { /* ISO-8859-7 */
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0xA0,0x2018,0x2019,0xA3,0x20AC,0x20AF,0xA6,0xA7,0xA8,0xA9,0x37A,0xAB,0xAC,0xAD,0,0x2015,
    0xB0,0xB1,0xB2,0xB3,0x384,0x385,0x386,0xB7,0x388,0x389,0x38A,0xBB,0x38C,0xBD,0x38E,0x38F,
    0x390,0x391,0x392,0x393,0x394,0x395,0x396,0x397,0x398,0x399,0x39A,0x39B,0x39C,0x39D,0x39E,0x39F,
    0x3A0,0x3A1,0,0x3A3,0x3A4,0x3A5,0x3A6,0x3A7,0x3A8,0x3A9,0x3AA,0x3AB,0x3AC,0x3AD,0x3AE,0x3AF,
    0x3B0,0x3B1,0x3B2,0x3B3,0x3B4,0x3B5,0x3B6,0x3B7,0x3B8,0x3B9,0x3BA,0x3BB,0x3BC,0x3BD,0x3BE,0x3BF,
    0x3C0,0x3C1,0x3C2,0x3C3,0x3C4,0x3C5,0x3C6,0x3C7,0x3C8,0x3C9,0x3CA,0x3CB,0x3CC,0x3CD,0x3CE,0,
  },
  { /* ISO-8859-2 */
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0xA0,0x104,0x2D8,0x141,0xA4,0x13D,0x15A,0xA7,0xA8,0x160,0x15E,0x164,0x179,0xAD,0x17D,0x17B,
    0xB0,0x105,0x2DB,0x142,0xB4,0x13E,0x15B,0x2C7,0xB8,0x161,0x15F,0x165,0x17A,0x2DD,0x17E,0x17C,
    0x154,0xC1,0xC2,0x102,0xC4,0x139,0x106,0xC7,0x10C,0xC9,0x118,0xCB,0x11A,0xCD,0xCE,0x10E,
    0x110,0x143,0x147,0xD3,0xD4,0x150,0xD6,0xD7,0x158,0x16E,0xDA,0x170,0xDC,0xDD,0x162,0xDF,
    0x155,0xE1,0xE2,0x103,0xE4,0x13A,0x107,0xE7,0x10D,0xE9,0x119,0xEB,0x11B,0xED,0xEE,0x10F,
    0x111,0x144,0x148,0xF3,0xF4,0x151,0xF6,0xF7,0x159,0x16F,0xFA,0x171,0xFC,0xFD,0x163,0x2D9,
  },
  { /* Windows-1251 */
    0x402,0x403,0x201A,0x453,0x201E,0x2026,0x2020,0x2021,0x20AC,0x2030,0x409,0x2039,0x40A,0x40C,0x40B,0x40F,
    0x452,0x2018,0x2019,0x201C,0x201D,0x2022,0x2013,0x2014,0,0x2122,0x459,0x203A,0x45A,0x45C,0x45B,0x45F,
    0xA0,0x40E,0x45E,0x408,0xA4,0x490,0xA6,0xA7,0x401,0xA9,0x404,0xAB,0xAC,0xAD,0xAE,0x407,
    0xB0,0xB1,0x406,0x456,0x491,0xB5,0xB6,0xB7,0x451,0x2116,0x454,0xBB,0x458,0x405,0x455,0x457,
    0x410,0x411,0x412,0x413,0x414,0x415,0x416,0x417,0x418,0x419,0x41A,0x41B,0x41C,0x41D,0x41E,0x41F,
    0x420,0x421,0x422,0x423,0x424,0x425,0x426,0x427,0x428,0x429,0x42A,0x42B,0x42C,0x42D,0x42E,0x42F,
    0x430,0x431,0x432,0x433,0x434,0x435,0x436,0x437,0x438,0x439,0x43A,0x43B,0x43C,0x43D,0x43E,0x43F,
    0x440,0x441,0x442,0x443,0x444,0x445,0x446,0x447,0x448,0x449,0x44A,0x44B,0x44C,0x44D,0x44E,0x44F,
  },
  { /* ISO-8859-9 */
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0xA0,0xA1,0xA2,0xA3,0xA4,0xA5,0xA6,0xA7,0xA8,0xA9,0xAA,0xAB,0xAC,0xAD,0xAE,0xAF,
    0xB0,0xB1,0xB2,0xB3,0xB4,0xB5,0xB6,0xB7,0xB8,0xB9,0xBA,0xBB,0xBC,0xBD,0xBE,0xBF,
    0xC0,0xC1,0xC2,0xC3,0xC4,0xC5,0xC6,0xC7,0xC8,0xC9,0xCA,0xCB,0xCC,0xCD,0xCE,0xCF,
    0x11E,0xD1,0xD2,0xD3,0xD4,0xD5,0xD6,0xD7,0xD8,0xD9,0xDA,0xDB,0xDC,0x130,0x15E,0xDF,
    0xE0,0xE1,0xE2,0xE3,0xE4,0xE5,0xE6,0xE7,0xE8,0xE9,0xEA,0xEB,0xEC,0xED,0xEE,0xEF,
    0x11F,0xF1,0xF2,0xF3,0xF4,0xF5,0xF6,0xF7,0xF8,0xF9,0xFA,0xFB,0xFC,0x131,0x15F,0xFF,
  },
};

/* The set of the keyboard's letters: 0..3 of sets[], -1 western (Latin-1).
 * The system does not say it, but the keymap has a name */
static WORD kbset(void)
{
    static const struct { const char *n; BYTE set; } m[] = {
        { "greek", 0 }, { "gr", 0 }, { "ellin", 0 }, { "rus", 2 }, { "ukr", 2 }, { "bulg", 2 }, { "cyr", 2 },
        { "pol", 1 }, { "pl", 1 }, { "cz", 1 }, { "cs", 1 }, { "slo", 1 }, { "sk", 1 }, { "hun", 1 }, { "hu", 1 },
        { "mag", 1 }, { "hr", 1 }, { "cro", 1 }, { "yu", 1 }, { "rom", 1 }, { "ro", 1 }, { "tur", 3 }, { "tr", 3 } };
    static WORD set = -2;
    struct Library *KeymapBase;
    if (set != -2)
        return set;
    set = -1;
    if ((KeymapBase = OpenLibrary((STRPTR)"keymap.library", 37))) {
        /* the KeyMap from a file in DEVS:Keymaps is part of a KeyMapNode */
        struct KeyMap *k = AskKeyMapDefault();
        const char *n = k ? ((struct Node *)((UBYTE *)k - sizeof(struct Node)))->ln_Name : NULL;
        UWORD i;
        if (n && !((ULONG)k & 1) && TypeOfMem((APTR)n))
            for (i = 0; i < sizeof(m) / sizeof(m[0]); i++) {
                LONG l = strlen(m[i].n);
                UBYTE next = Strnicmp((STRPTR)n, (STRPTR)m[i].n, l) ? 0 : n[l] | 32;
                if (!Strnicmp((STRPTR)n, (STRPTR)m[i].n, l) && (l > 2 || next < 'a' || next > 'z')) {
                    set = m[i].set;
                    break;
                }
            }
        CloseLibrary(KeymapBase);
    }
    return set;
}

/* What was typed, in UTF-8. Western letters stay as they are (the Amiga's
 * own), unless "wide": the name was in UTF-8 before */
void ut_typed(char *s, ULONG len, BOOL wide)
{
    WORD set = kbset();
    char *t;
    ULONG n = 0;
    const UBYTE *p;
    if ((set < 0 && !wide) || ut_wide(s, strlen(s)) || !(t = AllocVec(len, MEMF_ANY)))
        return;
    for (p = (UBYTE *)s; *p; p++) {
        ULONG c = *p;
        if (c >= 0x80 && set >= 0) c = sets[set][c - 0x80] ? sets[set][c - 0x80] : c;
        if (n + 4 > len) break;
        if (c < 0x80) t[n++] = c;
        else if (c < 0x800) { t[n++] = 0xC0 | c >> 6; t[n++] = 0x80 | (c & 63); }
        else { t[n++] = 0xE0 | c >> 12; t[n++] = 0x80 | ((c >> 6) & 63); t[n++] = 0x80 | (c & 63); }
    }
    t[n] = 0;
    CopyMem(t, s, n + 1);
    FreeVec(t);
}

/* The other way round, into out: FALSE if the keyboard has not got one of
 * its letters ("?" there). What is no UTF-8 is copied */
BOOL ut_typable(const char *s, char *out, ULONG len)
{
    WORD set = kbset(), i;
    const UBYTE *p = (const UBYTE *)s, *end = p + strlen(s);
    BOOL all = TRUE, wide = ut_wide(s, strlen(s));
    ULONG n = 0, c;
    while (p < end && n + 1 < len) {
        if (!wide) { out[n++] = *p++; continue; }
        if (!get(&p, end, &c)) break;
        if (c >= 0x80 && set >= 0) {
            for (i = 0; i < 128 && sets[set][i] != c; i++) ;
            c = i < 128 ? 0x80 + i : 256;
        }
        if (c > 255) { c = '?'; all = FALSE; }
        out[n++] = c;
    }
    out[n] = 0;
    return all;
}

/* Greek, Cyrillic and the accented Latin letters in plain Latin ones; "?": none, "-": nothing */
static const struct { UWORD from, to; const char *t; } latin[] = {
    { 0x100, 0x180,
      "A a A a A a C c C c C c C c D d D d E e E e E e E e E e G g G g G g G g H h H h I i I i I i I i I i ? ? J j K "
      "k k L l L l L l ? ? L l N n N n N n ? N n O o O o O o Oe oe R r R r R r S s S s S s S s T t T t T t U u U u U "
      "u U u U u U u W w Y y Y Z z Z z Z z ?"
    },
    { 0x370, 0x400,
      "? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? A ? E I I ? O ? Y O i A V G D E Z I Th I K L M N X O P R ? S T Y F"
      " Ch Ps O I Y a e i i y a v g d e z i th i k l m n x o p r s s t y f ch ps o i y o y o ? ? ? ? ? ? ? ? ? ? ? ? "
      "? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? Th ? ? ? ? ? ? ? ? ? ? ?"
    },
    { 0x400, 0x4A0,
      "E Yo Dj G Ye Dz I Yi J Lj Nj C K I U Dz A B V G D E Zh Z I Y K L M N O P R S T U F Kh Ts Ch Sh Shch - Y - E Yu"
      " Ya a b v g d e zh z i y k l m n o p r s t u f kh ts ch sh shch - y - e yu ya e yo dj g ye dz i yi j lj nj c k"
      " i u dz ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? G g ? "
      "? ? ? ? ? ? ? ? ? ? ? ? ?"
    },
    { 0x1E00, 0x1F00,
      "A a B b B b B b C c D d D d D d D d D d E e E e E e E e E e F f G g H h H h H h H h H h I i I i K k K k K k L "
      "l L l L l L l M m M m M m N n N n N n N n O o O o O o O o P p P p R r R r R r R r S s S s S s S s S s T t T t "
      "T t T t U u U u U u U u U u V v V v W w W w W w W w W w X x X x Y y Z z Z z Z z h t w y ? ? ? ? Ss ? A a A a A"
      " a A a A a A a A a A a A a A a A a A a E e E e E e E e E e E e E e E e I i I i O o O o O o O o O o O o O o O o"
      " O o O o O o O o U u U u U u U u U u U u U u Y y Y y Y y Y y ? ? ? ? ? ?"
    },
    { 0x1F00, 0x2000,
      "a a a a a a a a A A A A A A A A e e e e e e ? ? E E E E E E ? ? i i i i i i i i I I I I I I I I i i i i i i i "
      "i I I I I I I I I o o o o o o ? ? O O O O O O ? ? y y y y y y y y ? Y ? Y ? Y ? Y o o o o o o o o O O O O O O "
      "O O a a e e i i i i o o y y o o ? ? a a a a a a a a a a a a a a a a i i i i i i i i i i i i i i i i o o o o o "
      "o o o o o o o o o o o a a a a a ? a a A A A A a ? i ? ? ? i i i ? i i E E I I i ? ? ? i i i i ? ? i i I I I I "
      "? ? ? ? y y y y r r y y Y Y Y Y R ? ? ? ? ? o o o ? o o O O O O o ? ? ?"
    },
};

/* For a window's title, that the system writes: s in letters its font has.
 * FALSE: there are none for them */
BOOL ut_latin(const char *str, char *out, ULONG len)
{
    const UBYTE *p = (const UBYTE *)str, *end = p + strlen(str);
    ULONG n = 0, c, i;
    if (!ut_wide(str, strlen(str))) {
        for (; *str && n + 1 < len; str++) out[n++] = *str;
        out[n] = 0;
        return TRUE;
    }
    while (p < end && n + 6 < len && get(&p, end, &c)) {
        const char *t = NULL;
        if (c < 256) { out[n++] = c; continue; }
        if (mark(c) || unseen(c)) continue;
        for (i = 0; i < sizeof(latin) / sizeof(latin[0]); i++)
            if (c >= latin[i].from && c < latin[i].to)
                for (t = latin[i].t, c -= latin[i].from; c; c--)
                    while (*t++ != ' ') ;
        if (!t || *t == '?') return FALSE;
        for (; *t && *t != ' '; t++)
            if (*t != '-') out[n++] = *t;
    }
    out[n] = 0;
    return TRUE;
}
