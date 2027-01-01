/* catalogue.c - see catalogue.h */
#include <stdlib.h>
#include <string.h>
#include "catalogue.h"

long version_num(const char *v)
{
    long n = 0;
    int d = 0;
    while (*v >= '0' && *v <= '9' && n < 1000)
        n = n * 10 + *v++ - '0';
    if (*v == '.')
        v++;
    for (; d < 4; d++) {
        n *= 10;
        if (*v >= '0' && *v <= '9')
            n += *v++ - '0';
    }
    return n;
}

int version_cmp(const char *a, const char *b)
{
    int i;
    for (i = 0; i < 6; i++) {
        long x = 0, y = 0;
        while (*a >= '0' && *a <= '9') { if (x < 1000000) x = x * 10 + *a - '0'; a++; }
        while (*b >= '0' && *b <= '9') { if (y < 1000000) y = y * 10 + *b - '0'; b++; }
        if (x != y)
            return x < y ? -1 : 1;
        if (*a == '.') a++;
        if (*b == '.') b++;
    }
    return 0;
}

static int hex(int c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

long cat_signature(const char *text, long len, unsigned char sig[64])
{
    static const char word[] = "\nsignature ";
    const long wl = sizeof(word) - 1;
    long at = len - 129 - wl;           /* "\nsignature ", 128 digits, "\n" */
    int i;
    if (at < 0 || text[len - 1] != '\n' || memcmp(text + at, word, wl))
        return -1;
    for (i = 0; i < 64; i++) {
        int h = hex(text[at + wl + i * 2]), l = hex(text[at + wl + i * 2 + 1]);
        if (h < 0 || l < 0)
            return -1;
        sig[i] = h << 4 | l;
    }
    return at + 1;
}

/* the next word of the line; "" at its end */
static char *word(char **p)
{
    char *s = *p, *r;
    while (*s == ' ')
        s++;
    r = s;
    while (*s && *s != ' ')
        s++;
    if (*s)
        *s++ = 0;
    *p = s;
    return r;
}

/* a name for a file, without a way out of its drawer */
static int plain_name(const char *s)
{
    if (!*s || *s == '.' || strlen(s) > 100)
        return 0;
    for (; *s; s++)
        if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '.' || *s == '-' || *s == '_'))
            return 0;
    return 1;
}

/* "<version> <bytes> <sha256> <url>" */
static int fetch(char *p, CatFetch *f)
{
    const char *v;
    int i;
    f->version = v = word(&p);
    f->size = strtoul(word(&p), NULL, 10);
    f->sha256 = word(&p);
    f->url = word(&p);
    if (*v < '0' || *v > '9' || strlen(v) > 15 || !f->size || strlen(f->sha256) != 64 ||
        strncmp(f->url, "https://", 8) || strlen(f->url) > 250)
        return 0;
    for (; *v; v++)
        if ((*v < '0' || *v > '9') && *v != '.')
            return 0;
    for (i = 0; i < 64; i++)
        if (hex(f->sha256[i]) < 0)
            return 0;
    return 1;
}

int cat_parse(char *text, long len, Catalogue *c)
{
    char *p = text, *end = text + len, *nout = NULL;
    CatPart *cur = NULL;
    int first = 1, done = 0;
    memset(c, 0, sizeof(*c));
    c->date = "";
    if (len < 1 || memchr(text, 0, len) || text[len - 1] != '\n')
        return 0;
    while (p < end && !done) {
        char *line = p, *nl = memchr(p, '\n', end - p), *k;
        *nl = 0;
        p = nl + 1;
        k = word(&line);
        if (first) {
            if (strcmp(k, "ZorroCatalogue") || strcmp(word(&line), "1"))
                return 0;
            first = 0;
        } else if (!strcmp(k, "serial"))
            c->serial = strtoul(line, NULL, 10);
        else if (!strcmp(k, "date"))
            c->date = line;
        else if (!strcmp(k, "program")) {
            if (!fetch(line, &c->program))
                return 0;
        } else if (!strcmp(k, "note")) {
            /* one text of all of them, over the lines that are read already */
            size_t n = strlen(line);
            if (!nout)
                c->notes = nout = k;
            memmove(nout, line, n);
            nout += n;
            *nout++ = '\n';
        } else if (!strcmp(k, "part")) {
            const char *id = word(&line);
            cur = NULL;
            if (!plain_name(id) || strlen(id) > 20)
                return 0;
            if (c->nparts == CAT_PARTS)
                continue;
            cur = &c->part[c->nparts];
            if (!fetch(line, &cur->get))
                return 0;
            cur->id = cur->name = id;
            cur->about = "";
            cur->file = c->nfiles;
            c->nparts++;
        } else if (!strcmp(k, "end"))
            done = 1;
        else if (!cur)
            continue;
        else if (!strcmp(k, "name"))
            cur->name = line;
        else if (!strcmp(k, "about"))
            cur->about = line;
        else if (!strcmp(k, "into")) {
            k = word(&line);
            cur->into = !strcmp(k, "tachyon") ? INTO_TACHYON : !strcmp(k, "fonts") ? INTO_FONTS :
                        !strcmp(k, "program") ? INTO_PROGRAM : !strcmp(k, "mui") ? INTO_MUI : INTO_NONE;
            if (cur->into == INTO_PROGRAM || cur->into == INTO_MUI) {
                cur->prog = word(&line);
                if (!plain_name(cur->prog) || strlen(cur->prog) > 20)
                    return 0;
            }
        } else if (!strcmp(k, "github")) {
            char *s;
            cur->repo = s = word(&line);
            cur->pattern = word(&line);
            /* owner/name */
            if (!(s = strchr(s, '/')) || strlen(cur->repo) > 80 || !*cur->pattern || strlen(cur->pattern) > 60)
                return 0;
            *s = 0;
            if (!plain_name(cur->repo) || !plain_name(s + 1))
                return 0;
            *s = '/';
        } else if (!strcmp(k, "keep")) {
            cur->keep = line;
        } else if (!strcmp(k, "with")) {
            cur->with = line;
        } else if (!strcmp(k, "needs"))
            while (*(k = word(&line)))
                cur->needs |= !strcmp(k, "mui") ? NEEDS_MUI : !strcmp(k, "fpu") ? NEEDS_FPU : NEEDS_LATER;
        else if (!strcmp(k, "space"))
            cur->space = strtoul(line, NULL, 10);
        else if (!strcmp(k, "file")) {
            CatFile *f = &c->files[c->nfiles];
            if (c->nfiles == CAT_FILES)
                return 0;
            f->name = word(&line);
            f->size = strtoul(word(&line), NULL, 10);
            f->old = word(&line);
            if (!plain_name(f->name) || strlen(f->name) > 30 || (*f->old && !plain_name(f->old)))
                return 0;
            if (!*f->old)
                f->old = NULL;
            c->nfiles++;
            cur->nfiles++;
        }
    }
    if (nout)
        nout[-1] = 0;                   /* the last line's end */
    for (cur = c->part; cur < c->part + c->nparts; cur++)
        if (cur->into == INTO_NONE || (cur->into == INTO_FONTS && !cur->nfiles) || (cur->repo && cur->into != INTO_PROGRAM))
            cur->needs |= NEEDS_LATER;
    return done && c->serial && c->program.size;
}
