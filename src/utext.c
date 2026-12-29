/* utext.c - names in any alphabet
 *
 * The system's fonts have 256 letters. A string that is valid UTF-8 with
 * something beyond ASCII is drawn by Zorro.text (utdraw.c), a file of its
 * own next to Zorro, that is loaded when the first such name is seen; all
 * other strings go to Text() untouched. Without that file such names look as
 * the system draws them. */
#include <string.h>
#include <exec/memory.h>
#include <graphics/rastport.h>
#include <graphics/text.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/utility.h>
#include <devices/keymap.h>
#include <proto/keymap.h>
#include "utext.h"
#include "utf8.h"
#include "mod/modapi.h"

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

/* The list and the icons are also drawn by input.device (the wheel), that
 * cannot load anything: netmod_text() gives it only what is there already,
 * and ut_prepare() came before. */
#define CALL(x, type) ((type)ex[x])

LONG ut_length(struct RastPort *rp, const char *str, LONG n)
{
    APTR *ex;
    if (!ut_wide(str, n) || !(ex = netmod_text()))
        return TextLength(rp, (STRPTR)str, n);
    return CALL(ZX_LENGTH, LONG (*)(struct RastPort *, const char *, LONG))(rp, str, n);
}

LONG ut_fit(struct RastPort *rp, const char *str, LONG n, LONG width)
{
    struct TextExtent te;
    APTR *ex;
    if (n <= 0 || (width <= 0 && !ut_wide(str, n)))
        return 0;
    if (!ut_wide(str, n) || !(ex = netmod_text()))
        return width <= 0 ? 0 : TextFit(rp, (STRPTR)str, n, &te, NULL, 1, width, rp->TxHeight + 1);
    return CALL(ZX_FIT, LONG (*)(struct RastPort *, const char *, LONG, LONG))(rp, str, n, width);
}

/* the letters of s for this font, before anyone else has to draw them */
void ut_prepare(struct TextFont *tf, const char *str, LONG n)
{
    APTR *ex;
    if (tf && ut_wide(str, n) && (ex = netmod_text()))
        CALL(ZX_PREPARE, void (*)(struct TextFont *, const char *, LONG))(tf, str, n);
}

void ut_text(struct RastPort *rp, const char *str, LONG n)
{
    APTR *ex;
    if (n <= 0)
        return;
    if (!ut_wide(str, n) || !(ex = netmod_text()))
        Text(rp, (STRPTR)str, n);
    else
        CALL(ZX_TEXT, void (*)(struct RastPort *, const char *, LONG))(rp, str, n);
}

void ut_free(void)
{
    APTR *ex = netmod_text_loaded();
    if (ex)
        CALL(ZX_FREE, void (*)(void))();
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
    WORD set = -1;                      /* asked every time: ZorroKeys changes it while we run */
    struct Library *KeymapBase;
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
