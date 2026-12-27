/* indic.c - the joined letters of the alphabets of India
 *
 * A syllable of Devanagari, Bengali, Gurmukhi, Gujarati, Oriya, Tamil, Telugu,
 * Kannada or Malayalam is not its letters side by side: vowels go before or
 * around their consonant, consonants melt into one sign. The font says how
 * (tables GSUB and GPOS of OpenType), once the letters are in the order that
 * the OpenType rules for these scripts ask for. This does that and nothing
 * else; tests/indic_test.py compares it with HarfBuzz.
 *
 * No system calls and little stack: input.device draws too. */
#include <string.h>
#include "indic.h"

/* ---- letters --------------------------------------------------------- */

enum { X, C, V, N, H, ZWNJ, ZWJ, M, SM, A, PH, DC, MPST, REPHA, RA, CM, SY, CS };      /* what a letter is */
enum { P_START, P_REPH, P_PREM, P_PREC, P_BASE, P_AMAIN, P_ABOVE, P_BSUB, P_BELOW, P_ASUB, P_BPOST, P_POST, P_APOST, P_SMVD, P_END };
enum { DEVA, BENG, GURU, GUJR, ORYA, TAML, TELU, KNDA, MLYM };

static const char tags[9][9] = { "dev2deva", "bng2beng", "gur2guru", "gjr2gujr", "ory2orya", "tml2taml", "tel2telu", "knd2knda", "mlm2mlym" };
static const UBYTE rephpos[9] = { P_BPOST, P_ASUB, P_BSUB, P_BPOST, P_AMAIN, P_APOST, P_APOST, P_APOST, P_AMAIN };

#define is_in(c, set) ((1UL << (c)) & (set))
#define CONS   ((1UL << C) | (1UL << CS) | (1UL << RA) | (1UL << CM) | (1UL << V) | (1UL << PH) | (1UL << DC))
#define JOINER ((1UL << ZWJ) | (1UL << ZWNJ))
#define MATRA  ((1UL << M) | (1UL << MPST))

static UBYTE category(ULONG c)
{
    ULONG o = c & 0x7F;
    int s = (int)(c >> 7) - 0x12;
    if (c == 0x200C) return ZWNJ;
    if (c == 0x200D) return ZWJ;
    if (c == 0x25CC) return DC;
    if (c == 0xA0 || c == 0x2010) return PH;
    if (c < 0x900 || c >= 0xD80) return X;
    switch (c) {                        /* those out of the common plan */
    case 0x904: case 0x972: return V;
    case 0x93A: case 0x93B: case 0x94E: case 0x94F: return M;
    case 0x953: case 0x954: return SM;
    case 0x980: case 0x9FC: case 0xC80: case 0xD04: return PH;
    case 0x9CE: case 0xA72: case 0xA73: return C;
    case 0x9F0: return RA;
    case 0x9F1: return C;
    case 0x9FE: case 0xA70: case 0xA71: return SM;
    case 0xA40: return MPST;
    case 0xA51: return M;
    case 0xA75: return CM;
    case 0xAF9: case 0xB71: return C;
    case 0xB83: return X;
    case 0xBD7: case 0xC55: case 0xC56: case 0xCD5: case 0xCD6: case 0xD57: return M;
    case 0xB55: return N;
    case 0xCF1: case 0xCF2: return CS;
    case 0xCF3: return SM;
    case 0xC5D: case 0xCDD: case 0xCDE: return C;
    case 0xD3A: return C;
    case 0xD3B: case 0xD3C: return M;
    case 0xD4E: return REPHA;
    case 0xD5F: return V;
    case 0x950: case 0xAD0: case 0xBD0: return X;
    }
    if (c >= 0xAFA && c <= 0xAFF) return c <= 0xAFC ? A : N;
    if (c == 0xC84 || (c >= 0xD58 && c <= 0xD5E)) return X;
    if (s == DEVA && o >= 0x78) return C;
    if (s == DEVA && o >= 0x73 && o <= 0x77) return V;
    if (s == MLYM && ((o >= 0x54 && o <= 0x56) || o >= 0x7A)) return C;
    if (o <= 0x03) return SM;
    if (o == 0x04) return SM;
    if (o <= 0x14) return V;
    if (o <= 0x39) return o == 0x30 ? RA : C;
    if (o == 0x3C) return N;
    if (o == 0x3D) return SY;
    if (o >= 0x3E && o <= 0x4C) return M;
    if (o == 0x4D) return H;
    if (o == 0x51 || o == 0x52) return A;
    if (o >= 0x55 && o <= 0x57) return M;
    if (o >= 0x58 && o <= 0x5F) return C;
    if (o == 0x60 || o == 0x61) return V;
    if (o == 0x62 || o == 0x63) return M;
    if (o >= 0x66 && o <= 0x6F) return PH;
    return X;
}

/* where the sign of a vowel goes */
static UBYTE vowel_pos(ULONG c)
{
    static const UBYTE right[9] = { P_ASUB, P_APOST, P_APOST, P_APOST, P_APOST, P_APOST, P_BSUB, P_BSUB, P_APOST };
    static const UBYTE top[9]   = { P_ASUB, P_ASUB, P_APOST, P_ASUB, P_AMAIN, P_ASUB, P_BSUB, P_BSUB, P_APOST };
    static const UBYTE below[9] = { P_ASUB, P_ASUB, P_APOST, P_APOST, P_ASUB, P_APOST, P_ASUB, P_ASUB, P_APOST };
    ULONG o = c & 0x7F;
    int s = (int)(c >> 7) - 0x12;
    switch (c) {
    case 0x93F: case 0x94E: case 0x9BF: case 0x9C7: case 0x9C8: case 0xA3F: case 0xABF: case 0xB47:
    case 0xBC6: case 0xBC7: case 0xBC8: case 0xD46: case 0xD47: case 0xD48: return P_PREM;
    case 0x93A: case 0x955: case 0xB3F: case 0xB56: case 0xBC0: case 0xC55: case 0xCBF: case 0xCC6: case 0xCCC:
    case 0xAC5: case 0xAC7: case 0xAC8: case 0xD3B: case 0xD3C: return top[s];
    case 0xC56: case 0xA51: return below[s];
    }
    if (s == DEVA && o >= 0x45 && o <= 0x48) return top[s];
    if (s == GURU && (o == 0x47 || o == 0x48 || o == 0x4B || o == 0x4C)) return top[s];
    if (s == TELU) return o <= 0x40 || (o >= 0x46 && o <= 0x4C) ? top[s] : o <= 0x42 ? P_BSUB : P_ASUB;
    if (o == 0x62 || o == 0x63) return below[s];
    if (s == KNDA) return o < 0x43 || o > 0x56 ? P_BSUB : P_ASUB;
    if (s == MLYM) return o == 0x43 || o == 0x44 ? below[s] : right[s];
    if (s != TAML && o >= 0x41 && o <= 0x44) return below[s];
    if (s == DEVA && (o == 0x56 || o == 0x57)) return below[s];
    return right[s];
}

/* ---- the font's tables ----------------------------------------------- */

enum { F_LIG = 1, F_MULT = 2, F_SUB = 4, F_WORD = 8, F_CHAIN = 16 };    /* what became of a letter */
enum { K_NUKT = 1, K_AKHN = 2, K_RPHF = 4, K_RKRF = 8, K_PREF = 16, K_BLWF = 32, K_ABVF = 64, K_HALF = 128, K_PSTF = 256,
       K_VATU = 512, K_CJCT = 1024, K_INIT = 2048, K_ALL = 4096 };

typedef struct {
    UWORD g, mask;
    UBYTE cat, pos, syl, fl;
    UBYTE join;                         /* ZWJ or ZWNJ, untouched */
    UBYTE lig, comp, back;              /* ligature it is of, which part of it; mark: how far behind its letter is */
    UBYTE code, src;                    /* letter & 0x7F | 0x80 (0: of no block); where its syllable begins in the text */
    WORD  dx, dy, adv;
} G;

