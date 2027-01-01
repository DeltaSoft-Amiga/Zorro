/* guidetext - see guidetext.h */
#include <string.h>
#include "guidetext.h"

typedef struct { char *p; long n, max; } Out;

static void put(Out *o, int c)
{
    if (o->n < o->max)
        o->p[o->n++] = (char)c;
}

static void puts_(Out *o, const char *s)
{
    while (*s)
        put(o, *s++);
}

static int low(int c)
{
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

static int alpha(int c)
{
    return low(c) >= 'a' && low(c) <= 'z';
}

/* does the command (without case) stand here, as a whole word? */
static int is(const char *s, const char *e, const char *cmd)
{
    while (*cmd && s < e && low((unsigned char)*s) == *cmd)
        s++, cmd++;
    return !*cmd && (s == e || !alpha((unsigned char)*s));
}

int guide_is(const char *in, long n)
{
    return n >= 9 && is(in, in + n, "@database");
}

/* the next word, or what is in quotes: its start and end */
static const char *word(const char *s, const char *e, const char **a, const char **z)
{
    while (s < e && (*s == ' ' || *s == '\t'))
        s++;
    if (s < e && *s == '"') {
        *a = ++s;
        while (s < e && *s != '"')
            s++;
        *z = s;
        return s < e ? s + 1 : s;
    }
    *a = s;
    while (s < e && *s != ' ' && *s != '\t' && *s != '}')
        s++;
    *z = s;
    return s;
}

/* text with \@ and \\ */
static void text(Out *o, const char *s, const char *e)
{
    for (; s < e; s++) {
        if (*s == '\\' && s + 1 < e && (s[1] == '@' || s[1] == '\\'))
            s++;
        put(o, *s);
    }
}

static void title(Out *o, const char *a, const char *z)
{
    if (a == z)
        return;
    if (o->n)
        puts_(o, o->p[o->n - 1] == '\n' ? "\n" : "\n\n");
    puts_(o, "- ");
    text(o, a, z);
    puts_(o, " -\n\n");
}

long guide_text(const char *in, long n, char *out, long max)
{
    Out o;
    const char *end = in + n, *s = in;
    const char *ta = 0, *tz = 0;        /* the title of the node, until its text begins */
    int innode = 0;
    o.p = out; o.n = 0; o.max = max;
    while (s < end && o.n < max) {
        const char *e = memchr(s, '\n', end - s), *l = s, *a, *z;
        int nl = e != 0;
        if (!e)
            e = end;
        s = nl ? e + 1 : e;
        if (e > l && e[-1] == '\r')
            e--;
        if (l < e && *l == '@' && l + 1 < e && l[1] != '{') {
            const char *c = l + 1;
            if (is(c, e, "node")) {
                c = word(c + 4, e, &a, &z);
                ta = a; tz = z;                 /* no title: its name */
                word(c, e, &a, &z);
                if (a < z) ta = a, tz = z;
                innode = 1;
            } else if (is(c, e, "title") && innode && ta) {
                word(c + 5, e, &a, &z);
                if (a < z) ta = a, tz = z;
            } else if (is(c, e, "endnode")) {
                if (ta) title(&o, ta, tz);
                ta = 0;
                innode = 0;
            }
            continue;                           /* the other ones are not to be seen */
        }
        if (!innode)
            continue;
        if (ta) {
            title(&o, ta, tz);
            ta = 0;
            if (l == e)
                continue;                       /* one empty line is enough */
        }
        while (l < e) {
            if (*l == '\\' && l + 1 < e && (l[1] == '@' || l[1] == '\\')) {
                put(&o, l[1]);
                l += 2;
            } else if (*l == '@' && l + 1 < e && l[1] == '{') {
                const char *c = l + 2;
                while (c < e && (*c == ' ' || *c == '\t'))
                    c++;
                if (c < e && *c == '"') {       /* a link: what is on its button */
                    c = word(c, e, &a, &z);
                    while (a < z && (*a == ' ' || *a == '\t')) a++;
                    while (z > a && (z[-1] == ' ' || z[-1] == '\t')) z--;
                    text(&o, a, z);
                } else if (is(c, e, "line"))
                    put(&o, '\n');
                else if (is(c, e, "par"))
                    puts_(&o, "\n\n");
                else if (is(c, e, "tab"))
                    put(&o, '\t');
                else if (is(c, e, "amigaguide"))
                    puts_(&o, "AmigaGuide(R)");
                /* up to the end of it; a } in quotes does not count */
                {
                    int q = 0;
                    for (; c < e && (q || *c != '}'); c++)
                        if (*c == '"') q = !q;
                }
                l = c < e ? c + 1 : e;
            } else
                put(&o, *l++);
        }
        put(&o, '\n');
    }
    out[o.n] = 0;
    return o.n;
}
