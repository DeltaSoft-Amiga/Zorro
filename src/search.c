/*
 * Zorro - the filter of a pane, and searching subfolders.
 *
 * Filter: only the names that match stay in the list. Plain text matches
 * anywhere in the name, without regard to case; with wildcards (* ? # |
 * and the rest of AmigaDOS patterns) the whole name has to match.
 *
 * Search: search://<folder>?<text> is a view of the files and folders
 * below <folder> whose names match <text> the same way. It is filled in
 * the background, a slice at a time from the main loop (search_step), so
 * Zorro stays usable and Esc stops it. Folders are read breadth-first, so
 * what is near comes first. Each result keeps its full path in target;
 * its name is the path below <folder>.
 */
#include <exec/memory.h>
#include <dos/dosextens.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/utility.h>
#include <clib/alib_protos.h>
#include <string.h>
#include <stdio.h>

#include "zorro.h"
#include "net.h"

#define SEARCH_MAX  5000        /* results */

struct SDir {
    struct MinNode node;
    char path[1];
};

typedef struct ZSearch {
    char    root[ZPATH_MAX];
    char    pat[64];
    char    cpat[132];
    BOOL    wild;
    struct MinList dirs;        /* folders still to read */
    BPTR    lock;               /* the folder being read */
    char    cur[ZPATH_MAX];
    struct FileInfoBlock *fib;
    ULONG   folders;
    ULONG   shown;              /* results that have list nodes */
    ULONG   lastshow, laststat;
    BOOL    done, stopped, full;
} ZSearch;

/* ------------------------------------------------------------------ */
/* matching                                                            */

static BOOL has_wild(const char *s)
{
    for (; *s; s++)
        if (strchr("#?*|()[]~%'", *s))
            return TRUE;
    return FALSE;
}

/* "*" is not a wildcard in AmigaDOS 3.x unless switched on: make it #? */
static BOOL compile(const char *pat, char *cpat, ULONG clen)
{
    char tmp[132];
    ULONG n = 0;
    for (; *pat && n < sizeof(tmp) - 3; pat++) {
        if (*pat == '*') {
            tmp[n++] = '#';
            tmp[n++] = '?';
        } else
            tmp[n++] = *pat;
    }
    tmp[n] = 0;
    return ParsePatternNoCase((STRPTR)tmp, (STRPTR)cpat, clen) >= 0;
}

static BOOL substr_nocase(const char *hay, const char *needle)
{
    ULONG n = strlen(needle);
    if (!n)
        return TRUE;
    for (; *hay; hay++) {
        ULONG i;
        for (i = 0; i < n && hay[i] && ToLower((UBYTE)hay[i]) == ToLower((UBYTE)needle[i]); i++)
            ;
        if (i == n)
            return TRUE;
    }
    return FALSE;
}

static BOOL text_match(const char *pat, const char *cpat, BOOL wild, const char *name)
{
    if (!pat[0])
        return TRUE;
    if (wild)
        return MatchPatternNoCase((STRPTR)cpat, (STRPTR)name) != 0;
    return substr_nocase(name, pat);
}

void filter_compile(Pane *p)
{
    p->fwild = has_wild(p->filter) && compile(p->filter, p->fpat, sizeof(p->fpat));
}

BOOL filter_match(Pane *p, const char *name)
{
    if (!p->filter[0])
        return TRUE;
    if (p->srch) {
        /* results are paths: the filter looks at the names */
        const char *f = strrchr(name, '/');
        if (f)
            name = f + 1;
    }
    return text_match(p->filter, p->fpat, p->fwild, name);
}

/* ------------------------------------------------------------------ */
/* search://<folder>?<text>                                            */

BOOL search_parse(const char *path, char *root, ULONG rlen, char *pat, ULONG plen)
{
    const char *s, *q;
    ULONG l = strlen(VIRT_SEARCH_PREFIX);
    if (Strnicmp((STRPTR)path, (STRPTR)VIRT_SEARCH_PREFIX, l))
        return FALSE;
    s = path + l;
    if (!(q = strchr(s, '?')))
        return FALSE;
    if ((ULONG)(q - s) + 1 > rlen)
        return FALSE;
    memcpy(root, s, q - s);
    root[q - s] = 0;
    xstrlcpy(pat, q + 1, plen);
    return root[0] && pat[0];
}

void search_url(char *out, ULONG len, const char *root, const char *pat)
{
    snprintf(out, len, "%s%s?%s", VIRT_SEARCH_PREFIX, root, pat);
}

static void queue_dir(ZSearch *s, const char *path)
{
    struct SDir *d = AllocVec(sizeof(struct SDir) + strlen(path), MEMF_ANY);
    if (d) {
        strcpy(d->path, path);
        AddTail((struct List *)&s->dirs, (struct Node *)d);
    }
}

static void close_scan(ZSearch *s)
{
    struct Node *n;
    if (s->lock)
        UnLock(s->lock);
    s->lock = 0;
    while ((n = RemHead((struct List *)&s->dirs)))
        FreeVec(n);
}

BOOL search_running(Pane *p)
{
    return p->srch && !p->srch->done;
}

void search_stop(Pane *p)
{
    ZSearch *s = p->srch;
    if (!s || s->done)
        return;
    close_scan(s);
    s->done = TRUE;
    s->stopped = TRUE;
    if (p->lst.count > s->shown) {
        s->shown = p->lst.count;
        pane_add_nodes(p, 0);     /* 0: a sort may have moved new ones */
    }
}

