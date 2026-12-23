/* Zorro - searches in a process of their own: contents, servers, archives */
#ifndef ZORRO_FIND_H
#define ZORRO_FIND_H

/* a name to match: plain text anywhere in it, or a pattern (search.c) */
typedef struct ZMatch {
    char pat[64];
    char cpat[132];
    BOOL wild;
} ZMatch;
void match_compile(ZMatch *m, const char *pat);
BOOL match_name(const ZMatch *m, const char *name);

typedef struct ZFound {
    struct MinNode node;
    char *rel, *full, *comment;     /* path below the folder; full path or address */
    BOOL  dir;
    ULONG size, prot;
    struct DateStamp date;
} ZFound;

typedef struct ZFindState {
    BOOL  archive;
    volatile ULONG folders, files;  /* looked at so far */
    volatile ULONG big, unread;     /* too big to fetch, could not be read */
    char  error[160];               /* why it could not start or go on */
} ZFindState;

typedef struct ZFind ZFind;
ZFind  *find_start(const char *root, BOOL archive, const char *name, const char *text);
ZFound *find_next(ZFind *f);
const ZFindState *find_state(ZFind *f);
BOOL    find_done(ZFind *f);
void    find_end(ZFind *f);
void    find_reap(BOOL wait);

#endif