#define MAXLOOK 160
typedef struct { UWORD idx, mask; UBYTE manual, bysyl; } Look;

/* what is the same for every word: found once */
enum { T_NUKT, T_AKHN, T_RPHF, T_RKRF, T_PREF, T_BLWF, T_ABVF, T_HALF, T_PSTF, T_VATU, T_CJCT,
       T_LOCL, T_CCMP, T_PRES, T_ABVS, T_BLWS, T_PSTS, T_HALN, T_INIT, T_CALT, T_CLIG, T_RLIG, T_RCLT,
       T_ABVM, T_BLWM, T_DIST, T_KERN, T_MARK, T_MKMK, T_ALL };
static const char names[T_ALL][5] = { "nukt", "akhn", "rphf", "rkrf", "pref", "blwf", "abvf", "half", "pstf", "vatu", "cjct",
    "locl", "ccmp", "pres", "abvs", "blws", "psts", "haln", "init", "calt", "clig", "rlig", "rclt",
    "abvm", "blwm", "dist", "kern", "mark", "mkmk" };
struct InPlan {
    const UBYTE *d;
    ULONG len, gsub, gpos, classes, attach, sets, hmtx, nh;
    ULONG feat[T_ALL];
    int   script;
    BOOL  newspec;
    UWORD virama, circle;
    UBYTE where[128];                   /* of consonants: P_... by the font, 0: not asked yet */
};

typedef struct {
    const UBYTE *d;
    ULONG len, gsub, gpos, classes, attach, sets;
    InPlan *plan;
    G    *b;
    WORD  n, max, depth, nlook;
    UWORD mask;                         /* of the lookup at work */
    UBYTE manual, bysyl, pos, ligs;
    int   script;
    BOOL  newspec;
    ULONG feats[2], nfeat[2];           /* the script's list of features in GSUB, GPOS */
    LONG  hops;                         /* a broken font ends here */
    Look  look[MAXLOOK];
} S;

#ifdef INDIC_TEST
#define BE16(p) (((ULONG)(p)[0] << 8) | (p)[1])
#else
#define BE16(p) (*(const UWORD *)(p))           /* a 68020 reads from any address */
#endif
static inline ULONG r16(S *s, ULONG o) { return o < s->len ? BE16(s->d + o) : 0; }      /* (len: less 1) */
static ULONG r32(S *s, ULONG o) { return (r16(s, o) << 16) | r16(s, o + 2); }
static LONG  s16(S *s, ULONG o) { return (WORD)r16(s, o); }

static ULONG table(S *s, const char *tag)
{
    ULONG i, n = r16(s, 4);
    for (i = 0; i < n && 27 + 16 * i <= s->len; i++)
        if (!memcmp(s->d + 12 + 16 * i, tag, 4)) return r32(s, 20 + 16 * i);
    return 0;
}

static LONG coverage(S *s, ULONG o, ULONG g)
{
    LONG lo = 0, hi = (LONG)r16(s, o + 2) - 1;
    if (r16(s, o) == 1) {
        while (lo <= hi) {
            LONG m = (lo + hi) >> 1;
            ULONG v = r16(s, o + 4 + 2 * m);
            if (v == g) return m;
            if (v < g) lo = m + 1; else hi = m - 1;
        }
    } else
        while (lo <= hi) {
            LONG m = (lo + hi) >> 1;
            ULONG q = o + 4 + 6 * m;
            if (g < r16(s, q)) hi = m - 1;
            else if (g > r16(s, q + 2)) lo = m + 1;
            else return r16(s, q + 4) + g - r16(s, q);
        }
    return -1;
}

static ULONG class_of(S *s, ULONG o, ULONG g)
{
    if (!o) return 0;
    if (r16(s, o) == 1) {
        ULONG a = r16(s, o + 2);
        return g >= a && g < a + r16(s, o + 4) ? r16(s, o + 6 + 2 * (g - a)) : 0;
    } else {
        LONG lo = 0, hi = (LONG)r16(s, o + 2) - 1;
        while (lo <= hi) {
            LONG m = (lo + hi) >> 1;
            ULONG q = o + 4 + 6 * m;
            if (g < r16(s, q)) hi = m - 1;
            else if (g > r16(s, q + 2)) lo = m + 1;
            else return r16(s, q + 4);
        }
    }
    return 0;
}

/* a letter that this lookup does not see */
static BOOL skipped(S *s, ULONG flag, ULONG set, WORD i)
{
    ULONG k;
    if (!(flag & 0xFF1E)) return FALSE;
    k = class_of(s, s->classes, s->b[i].g);
    if ((k == 1 && (flag & 2)) || (k == 2 && (flag & 4))) return TRUE;
    if (k != 3) return FALSE;
    if (flag & 8) return TRUE;
    if (flag & 0x10) return !s->sets || coverage(s, s->sets + r32(s, s->sets + 4 + 4 * set), s->b[i].g) < 0;
    if (flag & 0xFF00) return class_of(s, s->attach, s->b[i].g) != flag >> 8;
    return FALSE;
}

/* does the letter i match: how 0: glyph v, 1: class v of table o, 2: coverage at o */
static BOOL match(S *s, WORD i, int how, ULONG o, ULONG v)
{
    ULONG g = s->b[i].g;
    return how == 0 ? g == v : how == 1 ? class_of(s, o, g) == v : coverage(s, o, g) >= 0;
}

/* the next letter from i in direction dir that matches, -1 if another one is in the way */
static WORD step(S *s, WORD i, WORD dir, ULONG flag, ULONG set, BOOL ctx, int how, ULONG o, ULONG v, WORD home)
{
    for (i += dir; i >= 0 && i < s->n; i += dir) {
        G *b = &s->b[i];
        if (--s->hops < 0) return -1;
        if (skipped(s, flag, set, i)) continue;
        if ((ctx || (b->mask & s->mask)) && !(s->bysyl && b->syl != s->b[home].syl) && match(s, i, how, o, v))
            return i;
        if (b->join && (s->pos || (b->join == ZWJ ? ctx || !s->manual : ctx && !s->manual))) continue;
        return -1;
    }
    return -1;
}

static WORD apply(S *s, ULONG lookup, WORD i);

static void take_out(S *s, WORD i)
{
    memmove(&s->b[i], &s->b[i + 1], (s->n - i - 1) * sizeof(G));
    s->n--;
}

#define MAXSEQ 24

/* the lookups of a context, each at its place in the match; the end of it */
static WORD run_records(S *s, ULONG o, ULONG k, WORD *mp, WORD cnt)
{
    WORD end = mp[cnt - 1] + 1, j, next;
    for (; k--; o += 4) {
        LONG at = r16(s, o), was = s->n, delta;
        if (at >= cnt || mp[at] >= was) continue;
        if (apply(s, r16(s, o + 2), mp[at]) < 0) continue;
        if (!(delta = s->n - was)) continue;
        end += delta;
        if (end < mp[at]) { delta += mp[at] - end; end = mp[at]; }
        next = at + 1;
        if (delta > 0) {
            if (delta + cnt > MAXSEQ) break;
        } else {
            if (delta < next - cnt) delta = next - cnt;
            next -= delta;
        }
        memmove(mp + next + delta, mp + next, (cnt - next) * sizeof(*mp));
        next += delta;
        cnt += delta;
        for (j = at + 1; j < next; j++) mp[j] = mp[j - 1] + 1;
        for (; next < cnt; next++) mp[next] += delta;
    }
    return end;
}