void search_free(Pane *p)
{
    ZSearch *s = p->srch;
    if (!s)
        return;
    close_scan(s);
    if (s->fib)
        FreeDosObject(DOS_FIB, s->fib);
    FreeVec(s);
    p->srch = NULL;
}

/* start searching below root (into the pane's empty listing) */
BOOL search_start(Pane *p, const char *root, const char *pat)
{
    ZSearch *s;
    BPTR l;
    search_free(p);
    if (!(s = AllocVec(sizeof(ZSearch), MEMF_ANY | MEMF_CLEAR)))
        return FALSE;
    NewList((struct List *)&s->dirs);
    if (!(s->fib = AllocDosObject(DOS_FIB, NULL))) {
        FreeVec(s);
        return FALSE;
    }
    if (!(l = Lock((STRPTR)root, SHARED_LOCK))) {
        FreeDosObject(DOS_FIB, s->fib);
        FreeVec(s);
        return FALSE;
    }
    if (!NameFromLock(l, s->root, sizeof(s->root)))
        xstrlcpy(s->root, root, sizeof(s->root));
    UnLock(l);
    xstrlcpy(s->pat, pat, sizeof(s->pat));
    s->wild = has_wild(pat) && compile(pat, s->cpat, sizeof(s->cpat));
    queue_dir(s, s->root);
    s->lastshow = zticks;
    p->srch = s;
    return TRUE;
}

/* the path of cur below the root, "" for the root itself */
static const char *below_root(ZSearch *s)
{
    ULONG l = strlen(s->root);
    const char *r = s->cur + l;
    if (Strnicmp((STRPTR)s->cur, (STRPTR)s->root, l))
        return s->cur;
    while (*r == '/')
        r++;
    return r;
}

static void add_result(Pane *p, ZSearch *s, struct FileInfoBlock *fib)
{
    char rel[ZPATH_MAX], full[ZPATH_MAX];
    const char *b = below_root(s);
    ZEntry *e;
    BOOL dir = fib->fib_DirEntryType > 0;

    if (b[0])
        snprintf(rel, sizeof(rel), "%s/%s", b, fib->fib_FileName);
    else
        xstrlcpy(rel, fib->fib_FileName, sizeof(rel));
    path_join(full, sizeof(full), s->cur, fib->fib_FileName);
    if (!(e = lst_new_entry(&p->lst, rel, dir)))
        return;
    e->dtype = fib->fib_DirEntryType;
    e->prot = fib->fib_Protection;
    e->size = dir ? 0 : fib->fib_Size;
    e->date = fib->fib_Date;
    if (fib->fib_Comment[0])
        e->comment = pool_strdup(p->lst.pool, fib->fib_Comment);
    e->target = pool_strdup(p->lst.pool, full);
    if (e->target)
        lst_finish_entry(&p->lst, e);
}

/* read on for about ms milliseconds; TRUE while there is more */
BOOL search_step(Pane *p, ULONG ms)
{
    ZSearch *s = p->srch;
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR oldwin;
    ULONG t0;

    if (!s || s->done)
        return FALSE;
    oldwin = me->pr_WindowPtr;
    me->pr_WindowPtr = (APTR)-1;        /* no "insert volume" requesters */
    t0 = zmillis();
    while (zmillis() - t0 < ms) {
        struct FileInfoBlock *fib = s->fib;
        if (!s->lock) {
            struct SDir *d = (struct SDir *)RemHead((struct List *)&s->dirs);
            if (!d) {
                s->done = TRUE;
                break;
            }
            xstrlcpy(s->cur, d->path, sizeof(s->cur));
            FreeVec(d);
            if (!(s->lock = Lock((STRPTR)s->cur, SHARED_LOCK)))
                continue;
            if (!Examine(s->lock, fib) || fib->fib_DirEntryType <= 0) {
                UnLock(s->lock);
                s->lock = 0;
                continue;
            }
            s->folders++;
            continue;
        }
        if (!ExNext(s->lock, fib)) {
            UnLock(s->lock);
            s->lock = 0;
            continue;
        }
        /* into real folders only: links can make loops */
        if (fib->fib_DirEntryType == ST_USERDIR) {
            char sub[ZPATH_MAX];
            path_join(sub, sizeof(sub), s->cur, fib->fib_FileName);
            queue_dir(s, sub);
        }
        if (text_match(s->pat, s->cpat, s->wild, fib->fib_FileName)) {
            add_result(p, s, fib);
            if (p->lst.count >= SEARCH_MAX) {
                close_scan(s);
                s->done = TRUE;
                s->full = TRUE;
                break;
            }
        }
    }
    me->pr_WindowPtr = oldwin;

    /* new results go to the list twice a second, and at the end */
    if (p->lst.count > s->shown && (s->done || zticks - s->lastshow >= 5)) {
        s->shown = p->lst.count;
        s->lastshow = zticks;
        pane_add_nodes(p, 0);     /* 0: a sort may have moved new ones */
    }
    if (s->done || zticks - s->laststat >= 3) {
        s->laststat = zticks;
        gui_update_status();
    }
    return !s->done;
}

void search_status(Pane *p, ULONG n, char *buf, ULONG len)
{
    ZSearch *s = p->srch;
    if (!s) {
        buf[0] = 0;
        return;
    }
    if (!s->done)
        snprintf(buf, len, "Searching \"%s\" in %s ...  %ld found, %ld folders (Esc stops)",
                 s->pat, s->root, (long)n, (long)s->folders);
    else
        snprintf(buf, len, "%ld found for \"%s\" in %s (%ld folders)%s",
                 (long)n, s->pat, s->root, (long)s->folders,
                 s->full ? ": the first " "5000" " only" : s->stopped ? ", stopped" : "");
}
