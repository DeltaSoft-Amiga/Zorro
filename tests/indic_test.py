#!/usr/bin/env python3
"""indic_test.py FONTS WORDS|random [N] - src/indic.c against HarfBuzz, word by word

FONTS: drawer with the Noto fonts; WORDS: a UTF-8 text in any of the scripts."""
import ctypes as C, glob, os, random, re, subprocess, sys, tempfile
here = os.path.dirname(os.path.abspath(__file__))
FONTS = {0x900: "Devanagari", 0x980: "Bengali", 0xA00: "Gurmukhi", 0xA80: "Gujarati", 0xB00: "Oriya", 0xB80: "Tamil",
         0xC00: "Telugu", 0xC80: "Kannada", 0xD00: "Malayalam"}
so = tempfile.mkdtemp() + "/i.so"
glue = '''#include "%s/../src/indic.c"
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include <math.h>
#include "%s/../third_party/stb/stb_truetype.h"
static ULONG of(void *r, ULONG c) { return stbtt_FindGlyphIndex(r, c); }
int run(const UBYTE *f, int len, const ULONG *v, int k, InGlyph *o, int max) {
  static stbtt_fontinfo fi; static const UBYTE *was; static char w[1000000], pl[4000];
  if (was != f) { %s stbtt_InitFont(&fi, f, 0); was = f;
    ULONG c = 0; for (int j = 0; j < k; j++) if (in_letter(v[j]) && (!in_common(v[j]) || !c)) c = v[j];
    if (in_plansize() > sizeof pl || !in_open((InPlan *)pl, f, len, c, of, &fi, w)) { was = 0; return -3; } }
  for (int j = 0; j < k; j++) if (v[j] != 0x200c && v[j] != 0x200d && !of(&fi, v[j])) return -2;  /* (Zorro looks for another font) */
  return in_shape((InPlan *)pl, v, k, of, &fi, o, max, w); }
''' % (here, here, "stbtt_ini = (void*)f; stbtt_largo = len; stbtt_hondo = 0;")
subprocess.run(["gcc", "-g", "-O1", "-w", "-DINDIC_TEST", "-fPIC", "-shared", "-x", "c", "-", "-o", so, "-lm"] +
               (["-fsanitize=address,undefined"] if os.environ.get("ASAN") else []), input=glue.encode(), check=True)
L = C.CDLL(so)
class Gl(C.Structure): _fields_ = [("g", C.c_ushort), ("y", C.c_short), ("x", C.c_int), ("end", C.c_int), ("first", C.c_short)]
hb = C.CDLL("libharfbuzz.so.0")
for n in "hb_blob_create_from_file hb_face_create hb_font_create hb_buffer_create hb_buffer_get_glyph_infos hb_buffer_get_glyph_positions".split():
    getattr(hb, n).restype = C.c_void_p
class I(C.Structure): _fields_ = [("g", C.c_uint), ("m", C.c_uint), ("c", C.c_uint), ("a", C.c_uint), ("b", C.c_uint)]
class P(C.Structure): _fields_ = [(k, C.c_int) for k in ("ax", "ay", "x", "y", "v")]
def font(b, cache={}):
    if b not in cache:
        f = [x for x in glob.glob(sys.argv[1] + "/*.ttf") if FONTS[b] in x][0]
        d = open(f, "rb").read()
        cache[b] = (d, C.c_void_p(hb.hb_font_create(C.c_void_p(hb.hb_face_create(C.c_void_p(hb.hb_blob_create_from_file(f.encode())), 0)))))
    return cache[b]
def theirs(b, w):
    f = font(b)[1]; u = C.c_void_p(hb.hb_buffer_create()); t = (C.c_uint * len(w))(*map(ord, w))
    hb.hb_buffer_add_utf32(u, t, len(w), 0, len(w)); hb.hb_buffer_guess_segment_properties(u); hb.hb_shape(f, u, None, 0)
    n = C.c_uint(); inf = C.cast(C.c_void_p(hb.hb_buffer_get_glyph_infos(u, C.byref(n))), C.POINTER(I)); pos = C.cast(C.c_void_p(hb.hb_buffer_get_glyph_positions(u, None)), C.POINTER(P))
    x, r = 0, []
    for i in range(n.value):
        r.append((inf[i].g, x + pos[i].x, pos[i].y, x + pos[i].ax)); x += pos[i].ax
    hb.hb_buffer_destroy(u); return r
def ours(b, w):
    d = font(b)[0]; o = (Gl * 256)(); n = L.run(d, len(d), (C.c_uint * len(w))(*map(ord, w)), len(w), o, 256)
    return [(g.g, g.x, g.y, g.end) for g in o[:n]] if n >= 0 else n
def words():
    n = int(sys.argv[3]) if len(sys.argv) > 3 else 20000
    if sys.argv[2] == "random":
        import unicodedata
        random.seed(1)
        for b in FONTS:
            al = [chr(c) for c in range(b, b + 128) if unicodedata.category(chr(c)) != "Cn"]; v = chr(b + 0x4D); ra = chr(b + 0x30)
            for _ in range(n): yield b, "".join(random.choices(al + [v] * 25 + [ra] * 8 + ["\u200d"] * 2 + ["\u200c"] * 2, k=random.randint(1, 7)))
        return
    seen = set()
    for w in re.findall("[\u0900-\u0d7f\u200c\u200d]+", open(sys.argv[2], encoding="utf-8").read()):
        w = w.strip("\u200c\u200d"); bs = {ord(c) & ~127 for c in w if c not in "\u200c\u200d\u0964\u0965"}
        if len(bs) == 1 and w not in seen and len(w) < 60: seen.add(w); yield bs.pop(), w
tot, bad = {}, {}
for b, w in words():
    a, z = theirs(b, w), ours(b, w)
    if z == -2: continue
    tot[b] = tot.get(b, 0) + 1
    if "\u200c" in w or "\u200d" in w:          # HarfBuzz leaves an empty sign for a joiner
        sp = theirs(b, " ")[0][0]; a = [g for g in a if g[0] != sp]
    if a != z and not (z != -1 and len(a) + 1 == len(z) and ord(w[0]) in range(0x951, 0x955)):  # (no script of its own: HarfBuzz takes it for Latin)
        bad.setdefault(b, []).append((w, a, z, [g[0] for g in a] != [g[0] for g in (z if z != -1 else [])]))
for b in sorted(tot):
    l = bad.get(b, []); print("%-11s %6d words, %d differ (%d in the signs)" % (FONTS[b], tot[b], len(l), sum(x[3] for x in l)))
    for w, a, z, s in sorted(l, key=lambda x: (not x[3], len(x[0])))[:int(os.environ.get("SHOW", 3))]: print("   ", w, " ".join("%04X" % ord(c) for c in w), "\n       HB  ", a, "\n       ours", z)
sys.exit(bool(bad))