/* one rule: back, input (the first letter is matched already), ahead */
static WORD rule(S *s, WORD i, ULONG flag, ULONG set, int how, ULONG base, ULONG cb, ULONG ci, ULONG ca,
                 ULONG nb, ULONG ob, ULONG ni, ULONG oi, ULONG na, ULONG oa, ULONG nr, ULONG or)
{
    WORD mp[MAXSEQ], k, at = i;
#define VAL(o, k) r16(s, (o) + 2 * (k))
#define TAB(c, o, k) (how == 2 ? base + VAL(o, k) : (c))
    if (!ni || ni > MAXSEQ) return -1;
    mp[0] = i;
    for (k = 1; k < (WORD)ni; k++)
        if ((at = mp[k] = step(s, at, 1, flag, set, FALSE, how, TAB(ci, oi, k - 1), VAL(oi, k - 1), i)) < 0) return -1;
    for (at = i, k = 0; k < (WORD)nb; k++)
        if ((at = step(s, at, -1, flag, set, TRUE, how, TAB(cb, ob, k), VAL(ob, k), i)) < 0) return -1;
    for (at = mp[ni - 1], k = 0; k < (WORD)na; k++)
        if ((at = step(s, at, 1, flag, set, TRUE, how, TAB(ca, oa, k), VAL(oa, k), i)) < 0) return -1;
    return run_records(s, or, nr, mp, ni);
}

/* types 5 and 6 of GSUB, 7 and 8 of GPOS */
static WORD context(S *s, ULONG o, BOOL chain, ULONG flag, ULONG set, WORD i)
{
    ULONG f = r16(s, o), g = s->b[i].g, k, q, t, nb = 0, ni, na = 0, nr, ob = 0, oi, oa = 0, cb = 0, ci = 0, ca = 0;
    WORD r;
    if (f == 3) {
        q = o + 2;
        if (chain) {
            nb = r16(s, q); ob = q + 2; q = ob + 2 * nb;
            ni = r16(s, q); oi = q + 2; q = oi + 2 * ni;
            na = r16(s, q); oa = q + 2; q = oa + 2 * na;
            nr = r16(s, q); q += 2;
        } else { ni = r16(s, q); nr = r16(s, q + 2); oi = q + 4; q = oi + 2 * ni; }
        if (!ni || coverage(s, o + r16(s, oi), g) < 0) return -1;
        return rule(s, i, flag, set, 2, o, 0, 0, 0, nb, ob, ni, oi + 2, na, oa, nr, q);
    }
    if ((f != 1 && f != 2) || coverage(s, o + r16(s, o + 2), g) < 0) return -1;
    if (f == 1) t = o + r16(s, o + 6 + 2 * coverage(s, o + r16(s, o + 2), g));
    else {
        if (chain) { cb = o + r16(s, o + 4); ci = o + r16(s, o + 6); ca = o + r16(s, o + 8); q = o + 10; }
        else { ci = o + r16(s, o + 4); q = o + 6; }
        k = class_of(s, ci, g);
        if (k >= r16(s, q) || !r16(s, q + 2 + 2 * k)) return -1;
        t = o + r16(s, q + 2 + 2 * k);
    }
    for (k = 0; k < r16(s, t); k++) {
        q = t + r16(s, t + 2 + 2 * k);
        if (chain) {
            nb = r16(s, q); ob = q + 2; q = ob + 2 * nb;
            ni = r16(s, q); oi = q + 2; if (!ni) continue; q = oi + 2 * (ni - 1);
            na = r16(s, q); oa = q + 2; q = oa + 2 * na;
            nr = r16(s, q); q += 2;
        } else { ni = r16(s, q); nr = r16(s, q + 2); oi = q + 4; if (!ni) continue; q = oi + 2 * (ni - 1); }
        if ((r = rule(s, i, flag, set, f == 1 ? 0 : 1, o, cb, ci, ca, nb, ob, ni, oi, na, oa, nr, q)) >= 0) return r;
        if (s->hops < 0) return -1;
    }
    return -1;
}

static void put(S *s, WORD i, ULONG g)
{
    s->b[i].g = g;
    s->b[i].join = 0;
    s->b[i].fl |= F_SUB;
}

static WORD ligature(S *s, ULONG o, ULONG flag, ULONG set, WORD i)
{
    LONG c = coverage(s, o + r16(s, o + 2), s->b[i].g);
    ULONG t, k, j;
    if (c < 0) return -1;
    t = o + r16(s, o + 6 + 2 * c);
    for (k = 0; k < r16(s, t); k++) {
        ULONG q = t + r16(s, t + 2 + 2 * k), n = r16(s, q + 2);
        WORD mp[MAXSEQ], at = i, x;
        BOOL marks = class_of(s, s->classes, s->b[i].g) == 3;
        if (!n || n > MAXSEQ) continue;
        mp[0] = i;
        for (j = 1; j < n; j++) {
            if ((at = mp[j] = step(s, at, 1, flag, set, FALSE, 0, 0, r16(s, q + 4 + 2 * (j - 1)), i)) < 0) break;
            if (class_of(s, s->classes, s->b[at].g) != 3) marks = FALSE;
        }
        if (j < n) { if (s->hops < 0) return -1; continue; }
        if (n == 1) { put(s, i, r16(s, q)); return i + 1; }
        put(s, i, r16(s, q));
        s->b[i].fl = (s->b[i].fl | F_LIG) & ~F_MULT;
        if (!marks) {                   /* marks between them stay with their part */
            UBYTE id = ++s->ligs;
            for (j = 1, x = i + 1; x < s->n && s->b[x].syl == s->b[i].syl; x++) {
                while (j < n && mp[j] < x) j++;
                if (j < n && mp[j] == x) continue;
                if (class_of(s, s->classes, s->b[x].g) != 3) { if (j >= n) break; continue; }
                s->b[x].lig = id;
                s->b[x].comp = j;
            }
            s->b[i].lig = id;
            s->b[i].comp = 0;
        }
        at = mp[n - 1] + 1 - (n - 1);
        for (j = n - 1; j; j--) take_out(s, mp[j]);
        return at;
    }
    return -1;
}

static WORD value(S *s, ULONG o, ULONG f, G *g)
{
    if (f & 1) { if (g) g->dx += s16(s, o); o += 2; }
    if (f & 2) { if (g) g->dy += s16(s, o); o += 2; }
    if (f & 4) { if (g) g->adv += s16(s, o); }
    return 0;
}
static ULONG value_len(ULONG f) { ULONG n = 0; for (f &= 0xFF; f; f >>= 1) n += (f & 1) * 2; return n; }

/* mark i goes on the letter at */
static void attach(S *s, WORD i, WORD at, ULONG ma, ULONG ba)
{
    s->b[i].dx = s16(s, ba + 2) - s16(s, ma + 2);
    s->b[i].dy = s16(s, ba + 4) - s16(s, ma + 4);
    s->b[i].back = i - at < 256 ? i - at : 0;
    s->b[i].fl &= ~F_CHAIN;
}

