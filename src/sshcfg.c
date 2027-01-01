/* sshcfg - see sshcfg.h */
#include <string.h>
#include <stdlib.h>
#include "sshcfg.h"

#define LINE 512

static int low(int c)
{
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

static int same(const char *a, const char *b)
{
    while (*a && low((unsigned char)*a) == low((unsigned char)*b))
        a++, b++;
    return !*a && !*b;
}

/* * and ? as in OpenSSH; without recursion, so that no pattern can take for ever */
static int match(const char *p, const char *s)
{
    const char *star = 0, *from = 0;
    while (*s) {
        if (*p == '*') {
            star = ++p;
            from = s;
        } else if (*p && (*p == '?' || low((unsigned char)*p) == low((unsigned char)*s))) {
            p++;
            s++;
        } else if (star) {
            p = star;
            s = ++from;
        } else
            return 0;
    }
    while (*p == '*')
        p++;
    return !*p;
}

/* the next line into b, without blanks around it; 0 at the end */
static int next_line(const char **at, char *b)
{
    const char *s = *at;
    int n = 0;
    if (!*s)
        return 0;
    while (*s == ' ' || *s == '\t')
        s++;
    while (*s && *s != '\n') {
        if (n < LINE - 1)
            b[n++] = *s;
        s++;
    }
    while (n && (b[n - 1] == ' ' || b[n - 1] == '\t' || b[n - 1] == '\r'))
        n--;
    b[n] = 0;
    *at = *s ? s + 1 : s;
    return 1;
}

/* the next word, in quotes or not; 0: there is none */
static char *word(char **s)
{
    char *a = *s, *e;
    while (*a == ' ' || *a == '\t')
        a++;
    if (!*a || *a == '#')
        return 0;
    if (*a == '"') {
        for (e = ++a; *e && *e != '"'; e++)
            ;
    } else
        for (e = a; *e && *e != ' ' && *e != '\t'; e++)
            ;
    *s = *e ? e + 1 : e;
    *e = 0;
    return a;
}

/* "Key value" or "Key = value": the key; *rest: what follows */
static char *keyword(char *b, char **rest)
{
    char *e = b;
    int eq;
    while (*e && *e != ' ' && *e != '\t' && *e != '=')
        e++;
    eq = *e == '=';
    if (*e)
        *e++ = 0;
    while (*e == ' ' || *e == '\t')
        e++;
    if (!eq && *e == '=')
        e++;
    *rest = e;
    return *b && *b != '#' ? b : 0;
}

/* %h is the name that was asked for */
static void expand(const char *s, const char *name, char *out, int len)
{
    int n = 0;
    while (*s && n < len - 1) {
        if (*s == '%' && s[1] == 'h') {
            const char *q = name;
            while (*q && n < len - 1)
                out[n++] = *q++;
            s += 2;
        } else {
            if (*s == '%' && s[1] == '%')
                s++;
            out[n++] = *s++;
        }
    }
    out[n] = 0;
}

static void copy(char *d, const char *s, int len)
{
    int n = 0;
    while (*s && n < len - 1)
        d[n++] = *s++;
    d[n] = 0;
}

int ssh_lookup(const char *text, const char *name, SshHost *h)
{
    char b[LINE], *k, *r, *w;
    int on = 1, any = 0;                /* (before the first Host: for all) */
    memset(h, 0, sizeof(*h));
    while (next_line(&text, b)) {
        if (!(k = keyword(b, &r)))
            continue;
        if (same(k, "host")) {
            int no = 0;
            on = 0;
            while ((w = word(&r))) {
                if (*w == '!') {
                    if (match(w + 1, name))
                        no = 1;
                } else if (match(w, name))
                    on = 1;
            }
            if (no)
                on = 0;
            continue;
        }
        if (same(k, "match")) {         /* its conditions are not for us, but "all" */
            w = word(&r);
            on = w && same(w, "all");
            continue;
        }
        if (!on || !(w = word(&r)) || !*w)
            continue;
        /* the first one that is found counts */
        if (same(k, "hostname")) {
            if (!h->host[0])
                expand(w, name, h->host, sizeof(h->host)), any = 1;
        } else if (same(k, "user")) {
            if (!h->user[0])
                copy(h->user, w, sizeof(h->user)), any = 1;
        } else if (same(k, "port")) {
            long p = strtol(w, &r, 10);
            if (!h->port && !*r && p > 0 && p < 65536)
                h->port = (int)p, any = 1;
        } else if (same(k, "identityfile")) {
            if (h->nkeys < SSH_KEYS && !same(w, "none") && strlen(w) < sizeof(h->key[0]))
                copy(h->key[h->nkeys++], w, sizeof(h->key[0])), any = 1;
        }
    }
    return any;
}

void ssh_names(const char *text, void (*each)(void *h, const char *name), void *h)
{
    char b[LINE], *k, *r, *w;
    while (next_line(&text, b)) {
        if (!(k = keyword(b, &r)) || !same(k, "host"))
            continue;
        while ((w = word(&r)))
            if (*w && !strpbrk(w, "*?!/@:"))
                each(h, w);
    }
}
