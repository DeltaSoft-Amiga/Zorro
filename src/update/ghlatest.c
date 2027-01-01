/* ghlatest - see ghlatest.h */
#include <string.h>
#include <stdio.h>
#include "ghlatest.h"

#define DEEP 32

int gh_match(const char *p, const char *s)
{
    const char *star = NULL, *back = NULL;
    while (*s) {
        if (*p == '*') {
            star = ++p;
            back = s;
        } else if (*p == *s) {
            p++;
            s++;
        } else if (star) {
            p = star;
            s = ++back;
        } else
            return 0;
    }
    while (*p == '*')
        p++;
    return !*p;
}

static const char *blank(const char *p)
{
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
        p++;
    return p;
}

/* the string that starts at p (a "): what is after it, or NULL. out (may be
 * NULL) gets it; one that is too long or has more than plain letters in it
 * becomes "", as nothing that is wanted here looks like that */
static const char *string(const char *p, char *out, int len)
{
    int n = 0, plain = 1;
    for (p++; *p && *p != '"'; p++) {
        if (*p == '\\') {
            if (!*++p)
                return NULL;
            if (*p != '/')
                plain = 0;
        }
        if ((unsigned char)*p < 32 || (unsigned char)*p > 126)
            plain = 0;
        if (n < len - 1)
            out[n] = *p;
        n++;
    }
    if (out)
        out[plain && n < len ? n : 0] = 0;
    return *p ? p + 1 : NULL;
}

/* passes over the value at p: what is after it, or NULL */
static const char *skip(const char *p)
{
    int deep = 0;
    do {
        p = blank(p);
        if (*p == '"') {
            if (!(p = string(p, NULL, 0)))
                return NULL;
        } else if (*p == '{' || *p == '[') {
            if (++deep > DEEP)
                return NULL;
            p++;
            continue;
        } else if (*p == '}' || *p == ']') {
            if (--deep < 0)
                return NULL;
            p++;
        } else if (deep && (*p == ',' || *p == ':')) {
            p++;
            continue;
        } else {
            const char *q = p;
            while ((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'z') || *p == '-' || *p == '+' || *p == '.' || *p == 'E')
                p++;
            if (p == q)
                return NULL;
        }
    } while (deep);
    return p;
}

/* the next "name": of an object; p is after its { or after a value. What the
 * value starts with, or NULL: no more, or nonsense (*end: it ended right, and
 * here is what follows) */
static const char *member(const char *p, int first, char *name, int len, const char **end)
{
    *end = NULL;
    p = blank(p);
    if (*p == '}') {
        *end = p + 1;
        return NULL;
    }
    if (!first) {
        if (*p != ',')
            return NULL;
        p = blank(p + 1);
    }
    if (*p != '"' || !(p = string(p, name, len)))
        return NULL;
    p = blank(p);
    return *p == ':' ? blank(p + 1) : NULL;
}

static int hexes(const char *s)
{
    int i;
    for (i = 0; (s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'); i++)
        ;
    return s[i] ? 0 : i;
}

/* one of the files of the release: what is after it, or NULL. *fits: it is a package that is wanted */
static const char *asset(const char *p, const char *repo, const char *pattern, GhLatest *o, int *fits)
{
    char key[32], name[128] = "", digest[80] = "", want[160];
    const char *end;
    int first = 1, n;
    o->url[0] = 0;
    o->size = 0;
    if (*p != '{')
        return NULL;
    for (p++; ; first = 0) {
        const char *v = member(p, first, key, sizeof(key), &end);
        if (!v) {
            if (!end)
                return NULL;
            break;
        }
        if (*v == '"' && !strcmp(key, "name"))
            p = string(v, name, sizeof(name));
        else if (*v == '"' && !strcmp(key, "digest"))
            p = string(v, digest, sizeof(digest));
        else if (*v == '"' && !strcmp(key, "browser_download_url"))
            p = string(v, o->url, sizeof(o->url));
        else {
            if (!strcmp(key, "size")) {
                const char *q = v;
                for (o->size = 0; *q >= '0' && *q <= '9' && o->size < 100000000UL; q++)
                    o->size = o->size * 10 + (*q - '0');
            }
            p = skip(v);
        }
        if (!p)
            return NULL;
    }
    n = snprintf(want, sizeof(want), "https://github.com/%s/releases/download/", repo);
    *fits = name[0] && gh_match(pattern, name) && o->size && o->size < 100000000UL && n < (int)sizeof(want) &&
            !strncmp(o->url, want, n) && !strstr(o->url, "..") && !strpbrk(o->url, " ?#%\\") && strlen(o->url) < 251 &&
            !strncmp(digest, "sha256:", 7) && hexes(digest + 7) == 64;
    if (*fits)
        strcpy(o->sha256, digest + 7);
    return end;
}

int gh_latest(const char *text, const char *repo, const char *pattern, GhLatest *out)
{
    char key[32], tag[32] = "";
    const char *p = blank(text), *end, *v;
    int first = 1, found = 0, pre = -1, draft = -1, i;
    GhLatest a;
    memset(out, 0, sizeof(*out));
    memset(&a, 0, sizeof(a));
    if (*p != '{')
        return 0;
    for (p++; (v = member(p, first, key, sizeof(key), &end)); first = 0) {
        if (!strcmp(key, "tag_name") && *v == '"')
            p = string(v, tag, sizeof(tag));
        else if (!strcmp(key, "assets") && *v == '[') {
            p = blank(v + 1);
            while (*p == '{') {
                int fits = 0;
                if (!(p = asset(p, repo, pattern, &a, &fits)))
                    return 0;
                if (fits) {
                    found++;
                    *out = a;
                }
                p = blank(p);
                if (*p == ',') {
                    p = blank(p + 1);
                    if (*p != '{')
                        return 0;
                }
            }
            if (*p++ != ']')
                return 0;
        } else {
            if (!strcmp(key, "prerelease"))
                pre = strncmp(v, "false", 5) != 0;
            else if (!strcmp(key, "draft"))
                draft = strncmp(v, "false", 5) != 0;
            p = skip(v);
        }
        if (!p)
            return 0;
    }
    /* two that fit: nobody knows which */
    if (!end || *blank(end) || found != 1 || pre != 0 || draft != 0)
        return 0;
    v = tag + (tag[0] == 'v' || tag[0] == 'V');
    for (i = 0; (v[i] >= '0' && v[i] <= '9') || v[i] == '.'; i++)
        ;
    if (v[i] || !i || i > 15 || *v == '.')
        return 0;
    strcpy(out->version, v);
    return 1;
}