static WORD subtable(S *s, ULONG type, ULONG o, ULONG flag, ULONG set, WORD i)
{
    G *b = &s->b[i];
    LONG c;
    ULONG f = r16(s, o), k, q, n;
    WORD j;
    if (!s->pos) switch (type) {
    case 1:
        if ((c = coverage(s, o + r16(s, o + 2), b->g)) < 0) return -1;
        put(s, i, f == 1 ? (b->g + r16(s, o + 4)) & 0xFFFF : r16(s, o + 6 + 2 * c));
        return i + 1;
    case 2:
        if ((c = coverage(s, o + r16(s, o + 2), b->g)) < 0) return -1;
        q = o + r16(s, o + 6 + 2 * c);
        n = r16(s, q);
        if (!n) { take_out(s, i); return i; }
        if (s->n + n - 1 > (ULONG)s->max) return -1;
        memmove(b + n, b + 1, (s->n - i - 1) * sizeof(G));
        s->n += n - 1;
        for (k = 0; k < n; k++) {
            b[k] = b[0];
            put(s, i + k, r16(s, q + 2 + 2 * k));
            if (n > 1) { b[k].fl |= F_MULT; b[k].comp = k; }
        }
        return i + n;
    case 4: return ligature(s, o, flag, set, i);
    case 5: return context(s, o, FALSE, flag, set, i);
    case 6: return context(s, o, TRUE, flag, set, i);
    } else switch (type) {
    case 1:
        if ((c = coverage(s, o + r16(s, o + 2), b->g)) < 0) return -1;
        value(s, o + (f == 1 ? 6 : 8 + c * value_len(r16(s, o + 4))), r16(s, o + 4), b);
        return i + 1;
    case 2: {
        ULONG f1 = r16(s, o + 4), f2 = r16(s, o + 6), l1 = value_len(f1), l2 = value_len(f2);
        if ((c = coverage(s, o + r16(s, o + 2), b->g)) < 0) return -1;
        for (j = i + 1; j < s->n && (skipped(s, flag, set, j) || s->b[j].join); j++) ;
        if (j >= s->n) return -1;
        if (f == 1) {
            q = o + r16(s, o + 10 + 2 * c);
            n = r16(s, q);
            for (k = 0, q += 2; k < n && r16(s, q) != s->b[j].g; k++) q += 2 + l1 + l2;
            if (k >= n) return -1;
            q += 2;
        } else {
            ULONG c1 = class_of(s, o + r16(s, o + 8), b->g), c2 = class_of(s, o + r16(s, o + 10), s->b[j].g);
            if (c1 >= r16(s, o + 12) || c2 >= r16(s, o + 14)) return -1;
            q = o + 16 + (c1 * r16(s, o + 14) + c2) * (l1 + l2);
        }
        value(s, q, f1, b);
        value(s, q + l1, f2, &s->b[j]);
        return f2 ? j + 1 : j;
    }
    case 3: {                                   /* the end of a letter meets the beginning of the next */
        ULONG in, ex;
        LONG d;
        if ((c = coverage(s, o + r16(s, o + 2), b->g)) < 0 || !(in = r16(s, o + 6 + 4 * c))) return -1;
        for (j = i - 1; j >= 0 && (skipped(s, flag, set, j) || s->b[j].join); j--) ;
        if (j < 0 || (c = coverage(s, o + r16(s, o + 2), s->b[j].g)) < 0 || !(ex = r16(s, o + 8 + 4 * c))) return -1;
        in += o; ex += o;
        s->b[j].adv = s16(s, ex + 2) + s->b[j].dx;
        d = s16(s, in + 2) + b->dx;
        b->adv -= d;
        b->dx -= d;
        b->dy = s16(s, ex + 4) - s16(s, in + 4);
        b->back = i - j;
        b->fl |= F_CHAIN;
        return i + 1;
    }
    case 4: case 5: case 6:
        if ((c = coverage(s, o + r16(s, o + 2), b->g)) < 0) return -1;
        for (j = i - 1; j >= 0; j--) {
            if (s->b[j].join || skipped(s, type == 6 ? flag & 0xFF10 : 8, set, j)) continue;
            if (type != 6 && (s->b[j].fl & F_MULT) && s->b[j].comp && j &&      /* the first of what one letter became */
                coverage(s, o + r16(s, o + 4), s->b[j].g) < 0) continue;
            break;
        }
        if (j < 0) return -1;
        if (type == 6) {
            G *m = &s->b[j];
            if (class_of(s, s->classes, m->g) != 3) return -1;
            if (!(m->lig == b->lig && (!m->lig || m->comp == b->comp)) &&
                !((m->lig && !m->comp) || (b->lig && !b->comp))) return -1;
        }
        {
            ULONG marks = o + r16(s, o + 8), bases = o + r16(s, o + 10), nc = r16(s, o + 6), cl, ma;
            LONG w = coverage(s, o + r16(s, o + 4), s->b[j].g);
            if (w < 0) return -1;
            cl = r16(s, marks + 2 + 4 * c);
            ma = marks + r16(s, marks + 4 + 4 * c);
            if (cl >= nc) return -1;
            if (type == 5) {
                ULONG part;
                q = bases + r16(s, bases + 2 + 2 * w);
                if (!(n = r16(s, q))) return -1;
                part = b->lig && b->lig == s->b[j].lig && b->comp ? b->comp - 1 : n - 1;
                if (part >= n) part = n - 1;
                k = r16(s, q + 2 + 2 * (part * nc + cl));
                if (!k) return -1;
                attach(s, i, j, ma, q + k);
            } else {
                k = r16(s, bases + 2 + 2 * (w * nc + cl));
                if (!k) return -1;
                attach(s, i, j, ma, bases + k);
            }
        }
        return i + 1;
    case 7: return context(s, o, FALSE, flag, set, i);
    case 8: return context(s, o, TRUE, flag, set, i);
    }
    return -1;
}

/* where lookup k begins; its type, with that of an extension already looked up in *sub */
static ULONG lookup_at(S *s, ULONG k)
{
    ULONG t = s->pos ? s->gpos : s->gsub, l = t + r16(s, t + 8);
    return k < r16(s, l) ? l + r16(s, l + 2 + 2 * k) : 0;
}
static ULONG sub_at(S *s, ULONG l, ULONG k, ULONG *type)
{
    ULONG o = l + r16(s, l + 6 + 2 * k);
    *type = r16(s, l);
    if (*type == (s->pos ? 9 : 7)) {
        *type = r16(s, o + 2);
        o += r32(s, o + 4);
    }
    return o;
}

static WORD apply(S *s, ULONG lookup, WORD i)
{
    ULONG l = lookup_at(s, lookup), n, k, flag, set, type, o;
    WORD r = -1;
    if (!l || s->depth > 5 || (s->hops -= 4) < 0) return -1;
    flag = r16(s, l + 2);
    n = r16(s, l + 4);
    set = flag & 0x10 ? r16(s, l + 6 + 2 * n) : 0;
    if (skipped(s, flag, set, i)) return -1;
    s->depth++;
    for (k = 0; k < n && r < 0; k++) {
        o = sub_at(s, l, k, &type);
        r = subtable(s, type, o, flag, set, i);
    }
    s->depth--;
    return r;
}

/* ---- features -------------------------------------------------------- */

/* the features of the script in GSUB or GPOS */
static BOOL find_script(S *s, ULONG t, int which, int k)
{
    ULONG l = t + r16(s, t + 4), i, n = r16(s, l), q = 0;
    if (!t) return FALSE;
    for (i = 0; i < n && !q; i++)
        if (l + 7 + 6 * i <= s->len && !memcmp(s->d + l + 2 + 6 * i, tags[s->script] + which, 4)) q = l + r16(s, l + 6 + 6 * i);
    if (!q || !r16(s, q)) return FALSE;
    q += r16(s, q);
    s->feats[k] = q + 6;
    s->nfeat[k] = r16(s, q + 4);
    return TRUE;
}

/* table of a feature, 0: the font has it not */
static ULONG find_feature(S *s, const char *tag, int k)
{
    ULONG t = k ? s->gpos : s->gsub, l = t + r16(s, t + 6), i;
    for (i = 0; i < s->nfeat[k]; i++) {
        ULONG f = l + 2 + 6 * r16(s, s->feats[k] + 2 * i);
        if (f + 5 <= s->len && !memcmp(s->d + f, tag, 4)) return l + r16(s, f + 4);
    }
    return 0;
}
#define feature(s, t) ((s)->plan->feat[t])

