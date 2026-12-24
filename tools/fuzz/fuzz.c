/* fuzz.c - broken files for the parsers, with -DLHA, -DIMAGE or -DSTREAM (see fuzz.sh) */
#include <exec/types.h>
#include <stdlib.h>
#include <stdio.h>
const unsigned char *shim_d; long shim_n, shim_at;
#if defined(LHA)
#include "../../src/update/unlha.c"
static long rd(void *h, long p, void *b, long n) { if (p < 0 || p >= shim_n || n < 0) return 0; if (n > shim_n - p) n = shim_n - p; memcpy(b, shim_d + p, n); return n; }
static long out; static int wr(void *h, const unsigned char *b, long n) { static volatile unsigned x; long i; for (i = 0; i < n; i++) x += b[i]; return (out += n) < 1 << 20; }
int LLVMFuzzerTestOneInput(const unsigned char *d, size_t n) {
    static LhaEntry e; long pos = 0; int k; shim_d = d; shim_n = n;
    for (k = 0; k < 20 && lha_entry(rd, 0, pos, &e) == 1; k++) {
        if (strlen(e.name) > 255) abort();
        out = 0; lha_unpack(rd, 0, &e, wr, 0); if (e.next <= pos) break; pos = e.next; }
    return 0; }
#elif defined(IMAGE)
#include "../../src/ztheme/image.c"
int LLVMFuzzerTestOneInput(const unsigned char *d, size_t n) {
    int w = 0, h = 0, sz; UBYTE *p, *q; static UBYTE data[64 * 64], pal[1024]; UBYTE matte[4] = { 149, 149, 149, 255 }; unsigned char *z;
    if (n < 2) return 0;
    sz = (d[0] & 1) ? 48 : 16; d++; n--;
    if (!(z = malloc(n + 1))) return 0;
    memcpy(z, d, n); z[n] = 0;                  /* as stream.c keeps it */
    if (n > 8 && z[0] == 0x89) { p = png_decode(z, n, &w, &h); if (p) p = fit(p, w, h, sz); } else p = svg_render(z, n, sz);
    if (p) { is_grey(p, sz * sz); to_indexed(p, sz, sz, matte, data, pal); q = shrink(p, sz, sz, 12, 12); free(q); free(p); }
    free(z); return 0; }
#else
#include "../../src/ztheme/stream.c"
char zt_passname[64]; static int polls;
BOOL zt_wanted(const char *p) { return strlen(p) % 3 != 0; }
BOOL zt_poll(void) { return ++polls < 20000; }
void zt_progress(ULONG a, ULONG b) { } void zt_status(const char *t) { }
int LLVMFuzzerTestOneInput(const unsigned char *d, size_t n) {
    char err[200]; Ent *e; int k = 0; shim_d = d; shim_n = n; shim_at = 0; polls = 0;
    if (src_open("x", err, sizeof(err))) {
        if (src_scan(err, sizeof(err))) { for (e = ent_first(); e; e = e->all) if (k++ % 2) ent_want(e->path); src_fetch(err, sizeof(err));
            for (e = ent_first(); e; e = e->all) { ULONG l; const UBYTE *b = ent_data(e->path, &l); if (b && l) { volatile UBYTE x = b[0] + b[l - 1]; (void)x; } } }
    }
    src_close(); ent_free_all(); return 0; }
#endif
