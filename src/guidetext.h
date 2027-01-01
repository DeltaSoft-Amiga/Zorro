/* guidetext - an AmigaGuide file as plain text. Plain C: tools/fuzz/plain84.c runs it on Linux. */
#ifndef GUIDETEXT_H
#define GUIDETEXT_H
int  guide_is(const char *in, long n);
/* in: n bytes of it (the end may be missing); out: at most max bytes and a 0. How many */
long guide_text(const char *in, long n, char *out, long max);
#endif