static void add(S *s, int tag, UWORD mask, UBYTE manual, UBYTE bysyl)
{
    ULONG f = feature(s, tag), i, k;
    if (!f) return;
    for (i = 0; i < r16(s, f + 2); i++) {
        UWORD x = r16(s, f + 4 + 2 * i);
        for (k = 0; k < (ULONG)s->nlook && s->look[k].idx < x; k++) ;
        if (k < (ULONG)s->nlook && s->look[k].idx == x) {
            s->look[k].mask |= mask;
            s->look[k].manual &= manual;
            s->look[k].bysyl &= bysyl;
            continue;
        }
        if (s->nlook >= MAXLOOK) return;
        memmove(&s->look[k + 1], &s->look[k], (s->nlook - k) * sizeof(Look));
        s->look[k].idx = x; s->look[k].mask = mask; s->look[k].manual = manual; s->look[k].bysyl = bysyl;
        s->nlook++;
    }
}

/* the lookups that add() gathered, over all letters */
static void go(S *s)
{
    WORD k, i, r;
    for (k = 0; k < s->nlook; k++) {
        s->mask = s->look[k].mask;
        s->manual = s->look[k].manual;
        s->bysyl = s->look[k].bysyl;
        for (i = 0; i < s->n && s->hops > 0; i = r > i ? r : r == i ? i : i + 1)
            r = s->b[i].mask & s->mask ? apply(s, s->look[k].idx, i) : -1;
    }
    s->nlook = 0;
}

/* would the feature make something of exactly these letters? */
static BOOL would(S *s, int tag, const UWORD *g, ULONG n, BOOL alone)
{
    ULONG f = feature(s, tag), i, k, j, m, type;
    if (!f) return FALSE;
    for (i = 0; i < r16(s, f + 2); i++) {
        ULONG l = lookup_at(s, r16(s, f + 4 + 2 * i));
        for (k = 0; l && k < r16(s, l + 4); k++) {
            ULONG o = sub_at(s, l, k, &type), q, t, nb, ni, na, oi, fm = r16(s, o);
            LONG c = type == 5 || type == 6 ? (fm == 3 ? 0 : coverage(s, o + r16(s, o + 2), g[0])) : coverage(s, o + r16(s, o + 2), g[0]);
            if (c < 0) continue;
            if (type <= 3 && n == 1) return TRUE;
            if (type == 4) {
                t = o + r16(s, o + 6 + 2 * c);
                for (j = 0; j < r16(s, t); j++) {
                    q = t + r16(s, t + 2 + 2 * j);
                    if (r16(s, q + 2) != n) continue;
                    for (m = 1; m < n && r16(s, q + 4 + 2 * (m - 1)) == g[m]; m++) ;
                    if (m == n) return TRUE;
                }
            }
            if (type != 5 && type != 6) continue;
            if (fm == 3) {
                q = o + 2; nb = na = 0;
                if (type == 6) { nb = r16(s, q); q += 2 + 2 * nb; ni = r16(s, q); oi = q + 2; na = r16(s, oi + 2 * ni); }
                else { ni = r16(s, q); oi = q + 4; }
                if (ni != n || (alone && (nb || na))) continue;
                for (m = 0; m < n && coverage(s, o + r16(s, oi + 2 * m), g[m]) >= 0; m++) ;
                if (m == n) return TRUE;
            } else {
                ULONG cd = 0;
                if (fm == 1) t = o + r16(s, o + 6 + 2 * c);
                else {
                    ULONG z = type == 6 ? o + 10 : o + 6;
                    cd = o + r16(s, o + (type == 6 ? 6 : 4));
                    j = class_of(s, cd, g[0]);
                    if (j >= r16(s, z) || !r16(s, z + 2 + 2 * j)) continue;
                    t = o + r16(s, z + 2 + 2 * j);
                }
                for (j = 0; j < r16(s, t); j++) {
                    q = t + r16(s, t + 2 + 2 * j); nb = na = 0;
                    if (type == 6) { nb = r16(s, q); q += 2 + 2 * nb; ni = r16(s, q); oi = q + 2; na = r16(s, oi + 2 * (ni - 1)); }
                    else { ni = r16(s, q); oi = q + 4; }
                    if (ni != n || (alone && (nb || na))) continue;
                    for (m = 1; m < n && (cd ? class_of(s, cd, g[m]) : g[m]) == r16(s, oi + 2 * (m - 1)); m++) ;
                    if (m == n) return TRUE;
                }
            }
        }
    }
    return FALSE;
}

/* ---- syllables ------------------------------------------------------- */

#define CAT(i) ((i) < s->n ? s->b[i].cat : 255)

static WORD p_nukta(S *s, WORD i)       /* n = (ZWNJ? RS)? (N N?)? */
{
    if (CAT(i) == N) i++;
    if (CAT(i) == N) i++;
    return i;
}
static WORD p_cn(S *s, WORD i)          /* a consonant and what is on it; the same i: none */
{
    if (CAT(i) != C && CAT(i) != RA) return i;
    i++;
    if (CAT(i) == ZWJ) {
        /* (the joiner may belong to the halant after it: the same either way) */
        i++;
    }
    return p_nukta(s, i);
}
static WORD p_halant(S *s, WORD i)      /* z? H (ZWJ N?)? */
{
    WORD k = i;
    if (is_in(CAT(k) & 31, JOINER) && CAT(k) != 255) k++;
    if (CAT(k) != H) return i;
    k++;
    if (CAT(k) == ZWJ) { k++; if (CAT(k) == N) k++; }
    return k;
}
static WORD p_matras(S *s, WORD i)
{
    WORD k;
    for (;;) {
        k = i;
        while (CAT(k) == ZWJ || CAT(k) == ZWNJ) k++;
        if (CAT(k) == M || CAT(k) == MPST) k++;
        else if (CAT(k) == SM && CAT(k + 1) == MPST) k += 2;
        else break;
        if (CAT(k) == N) k++;
        if (CAT(k) == H) k++;
        else if (CAT(k) == ZWJ && CAT(k + 1) == H && CAT(k + 2) == ZWJ && CAT(k + 3) == RA) k += 4;
        i = k;
    }
    return i;
}
static WORD p_tail(S *s, WORD i)
{
    WORD k = i;
    if (CAT(k) == ZWJ || CAT(k) == ZWNJ) k++;
    if (CAT(k) == SM) {
        k++;
        if (CAT(k) == SM) k++;
        if (CAT(k) == ZWNJ) k++;
        i = k;
    }
    while (CAT(i) == A) i++;
    return i;
}
/* from the first consonant (or what stands for it) to the end */
static WORD p_rest(S *s, WORD i)
{
    WORD h, c, m;
    for (;;) {
        if ((h = p_halant(s, i)) == i || (c = p_cn(s, h)) == h) break;
        i = c;
    }
    if (CAT(i) == CM) i++;
    if ((h = p_halant(s, i)) != i) {
        if (CAT(h) == ZWNJ && CAT(h - 1) == H) h++;
        i = h;
    } else if ((m = p_matras(s, i)) != i) i = m;
    return p_tail(s, i);
}

enum { T_CONS, T_BROKEN, T_OTHER };

static WORD syllable(S *s, WORD i, int *kind)
{
    WORD k = i, e;
    *kind = T_CONS;
    if (CAT(k) == REPHA || CAT(k) == CS) k++;
    if ((e = p_cn(s, k)) != k) {
        e = p_rest(s, e);
        if (k == i && CAT(i) == RA && CAT(i + 1) == H) {        /* Ra on what comes, and that is no consonant */
            WORD t;
            if (CAT(i + 2) == V || CAT(i + 2) == DC) return p_rest(s, p_nukta(s, i + 3));
            if ((t = p_rest(s, p_nukta(s, i + 2))) > e) { *kind = T_BROKEN; return t; }
        }
        return e;
    }
    if (CAT(k) == PH) return p_rest(s, p_nukta(s, k + 1));
    k = i;
    if (CAT(k) == REPHA) k++;
    if (CAT(k) == V) {
        k = p_nukta(s, k + 1);
        if (CAT(k) == ZWJ && p_halant(s, k) == k && p_rest(s, k) == k) return k + 1;
        return p_rest(s, k);
    }
    if (CAT(k) == PH || CAT(k) == DC) return p_rest(s, p_nukta(s, k + 1));
    if (CAT(i) == CS) return p_rest(s, p_nukta(s, i + 1));
    if (CAT(i) == SY) { k = i + 1; if (CAT(k) == N) k++; *kind = T_OTHER; return p_tail(s, k); }
    *kind = T_BROKEN;
    e = p_rest(s, p_nukta(s, k));
    if (e > i && !(e == i + 1 && s->b[i].join)) return e;
    *kind = T_OTHER;
    return i + 1;
}

