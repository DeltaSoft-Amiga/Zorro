/* catalogue_test.c - the reader of the catalogue on Linux (tests/run.sh): a right one, broken ones, and noise */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/update/catalogue.h"
#include "../src/update/ghlatest.h"
#define SHA "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
#define T(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); bad = 1; } } while (0)
static int bad;
static int parse(const char *t, long n, Catalogue *c, char **mem)
{
    *mem = malloc(n + 1); memcpy(*mem, t, n); (*mem)[n] = 0;
    return cat_parse(*mem, n, c);
}
static char *load(const char *f, long *n)
{
    FILE *h = fopen(f, "rb"); char *b = calloc(1, 200000); *n = h ? (long)fread(b, 1, 199999, h) : 0; if (h) fclose(h); b = realloc(b, *n + 1); b[*n] = 0; return b;
}
/* b with one text changed */
static int with(const char *b, const char *from, const char *to, const char *repo, const char *pat, GhLatest *g)
{
    const char *at = strstr(b, from); char *m = malloc(strlen(b) + strlen(to) + 1); int r;
    if (!at) { printf("FAIL: no %s\n", from); bad = 1; free(m); return -1; }
    sprintf(m, "%.*s%s%s", (int)(at - b), b, to, at + strlen(from)); r = gh_latest(m, repo, pat, g); free(m); return r;
}
static void latest(void)
{
    static const char *const IG = "MrZammler/iGame", *const AP = "ChuckyGang/AmiPart", *const P = "iGame-v*.lha";
    long n, k; int i, j; GhLatest g, h; char *a = load("data/latest-igame.json", &n), *b = load("data/latest-amipart.json", &k), *m;
    T(n > 4000 && k > 10000);
    T(gh_latest(a, IG, P, &g)); T(!strcmp(g.version, "3.0.0") && g.size == 525650 && !strncmp(g.sha256, "e0a3cdcc1d6e84da", 16) && !strcmp(g.url, "https://github.com/MrZammler/iGame/releases/download/v3.0.0/iGame-v3.0.0-20261217.lha"));
    T(gh_latest(b, AP, "AmiPart-*.lha", &g)); T(!strcmp(g.version, "1.0") && g.size == 996550 && !strncmp(g.sha256, "1e01b36ffe8591a7", 16));
    T(!gh_latest(b, AP, "AmiPart*", &g)); T(!gh_latest(b, AP, "*.zip", &g)); T(!gh_latest(a, AP, P, &g)); T(!gh_latest("", IG, P, &g)); T(!gh_latest("{}", IG, P, &g)); T(!gh_latest("<html>", IG, P, &g));
    T(!with(a, "\"prerelease\":false", "\"prerelease\":true", IG, P, &g)); T(!with(a, "\"draft\":false", "\"draft\":true", IG, P, &g)); T(!with(a, "sha256:", "md5:", IG, P, &g));
    T(!with(a, "\"tag_name\":\"v3", "\"tag_name\":\"v3beta", IG, P, &g)); T(!with(a, "\"browser_download_url\":\"https://github.com/MrZ", "\"browser_download_url\":\"https://github.com/Xr", IG, P, &g));
    T(!with(a, "\"browser_download_url\":\"https://github.com", "\"browser_download_url\":\"https://evil.com", IG, P, &g)); T(!with(a, "\"size\":525650", "\"size\":0", IG, P, &g));
    T(with(a, "\"tag_name\":\"v3.0.0\"", "\"tag_name\" : \"3.10\"", IG, P, &g) == 1 && !strcmp(g.version, "3.10"));
    /* the text of a release is written by people: what it says of itself counts for nothing */
    T(with(a, "\"prerelease\":false", "\"prerelease\":false,\"x\":\"\\\"tag_name\\\":\\\"v9\\\"}]\",\"y\":{\"tag_name\":\"v9\",\"assets\":[{}]}", IG, P, &g) == 1 && !strcmp(g.version, "3.0.0"));
    T(gh_match("a*c", "abc") && gh_match("a*c", "ac") && !gh_match("a*c", "acd") && gh_match("*", "") && !gh_match("a", "") && gh_match("a*b*c", "aXbXbXc") && !gh_match("iGame-v*.lha", "iGame-v3.lha.exe"));
    srand(2);
    for (i = 0; i < 60000; i++) {
        long z = i & 1 ? n : k; m = malloc(z + 1); memcpy(m, i & 1 ? a : b, z + 1);
        for (j = rand() % 5; j >= 0; j--) { int at = rand() % z, q = rand() % 4; if (q == 0) m[at] = rand(); else if (q == 1) m[at] = "{}[],:\"\\0a"[rand() % 10]; else if (q == 2) m[at] = 0; else { int from = rand() % z; memmove(m + at, m + from, (z - (at > from ? at : from)) / 7); } }
        m[z] = 0;
        if (gh_latest(m, i & 1 ? IG : AP, i & 1 ? P : "AmiPart-*.lha", &h) && (strncmp(h.url, "https://github.com/", 19) || strlen(h.sha256) != 64 || !h.size)) { puts("FAIL: noise was taken"); bad = 1; }
        free(m);
    }
    free(a); free(b);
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
    {   /* programs of others */
        static const char pr[] = "ZorroCatalogue 1\nserial 1\nprogram 1.76 100 " SHA " https://x/y\npart g 3.0 1 " SHA " https://x/y\ninto program iGame\ngithub MrZammler/iGame iGame-v*.lha\nkeep genres a.b\nwith te nl\nneeds mui\npart te 15.56 1 " SHA " https://x/y\ninto mui TextEditor.mcc\nend\n";
        static const char *not[] = { "into mui a/b.mcc\n", "into mui\n", "into program ../x\n", "into program\n", "into program iGame\ngithub noslash x*\n", "into program iGame\ngithub a/b/c x*\n", "into program iGame\ngithub a/..  x*\n", "into program iGame\ngithub a/b\n" };
        T(parse(pr, sizeof(pr) - 1, &c, &m)); T(c.part[0].into == INTO_PROGRAM && !strcmp(c.part[0].prog, "iGame") && !strcmp(c.part[0].repo, "MrZammler/iGame") && !strcmp(c.part[0].pattern, "iGame-v*.lha") && !strcmp(c.part[0].keep, "genres a.b") && c.part[0].needs == NEEDS_MUI && !strcmp(c.part[0].with, "te nl")); T(c.nparts == 2 && c.part[1].into == INTO_MUI && !strcmp(c.part[1].prog, "TextEditor.mcc") && !c.part[1].with && !c.part[1].needs); free(m);
        for (i = 0; i < (int)(sizeof(not) / sizeof(*not)); i++) { sprintf(buf, "ZorroCatalogue 1\nserial 1\nprogram 1.76 100 " SHA " https://x/y\npart g 3.0 1 " SHA " https://x/y\n%send\n", not[i]); if (parse(buf, strlen(buf), &c, &m)) { printf("FAIL: program %d was taken\n", i); bad = 1; } free(m); }
    }
    latest();
    srand(1);
    for (i = 0; i < 300000; i++) {          /* noise: only not to crash (-fsanitize) */
        memcpy(buf, good, n);
        for (j = rand() % 6; j >= 0; j--) { int a = rand() % n, k = rand() % 4; if (k == 0) buf[a] = rand(); else if (k == 1) buf[a] = '\n'; else if (k == 2) buf[a] = ' '; else memmove(buf + a, buf + rand() % n, (n - a) / 9); }
        j = rand() % 5 ? n : rand() % n; parse(buf, j, &c, &m); cat_signature(buf, j, sig); free(m);
    }
    puts(bad ? "catalogue: FAILED" : "catalogue: ok"); return bad;
}
