/*
 * ghlatest - what GitHub says of the newest release of a program of others
 * (api.github.com/repos/<owner>/<name>/releases/latest: never a test version)
 * Plain C, no Amiga calls: the tests run it on Linux too.
 */
#ifndef GHLATEST_H
#define GHLATEST_H

typedef struct {
    char version[16];           /* "3.0.0", of the tag "v3.0.0" */
    char sha256[65];
    char url[256];
    unsigned long size;
} GhLatest;

/* does name look like pattern, where one or more * stand for anything? */
int gh_match(const char *pattern, const char *name);

/* text: the answer, with a 0 at its end. repo: "owner/name"; pattern: of the
 * package's name. 1: out has the one package that fits. 0: there is none, or
 * something is not as it has to be (a test version, an address of another
 * place, no SHA-256) */
int gh_latest(const char *text, const char *repo, const char *pattern, GhLatest *out);

#endif