/* ---- order of the letters -------------------------------------------- */

static void move(S *s, WORD from, WORD to)
{
    G t = s->b[from];
    if (from < to) memmove(&s->b[from], &s->b[from + 1], (to - from) * sizeof(G));
    else memmove(&s->b[to + 1], &s->b[to], (from - to) * sizeof(G));
    s->b[to] = t;
}

static BOOL would2(S *s, int tag, UWORD a, UWORD b, BOOL alone)
{
    UWORD g[2];
    g[0] = a; g[1] = b;
    return would(s, tag, g, 2, alone);
}

static void first_order(S *s, WORD start, WORD end, UWORD virama)
{
    G *b = s->b;
    WORD i, j, base = end, limit = start, last;
    BOOL reph = FALSE, seen = FALSE, alone = s->newspec && s->script != MLYM;

    for (i = start; i < end; i++)               /* consonants that the font puts below or after */
        if (b[i].pos == P_BASE && virama) {
            UWORD g = b[i].g;
            UBYTE *w = b[i].code ? &s->plan->where[b[i].code & 0x7F] : NULL, at;
            if (w && *w && !(b[i].fl & F_SUB)) { b[i].pos = *w; continue; }
            at = would2(s, T_BLWF, virama, g, alone) || would2(s, T_BLWF, g, virama, alone) ||
                 would2(s, T_VATU, virama, g, alone) || would2(s, T_VATU, g, virama, alone) ? P_BELOW :
                 would2(s, T_PSTF, virama, g, alone) || would2(s, T_PSTF, g, virama, alone) ||
                 would2(s, T_PREF, virama, g, alone) || would2(s, T_PREF, g, virama, alone) ? P_POST : P_BASE;
            if (w && !(b[i].fl & F_SUB)) *w = at;
            b[i].pos = at;
        }
    if (s->script == KNDA && start + 3 <= end && b[start].cat == RA && b[start + 1].cat == H && b[start + 2].cat == ZWJ)
        move(s, start + 1, start + 2);

    if (start + 3 <= end && b[start].cat == RA && b[start + 1].cat == H && feature(s, T_RPHF) &&
        (s->script == TELU ? b[start + 2].cat == ZWJ : s->script != MLYM && !b[start + 2].join)) {
        UWORD g[3];
        g[0] = b[start].g; g[1] = b[start + 1].g; g[2] = b[start + 2].g;
        if (would(s, T_RPHF, g, 2, alone) || (s->script == TELU && would(s, T_RPHF, g, 3, alone))) {
            limit += 2;
            while (limit < end && b[limit].join) limit++;
            base = start;
            reph = TRUE;
        }
    } else if (s->script == MLYM && b[start].cat == REPHA) {
        limit++;
        while (limit < end && b[limit].join) limit++;
        base = start;
        reph = TRUE;
    }
    i = end;
    do {
        i--;
        if (is_in(b[i].cat, CONS)) {
            if (b[i].pos != P_BELOW && (b[i].pos != P_POST || seen)) { base = i; break; }
            if (b[i].pos == P_BELOW) seen = TRUE;
            base = i;
        } else if (start < i && b[i].cat == ZWJ && b[i - 1].cat == H)
            break;
    } while (i > limit);
    if (reph && base == start && limit - base <= 2) reph = FALSE;

    for (i = start; i < base; i++) if (b[i].pos > P_PREC) b[i].pos = P_PREC;
    if (base < end) b[base].pos = P_BASE;
    if (reph) b[start].pos = P_REPH;
    {
        UBYTE lp = P_START;                     /* nuktas, halants, joiners go with what is before them */
        for (i = start; i < end; i++)
            if (b[i].join || b[i].cat == N || b[i].cat == CM || b[i].cat == H) {
                b[i].pos = lp;
                if (b[i].cat == H && lp == P_PREM)
                    for (j = i; j > start; j--)
                        if (b[j - 1].pos != P_PREM) { b[i].pos = b[j - 1].pos; break; }
            } else if (b[i].pos != P_SMVD) {
                if (b[i].cat == MPST && i > start && b[i - 1].cat == SM) b[i - 1].pos = b[i].pos;
                lp = b[i].pos;
            }
    }
    last = base;                                /* and before a consonant after the base, with it */
    for (i = base + 1; i < end; i++)
        if (is_in(b[i].cat, CONS)) {
            for (j = last + 1; j < i; j++) if (b[j].pos < P_SMVD) b[j].pos = b[i].pos;
            last = i;
        } else if (is_in(b[i].cat, MATRA)) last = i;

    for (i = start + 1; i < end; i++) {         /* sorted, equals as they are */
        for (j = i; j > start && b[j - 1].pos > b[i].pos; j--) ;
        if (j < i) move(s, i, j);
    }
    {
        WORD l1 = end, l2 = end;                /* several vowels on the left: the last one first */
        for (i = start; i < end; i++)
            if (b[i].pos == P_PREM) { if (l1 == end) l1 = i; l2 = i; }
        if (l1 < l2) {
            for (i = l1, j = l2; i < j; i++, j--) { G t = b[i]; b[i] = b[j]; b[j] = t; }
            for (i = j = l1; j <= l2; j++)
                if (is_in(b[j].cat, MATRA)) {
                    WORD a = i, z = j;
                    for (; a < z; a++, z--) { G t = b[a]; b[a] = b[z]; b[z] = t; }
                    i = j + 1;
                }
        }
    }
    for (base = start; base < end && b[base].pos != P_BASE; base++) ;

    for (i = start; i < end; i++) b[i].mask = K_ALL | K_NUKT | K_AKHN | K_RKRF | K_VATU | K_CJCT;
    for (i = start; i < end && b[i].pos == P_REPH; i++) b[i].mask |= K_RPHF;
    for (i = start; i < base; i++) b[i].mask |= K_HALF | (s->newspec && s->script != TELU && s->script != KNDA ? K_BLWF : 0);
    for (i = base + 1; i < end; i++) b[i].mask |= K_BLWF | K_ABVF | K_PSTF;
    if (feature(s, T_PREF))
        for (i = base + 1; i + 1 < end; i++)
            if (would2(s, T_PREF, b[i].g, b[i + 1].g, alone)) {
                b[i].mask |= K_PREF; b[i + 1].mask |= K_PREF;
                break;
            }
    for (i = start + 1; i < end; i++)
        if (b[i].join == ZWNJ) {
            j = i;
            do { j--; b[j].mask &= ~K_HALF; } while (j > start && !is_in(b[j].cat, CONS));
        }
}

/* a halant, a consonant... that is still itself */
static BOOL is(G *g, ULONG set) { return !(g->fl & F_LIG) && is_in(g->cat, set); }
#define LONE_LIG(g) (((g)->fl & (F_LIG | F_MULT)) == F_LIG)

