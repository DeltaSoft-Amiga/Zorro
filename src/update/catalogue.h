/*
 * catalogue - the signed list of what can be had: Zorro itself and its parts
 * Plain C, no Amiga calls: the tests run it on Linux too.
 *
 * Lines of text (Latin 1), "signature <128 hex digits>" as the last one: an
 * Ed25519 signature of all the bytes before it. tools/catalogue.py writes it.
 *
 *   ZorroCatalogue 1
 *   serial 12                       only goes up
 *   date 2026-12-28
 *   program 1.76 <bytes> <sha256> <url>
 *   note One line of what is new
 *   part <id> <version> <bytes> <sha256> <url>
 *   name Tachyon, the web browser   these belong to the part above them
 *   about One line
 *   into tachyon | fonts            where it goes: the program knows the drawers
 *   into program <Name>             a program of others, unchanged: a drawer and a program of this name
 *   into mui <Name.mcc>             classes of MUI: the package has them in Libs/MUI/AmigaOS3; the version of
 *                                   the part is the one of this class
 *   with <id>...                    parts that this one does not work without: they come with it
 *   github <owner/name> <pattern>   its own repository. What its newest release has is taken when it is newer
 *                                   than this list (ghlatest.h); pattern: of the package's name, with *
 *   keep <name>...                  files that the user may have changed: only when they are missing
 *   needs mui fpu
 *   space <KB>                      on the disk
 *   file <name> <bytes> [old name]  fonts: how to see that it is here
 *   end
 *
 * Lines that are not known are passed over. A part with an "into" or "needs"
 * that is not known is for a later ZorroUpdate.
 */
#ifndef CATALOGUE_H
#define CATALOGUE_H

#define CAT_PARTS 16
#define CAT_FILES 80

enum { INTO_NONE, INTO_TACHYON, INTO_FONTS, INTO_PROGRAM, INTO_MUI };
enum { NEEDS_MUI = 1, NEEDS_FPU = 2, NEEDS_LATER = 4 };

typedef struct {
    const char *version, *sha256, *url;
    unsigned long size;
} CatFetch;

typedef struct {
    const char *name, *old;     /* old: the same file under the name it had; or NULL */
    unsigned long size;
} CatFile;

typedef struct {
    const char *id, *name, *about;
    CatFetch get;
    int into, needs;
    unsigned long space;        /* KB */
    const char *prog, *repo, *pattern, *keep, *with;    /* or NULL; prog: of INTO_MUI the class */
    int file, nfiles;           /* in Catalogue.files */
} CatPart;

typedef struct {
    unsigned long serial;
    const char *date;
    CatFetch program;
    char *notes;                /* lines; in the text itself */
    CatPart part[CAT_PARTS];
    int nparts;
    CatFile files[CAT_FILES];
    int nfiles;
} Catalogue;

/* where the signature line starts, and its 64 bytes; -1: there is none */
long cat_signature(const char *text, long len, unsigned char sig[64]);

/* text (len bytes, up to the signature) is changed, and c points into it.
 * 0: it is not understood */
int cat_parse(char *text, long len, Catalogue *c);

/* Zorro's versions: "1.5" < "1.51" < "1.6" (the digits after the point are a fraction) */
long version_num(const char *v);
/* the others: "0.14.2" < "0.14.10": < 0, 0, > 0 */
int version_cmp(const char *a, const char *b);

#endif
