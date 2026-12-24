/*
 * release - what GitHub's "latest release" answer (JSON) says
 * Plain C, no Amiga calls: the tests run it on Linux too.
 */
#ifndef RELEASE_H
#define RELEASE_H

typedef struct {
    char version[16];           /* "1.52" */
    char asset[64];             /* the package to fetch */
    char url[256];
    char sha256[65];            /* in hex; "" when GitHub gives none */
    unsigned long size;
    char *notes;                /* what is new, plain text; free() it */
} Release;

/* json is changed on the way; 0 = no release in it that can be used */
int release_parse(char *json, Release *r);

/* "1.5" < "1.51" < "1.6": the digits after the point are a fraction */
long version_num(const char *v);

#endif