static void last_order(S *s, WORD start, WORD end, UWORD virama)
{
    G *b = s->b;
    WORD base, i, to;
    BOOL pref = feature(s, T_PREF) != 0;

    for (i = start; i < end; i++)
        if (virama && b[i].g == virama && (b[i].fl & F_LIG) && (b[i].fl & F_MULT)) { b[i].cat = H; b[i].fl &= ~(F_LIG | F_MULT); }

    for (base = start; base < end; base++)
        if (b[base].pos >= P_BASE) {
            if (pref && base + 1 < end)
                for (i = base + 1; i < end; i++)
                    if (b[i].mask & K_PREF) {
                        if (!((b[i].fl & F_SUB) && LONE_LIG(&b[i]))) {
                            base = i;
                            while (base < end && is(&b[base], 1UL << H)) base++;
                            if (base < end) b[base].pos = P_BASE;
                            pref = FALSE;
                        }
                        break;
                    }
            if (base == end) break;
            if (s->script == MLYM)
                for (i = base + 1; i < end; i++) {
                    while (i < end && is(&b[i], JOINER)) i++;
                    if (i == end || !is(&b[i], 1UL << H)) break;
                    i++;
                    while (i < end && is(&b[i], JOINER)) i++;
                    if (i < end && is(&b[i], CONS) && b[i].pos == P_BELOW) { base = i; b[base].pos = P_BASE; }
                }
            if (start < base && b[base].pos > P_BASE) base--;
            break;
        }
    if (base == end && start < base && is(&b[base - 1], 1UL << ZWJ)) base--;
    if (base < end)
        while (start < base && is(&b[base], (1UL << N) | (1UL << H))) base--;

    if (start + 1 < end && start < base) {      /* a vowel on the left: after the last halant that is seen */
        to = base == end ? base - 2 : base - 1;
        if (s->script != MLYM && s->script != TAML) {
            for (;;) {
                while (to > start && !is(&b[to], MATRA | (1UL << H))) to--;
                if (is(&b[to], 1UL << H) && b[to].pos != P_PREM) {
                    if (to + 1 < end && is(&b[to + 1], 1UL << ZWJ) && to > start) { to--; continue; }
                } else to = start;
                break;
            }
        }
        if (start < to && b[to].pos != P_PREM)
            for (i = to; i > start; i--)
                if (b[i - 1].pos == P_PREM) {
                    if (i - 1 < base && base <= to) base--;
                    move(s, i - 1, to);
                    to--;
                }
    }
    if (start + 1 < end && b[start].pos == P_REPH && (b[start].cat == REPHA) != LONE_LIG(&b[start])) {
        UBYTE rp = rephpos[s->script];
        to = -1;
        if (rp != P_APOST) {
            for (i = start + 1; i < base && !is(&b[i], 1UL << H); i++) ;
            if (i < base && is(&b[i], 1UL << H)) to = i + 1 < base && is(&b[i + 1], JOINER) ? i + 1 : i;
            if (to < 0 && rp == P_AMAIN) {
                for (i = base; i + 1 < end && b[i + 1].pos <= P_AMAIN; i++) ;
                if (i < end) to = i;
            }
            if (to < 0 && rp == P_ASUB) {
                for (i = base; i + 1 < end && b[i + 1].pos != P_POST && b[i + 1].pos != P_APOST && b[i + 1].pos != P_SMVD; i++) ;
                if (i < end) to = i;
            }
        }
        if (to < 0) {
            for (i = start + 1; i < base && !is(&b[i], 1UL << H); i++) ;
            if (i < base && is(&b[i], 1UL << H)) to = i + 1 < base && is(&b[i + 1], JOINER) ? i + 1 : i;
        }
        if (to < 0) {
            for (to = end - 1; to > start && b[to].pos == P_SMVD; to--) ;
            if (is(&b[to], 1UL << H)) {
                WORD z = to;
                for (i = base + 1; i < z; i++) if (is_in(b[i].cat, MATRA)) { to--; }
            }
        }
        move(s, start, to);
        if (start < base && base <= to) base--;
    }
    if (pref && base + 1 < end)                 /* a Ra that is written before */
        for (i = base + 1; i < end; i++)
            if (b[i].mask & K_PREF) {
                if (LONE_LIG(&b[i])) {
                    to = base;
                    if (s->script != MLYM && s->script != TAML)
                        while (to > start && !is(&b[to - 1], MATRA | (1UL << H))) to--;
                    if (to > start && is(&b[to - 1], 1UL << H) && to < end && is(&b[to], JOINER)) to++;
                    move(s, i, to);
                }
                break;
            }
    if (b[start].pos == P_PREM && (!start || !(b[start - 1].fl & F_WORD))) b[start].mask |= K_INIT;
}

/* ---- all of it ------------------------------------------------------- */

/* no digit, sign of money or the like */
static BOOL in_word(ULONG c)
{
    ULONG o = c & 0x7F;
    if (c == 0x200C || c == 0x200D) return TRUE;
    if (!in_letter(c) || c == 0x964 || c == 0x965 || c == 0x970 || (o >= 0x66 && o <= 0x6F)) return FALSE;
    return !((c >= 0x9F2 && c <= 0x9FB) || c == 0x9FD || c == 0xA76 || c == 0xAF0 || c == 0xAF1 || (c >= 0xB72 && c <= 0xB77) || c == 0xB70 ||
             (c >= 0xBF0 && c <= 0xBFA) || (c >= 0xC77 && c <= 0xC7F) || c == 0xC84 || (c >= 0xD58 && c <= 0xD5E) || c == 0xD4F ||
             (c >= 0xD70 && c <= 0xD79));
}

BOOL in_letter(ULONG c) { return c >= 0x900 && c < 0xD80; }

static BOOL emit(G *b, WORD *n, WORD max, ULONG c, InGlyphOf of, void *ref, WORD src)
{
    ULONG g = of(ref, c);
    if (*n >= max || (!g && c != 0x200C && c != 0x200D)) return FALSE;
    memset(&b[*n], 0, sizeof(G));
    b[*n].g = g;
    b[*n].src = src;
    b[*n].code = in_letter(c) ? (c & 0x7F) | 0x80 : 0;
    b[*n].cat = category(c);
    b[*n].fl = in_word(c) ? F_WORD : 0;
    b[*n].join = b[*n].cat == ZWJ || b[*n].cat == ZWNJ ? b[*n].cat : 0;
    b[*n].pos = is_in(b[*n].cat, CONS) ? P_BASE : is_in(b[*n].cat, MATRA) ? vowel_pos(c) :
                is_in(b[*n].cat, (1UL << SM) | (1UL << A) | (1UL << SY)) ? P_SMVD : P_END;
    if (b[*n].cat == N && *n && b[*n - 1].cat == H) {   /* the dot of a letter is written before its halant */
        G t = b[*n]; b[*n] = b[*n - 1]; b[*n - 1] = t;
    }
    (*n)++;
    return TRUE;
}

/* of no single script: the full stop, the signs of the Vedas */
BOOL in_common(ULONG c) { return c >= 0x951 && c <= 0x965 && (c <= 0x954 || c >= 0x964); }

LONG in_worksize(WORD max) { return sizeof(S) + max * sizeof(G); }

LONG in_plansize(void) { return sizeof(InPlan); }

BOOL in_open(InPlan *p, const UBYTE *font, ULONG len, ULONG c, InGlyphOf of, void *ref, void *work)
{
    S *s = work;
    ULONG gdef, h;
    WORD i;
    memset(s, 0, sizeof(*s));
    memset(p, 0, sizeof(*p));
    if (!in_letter(c) || len < 100) return FALSE;
    s->d = p->d = font; s->len = p->len = len - 1;
    s->script = p->script = (int)(c >> 7) - 0x12;
    s->gsub = p->gsub = table(s, "GSUB");
    s->gpos = p->gpos = table(s, "GPOS");
    if (!(p->newspec = find_script(s, s->gsub, 0, 0)) && !find_script(s, s->gsub, 4, 0)) return FALSE;
    if (!find_script(s, s->gpos, 0, 1)) find_script(s, s->gpos, 4, 1);
    for (i = 0; i < T_ALL; i++) p->feat[i] = find_feature(s, names[i], i >= T_ABVM);
    if ((gdef = table(s, "GDEF"))) {
        if (r16(s, gdef + 4)) p->classes = gdef + r16(s, gdef + 4);
        if (r16(s, gdef + 10)) p->attach = gdef + r16(s, gdef + 10);
        if (r16(s, gdef + 2) >= 2 && r16(s, gdef + 12)) p->sets = gdef + r16(s, gdef + 12);
    }
    p->hmtx = table(s, "hmtx");
    p->nh = (h = table(s, "hhea")) ? r16(s, h + 34) : 0;
    p->virama = of(ref, 0x94D + 0x80 * p->script);
    p->circle = of(ref, 0x25CC);
    return TRUE;
}

