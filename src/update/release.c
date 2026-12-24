/* release.c - see release.h */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "release.h"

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

typedef struct {
    Release *r;
    char tag[32];
    char aname[64], aurl[256], adigest[80];     /* the asset being read */
    unsigned long asize;
    int best;
} Ctx;

static char *ws(char *p)
{
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
        p++;
    return p;
}

static int hex4(const char *p)
{
    int i, v = 0;
    for (i = 0; i < 4; i++) {
        int c = p[i];
        c = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 :
            c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (c < 0)
            return -1;
        v = v << 4 | c;
    }
    return v;
}

/* a character as the Amiga has it (Latin 1) */
static char latin(long c)
{
    if (c == 0x2013 || c == 0x2014) return '-';
    if (c == 0x2018 || c == 0x2019) return '\'';
    if (c == 0x201c || c == 0x201d) return '"';
    if (c == 0x2022) return '*';
    return c < 256 ? (char)c : '?';
}

/* p is at the opening quote; the text is unpacked where it stands */
static char *str(char *p, char **out)
{
    char *o = ++p;
    *out = o;
    while (*p && *p != '"') {
        unsigned char c = *p++;
        if (c == '\\') {
            int v;
            switch (c = *p) {
            case 0: return NULL;
            case 'n': c = '\n'; break;
            case 't': c = ' '; break;
            case 'r': case 'b': case 'f': p++; continue;
            case 'u':
                if ((v = hex4(p + 1)) < 0)
                    return NULL;
                p += 5;
                if (v)
                    *o++ = latin(v);
                continue;
            }
            p++;
        } else if (c >= 0xc0) {         /* UTF-8 */
            int n = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : 1;
            long v = c & (0x3f >> n);
            while (n-- && ((unsigned char)*p & 0xc0) == 0x80)
                v = v << 6 | (*p++ & 0x3f);
            c = latin(v);
        }
        *o++ = c;
    }
    if (!*p)
        return NULL;
    *o = 0;
    return p + 1;
}

static void put(char *d, size_t n, const char *s)
{
    snprintf(d, n, "%s", s);
}

/* **bold**, `code` and the like go away */
static char *plain(const char *s)
{
    char *t = malloc(strlen(s) + 1), *o = t;
    if (!t)
        return NULL;
    for (; *s; s++) {
        if (*s == '`' || (*s == '*' && s[1] == '*') || (*s == '*' && s[-1] == '*' && o > t))
            continue;
        if (*s == '#' && (o == t || o[-1] == '\n')) {
            while (s[1] == '#' || s[1] == ' ')
                s++;
            continue;
        }
        *o++ = *s;
    }
    *o = 0;
    return t;
}

enum { AT_TOP, AT_ASSETS, AT_ASSET, AT_ELSE };

/* one value; NULL = this is no JSON */
static char *value(Ctx *x, char *p, int where, const char *key, int depth)
{
    char *s;
    if (depth > 20)
        return NULL;
    p = ws(p);
    if (*p == '"') {
        if (!(p = str(p, &s)))
            return NULL;
        if (where == AT_TOP && !strcmp(key, "tag_name"))
            put(x->tag, sizeof(x->tag), s);
        else if (where == AT_TOP && !strcmp(key, "body") && !x->r->notes)
            x->r->notes = plain(s);
        else if (where == AT_ASSET && !strcmp(key, "name"))
            put(x->aname, sizeof(x->aname), s);
        else if (where == AT_ASSET && !strcmp(key, "digest"))
            put(x->adigest, sizeof(x->adigest), s);
        else if (where == AT_ASSET && !strcmp(key, "browser_download_url"))
            put(x->aurl, sizeof(x->aurl), strlen(s) < sizeof(x->aurl) ? s : "");
        return p;
    }
    if (*p == '{' || *p == '[') {
        char close = *p == '{' ? '}' : ']';
        int in = AT_ELSE;
        if (close == '}' && depth == 0)
            in = AT_TOP;
        else if (close == ']' && where == AT_TOP && !strcmp(key, "assets"))
            in = AT_ASSETS;
        else if (close == '}' && where == AT_ASSETS) {
            in = AT_ASSET;
            x->aname[0] = x->aurl[0] = x->adigest[0] = 0;
            x->asize = 0;
        }
        p = ws(p + 1);
        if (*p == close)
            return p + 1;
        for (;;) {
            char *k = (char *)"";
            if (close == '}') {
                p = ws(p);
                if (*p != '"' || !(p = str(p, &k)))
                    return NULL;
                p = ws(p);
                if (*p++ != ':')
                    return NULL;
            }
            if (!(p = value(x, p, in, k, depth + 1)))
                return NULL;
            p = ws(p);
            if (*p == ',') {
                p++;
                continue;
            }
            if (*p != close)
                return NULL;
            break;
        }
        if (in == AT_ASSET) {
            /* the small package has all we take; the big one will do */
            size_t n = strlen(x->aname);
            int q = strncmp(x->aname, "Zorro-", 6) || n < 11 || strcmp(x->aname + n - 4, ".lha") ? 0 :
                    n > 10 && !strcmp(x->aname + n - 10, "-small.lha") ? 2 : 1;
            if (q > x->best && x->aurl[0] && x->asize) {
                Release *r = x->r;
                x->best = q;
                put(r->asset, sizeof(r->asset), x->aname);
                put(r->url, sizeof(r->url), x->aurl);
                r->size = x->asize;
                r->sha256[0] = 0;
                if (!strncmp(x->adigest, "sha256:", 7) && strlen(x->adigest) == 71)
                    put(r->sha256, sizeof(r->sha256), x->adigest + 7);
            }
        }
        return p + 1;
    }
    /* a number, true, false or null */
    s = p;
    if (where == AT_ASSET && !strcmp(key, "size"))
        x->asize = strtoul(p, NULL, 10);
    while ((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'z') || *p == '-' || *p == '+' || *p == '.' || *p == 'E')
        p++;
    return p > s ? p : NULL;
}

int release_parse(char *json, Release *r)
{
    Ctx x;
    const char *t;
    size_t i;
    memset(r, 0, sizeof(*r));
    memset(&x, 0, sizeof(x));
    x.r = r;
    json = ws(json);
    if (*json != '{' || !value(&x, json, AT_ELSE, "", 0) || !x.best)
        goto no;
    t = x.tag[0] == 'v' ? x.tag + 1 : x.tag;
    if (*t < '0' || *t > '9' || strlen(t) >= sizeof(r->version))
        goto no;
    for (i = 0; t[i]; i++)
        if ((t[i] < '0' || t[i] > '9') && t[i] != '.')
            goto no;
    strcpy(r->version, t);
    return 1;
no:
    free(r->notes);
    r->notes = NULL;
    return 0;
}
