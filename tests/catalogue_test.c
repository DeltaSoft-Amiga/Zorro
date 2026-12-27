/* catalogue_test.c - the reader of the catalogue on Linux (tests/run.sh): a right one, broken ones, and noise */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/update/catalogue.h"
#define SHA "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
#define T(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); bad = 1; } } while (0)
static int bad;
static int parse(const char *t, long n, Catalogue *c, char **mem)
{
    *mem = malloc(n + 1); memcpy(*mem, t, n); (*mem)[n] = 0;
    return cat_parse(*mem, n, c);
}
int main(void)
{
    static const char good[] = "ZorroCatalogue 1\nserial 7\ndate 2026-12-28\nprogram 1.76 100 " SHA " https://github.com/a/Zorro-1.76-small.lha\n"
        "note First line\nnote\nnote Third\nstrange thing\npart fonts 1 200 " SHA " https://github.com/a/f.lha\nname The fonts\nabout All of them\ninto fonts\n"
        "file a.ttf 10 b.ttf\nfile c.ttf 20\npart new 2 3 " SHA " https://github.com/a/n.lha\ninto somewhere\npart t 0.1.2 3 " SHA " https://github.com/a/t.lha\ninto tachyon\nneeds mui fpu\nend\n";
    static const char *wrong[] = { "", "x", "ZorroCatalogue 2\nserial 1\nend\n", "ZorroCatalogue 1\nserial 1\nend\n",
        "ZorroCatalogue 1\nserial 1\nprogram 1.76 100 " SHA " http://x/y\nend\n", "ZorroCatalogue 1\nserial 1\nprogram 1.76 100 abc https://x/y\nend\n",
        "ZorroCatalogue 1\nserial 1\nprogram 1.76 100 " SHA " https://x/y\n", "ZorroCatalogue 1\nserial 1\nprogram 1.76 100 " SHA " https://x/y\npart ../x 1 1 " SHA " https://x/y\nend\n",
        "ZorroCatalogue 1\nserial 1\nprogram 1.76 100 " SHA " https://x/y\npart x 1 1 " SHA " https://x/y\ninto fonts\nfile ../../C/Dir 5\nend\n",
        "ZorroCatalogue 1\nserial 1\nprogram 1.76 100 " SHA " https://x/y\npart x 1 1 " SHA " https://x/y\ninto fonts\nfile a:b 5\nend\n" };
    Catalogue c; char *m, buf[4000]; unsigned char sig[64]; int i, j; long n = sizeof(good) - 1;
    T(parse(good, n, &c, &m)); T(c.serial == 7); T(!strcmp(c.program.version, "1.76") && c.program.size == 100);
    T(!strcmp(c.notes, "First line\n\nThird")); T(c.nparts == 3 && c.nfiles == 2); T(!strcmp(c.part[0].name, "The fonts") && c.part[0].nfiles == 2 && !c.part[0].needs);
    T(!strcmp(c.files[0].old, "b.ttf") && !c.files[1].old && c.files[1].size == 20); T(c.part[1].needs & NEEDS_LATER); T(c.part[2].needs == (NEEDS_MUI | NEEDS_FPU)); free(m);
    for (i = 0; i < (int)(sizeof(wrong) / sizeof(*wrong)); i++) { if (parse(wrong[i], strlen(wrong[i]), &c, &m)) { printf("FAIL: wrong %d was taken\n", i); bad = 1; } free(m); }
    T(version_cmp("0.14.2", "0.14.10") < 0); T(version_cmp("0.14.3.2", "0.14.3") > 0); T(version_cmp("1.0", "1") == 0); T(version_num("1.51") < version_num("1.6"));
    strcpy(buf, good); strcat(buf, "signature "); for (i = 0; i < 64; i++) strcat(buf, "0f"); strcat(buf, "\n");
    T(cat_signature(buf, strlen(buf), sig) == n && sig[5] == 15); T(cat_signature(buf, strlen(buf) - 1, sig) < 0); T(cat_signature(good, n, sig) < 0); T(cat_signature("a", 1, sig) < 0);
    srand(1);
    for (i = 0; i < 300000; i++) {          /* noise: only not to crash (-fsanitize) */
        memcpy(buf, good, n);
        for (j = rand() % 6; j >= 0; j--) { int a = rand() % n, k = rand() % 4; if (k == 0) buf[a] = rand(); else if (k == 1) buf[a] = '\n'; else if (k == 2) buf[a] = ' '; else memmove(buf + a, buf + rand() % n, (n - a) / 9); }
        j = rand() % 5 ? n : rand() % n; parse(buf, j, &c, &m); cat_signature(buf, j, sig); free(m);
    }
    puts(bad ? "catalogue: FAILED" : "catalogue: ok"); return bad;
}