WORD in_shape(InPlan *p, const ULONG *v, WORD k, InGlyphOf of, void *ref, InGlyph *out, WORD max, void *work)
{
    /* vowels of two parts, letters with their dot apart */
    static const UWORD split[][4] = {
        { 0x9CB, 0x9C7, 0x9BE }, { 0x9CC, 0x9C7, 0x9D7 }, { 0xB48, 0xB47, 0xB56 }, { 0xB4B, 0xB47, 0xB3E }, { 0xB4C, 0xB47, 0xB57 },
        { 0xBCA, 0xBC6, 0xBBE }, { 0xBCB, 0xBC7, 0xBBE }, { 0xBCC, 0xBC6, 0xBD7 }, { 0xC48, 0xC46, 0xC56 }, { 0xCC0, 0xCBF, 0xCD5 },
        { 0xCC7, 0xCC6, 0xCD5 }, { 0xCC8, 0xCC6, 0xCD6 }, { 0xCCA, 0xCC6, 0xCC2 }, { 0xCCB, 0xCC6, 0xCC2, 0xCD5 },
        { 0xD4A, 0xD46, 0xD3E }, { 0xD4B, 0xD47, 0xD3E }, { 0xD4C, 0xD46, 0xD57 },
        { 0x958, 0x915, 0x93C }, { 0x959, 0x916, 0x93C }, { 0x95A, 0x917, 0x93C }, { 0x95B, 0x91C, 0x93C }, { 0x95C, 0x921, 0x93C },
        { 0x95D, 0x922, 0x93C }, { 0x95E, 0x92B, 0x93C }, { 0x95F, 0x92F, 0x93C }, { 0x9DC, 0x9A1, 0x9BC }, { 0x9DD, 0x9A2, 0x9BC },
        { 0xA33, 0xA32, 0xA3C }, { 0xA36, 0xA38, 0xA3C }, { 0xA59, 0xA16, 0xA3C }, { 0xA5A, 0xA17, 0xA3C }, { 0xA5B, 0xA1C, 0xA3C },
        { 0xA5E, 0xA2B, 0xA3C }, { 0xB5C, 0xB21, 0xB3C }, { 0xB5D, 0xB22, 0xB3C }, { 0xB94, 0xB92, 0xBD7 } };
    S *s = work;
    WORD i, j, e, w, n = 0, syl = 0;
    UWORD virama = p->virama;
    LONG x = 0;
    int kind;

    memset(s, 0, sizeof(*s));
    s->d = p->d; s->len = p->len; s->plan = p; s->b = (G *)(s + 1); s->max = max;
    s->gsub = p->gsub; s->gpos = p->gpos; s->classes = p->classes; s->attach = p->attach; s->sets = p->sets;
    s->script = p->script; s->newspec = p->newspec;
    s->hops = 60000;
    for (i = 0; i < k; i++) {
        ULONG c = v[i];
        /* letters that are one sign with their dot (YYA of Bengali too) */
        if (i + 1 < k && (v[i + 1] == 0x93C || v[i + 1] == 0x9BC)) {
            ULONG w = c == 0x928 ? 0x929 : c == 0x930 ? 0x931 : c == 0x933 ? 0x934 : c == 0x9AF ? 0x9DF : 0;
            if (w && of(ref, w)) { if (!emit(s->b, &n, max, w, of, ref, i)) return -1; i++; continue; }
        }
        if (c == 0xB92 && i + 1 < k && v[i + 1] == 0xBD7) { c = 0xB94; i++; }
        for (j = 0; j < (WORD)(sizeof(split) / sizeof(split[0])) && split[j][0] != c; j++) ;
        if (j < (WORD)(sizeof(split) / sizeof(split[0])) && of(ref, split[j][1]) && of(ref, split[j][2]) && c != 0xB94) {
            for (e = 1; e < 4 && split[j][e]; e++) if (!emit(s->b, &n, max, split[j][e], of, ref, i)) return -1;
        } else if (!emit(s->b, &n, max, c, of, ref, i)) return -1;
    }
    s->n = n;

    for (i = 0; i < s->n; i = e) {
        e = syllable(s, i, &kind);
        if (kind == T_BROKEN && s->plan->circle && s->n < max) {        /* a sign without a letter: on a dotted circle */
            WORD at = i;
            if (s->b[i].cat == REPHA) at++;
            n = s->n;
            emit(s->b, &n, max, 0x25CC, of, ref, s->b[i].src);
            s->n = n;
            move(s, n - 1, at);
            e++;
        }
        syl = syl % 255 + 1;
        for (j = i, w = 255; j < e; j++) if (s->b[j].src < w) w = s->b[j].src;
        for (j = i; j < e; j++) { s->b[j].src = w; s->b[j].syl = syl; s->b[j].mask = K_ALL; }
    }
    add(s, T_LOCL, K_ALL, 0, 1); add(s, T_CCMP, K_ALL, 0, 1);
    go(s);
#define SYLLABLES(what) for (i = 0; i < s->n; i = e) { \
        for (e = i + 1; e < s->n && s->b[e].syl == s->b[i].syl; e++) ; \
        if (s->b[i].cat != X && !(e == i + 1 && (s->b[i].cat == SY || s->b[i].join))) what(s, i, e, virama); }
    SYLLABLES(first_order)
    for (j = 0; j < 11; j++) {
        add(s, j, 1 << j, 1, 1);
        go(s);
    }
    SYLLABLES(last_order)
    for (j = 0; j < 5; j++) add(s, T_PRES + j, K_ALL, 1, 1);
    add(s, T_INIT, K_INIT, 1, 1);
    add(s, T_CALT, K_ALL, 0, 0); add(s, T_CLIG, K_ALL, 0, 0); add(s, T_RLIG, K_ALL, 0, 0); add(s, T_RCLT, K_ALL, 0, 0);
    go(s);

    for (i = 0; i < s->n; i++) {
        ULONG g = s->b[i].g;
        s->b[i].adv = p->nh ? r16(s, p->hmtx + 4 * (g < p->nh ? g : p->nh - 1)) : 0;
        if (s->b[i].join) s->b[i].adv = 0;
        s->b[i].back = 0;
    }
    if (s->gpos) {
        s->pos = 1;
        for (j = 0; j < 6; j++) add(s, T_ABVM + j, K_ALL, 0, 0);
        go(s);
    }
    if (s->hops <= 0) return -1;
    for (i = 0; i < s->n; i++)                  /* a mark goes where its letter went */
        if (s->b[i].back) {
            WORD at = i - s->b[i].back;
            s->b[i].dy += s->b[at].dy;
            if (s->b[i].fl & F_CHAIN) continue;
            s->b[i].dx += s->b[at].dx;
            for (j = at; j < i; j++) s->b[i].dx -= s->b[j].adv;
        }
    for (i = j = 0; i < s->n; i++) {
        if (s->b[i].join) continue;
        out[j].g = s->b[i].g;
        out[j].first = s->b[i].src;
        out[j].x = x + s->b[i].dx;
        out[j].y = s->b[i].dy;
        x += s->b[i].adv;
        out[j++].end = x;
    }
    return j;
}
