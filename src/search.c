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
 *
 * search://<folder>?<text>:contains:<words> finds the files that have
 * <words> in them (<text> can be empty: any name). That, and any search on
 * a server or inside an archive, runs in a process of its own (find.c).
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
#include "utext.h"
#include "net.h"
#include "archive.h"
#include "find.h"

#define SEARCH_MAX  5000        /* results */

struct SDir {
    struct MinNode node;
    char path[1];
};

typedef struct ZSearch {
    char    root[ZPATH_MAX];
    ZMatch  name;
    char    text[64];           /* to find inside the files, or "" */
    ZFind  *find;               /* the process, when it is not done here */
    BOOL    foreign;            /* on a server or in an archive */
    struct MinList dirs;        /* folders still to read */
    BPTR    lock;               /* the folder being read */
    char    cur[ZPATH_MAX];
    struct FileInfoBlock *fib;
    ULONG   folders;
    ULONG   files, big, unread; /* looked into; too big to fetch; not readable */
    char    error[160];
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
    char typed[ZNAME_MAX];
    if (!pat[0])
        return TRUE;
    /* the pattern is in the keyboard's letters, unless it came in UTF-8 */
    if (ut_wide(name, strlen(name)) && !ut_wide(pat, strlen(pat))) {
        ut_typable(name, typed, sizeof(typed));
        name = typed;
    }
    if (wild)
        return MatchPatternNoCase((STRPTR)cpat, (STRPTR)name) != 0;
    return substr_nocase(name, pat);
}

void match_compile(ZMatch *m, const char *pat)
{
    xstrlcpy(m->pat, pat, sizeof(m->pat));
    m->wild = has_wild(m->pat) && compile(m->pat, m->cpat, sizeof(m->cpat));
}

BOOL match_name(const ZMatch *m, const char *name)
{
    return text_match(m->pat, m->cpat, m->wild, name);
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

/* ":" cannot be in a name, so this cannot be part of one */
#define CONTAINS ":contains:"

BOOL search_parse(const char *path, char *root, ULONG rlen, char *pat, ULONG plen)
{
    const char *s, *q, *t;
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
    q++;
    t = strstr(q, CONTAINS);
    xstrlcpy(pat, q, t && (ULONG)(t - q) + 1 < plen ? (LONG)(t - q) + 1 : (LONG)plen);
    return root[0] && (pat[0] || (t && t[strlen(CONTAINS)]));
}

/* the words to find inside the files ("" if none) */
void search_text(const char *path, char *text, ULONG len)
{
    const char *q = strchr(path, '?'), *t = q ? strstr(q, CONTAINS) : NULL;
    xstrlcpy(text, t ? t + strlen(CONTAINS) : "", len);
}

void search_url(char *out, ULONG len, const char *root, const char *pat, const char *text)
{
    snprintf(out, len, "%s%s?%s%s%s", VIRT_SEARCH_PREFIX, root, pat,
             text && text[0] ? CONTAINS : "", text && text[0] ? text : "");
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
    if (s->find) {
        const ZFindState *st = find_state(s->find);
        s->folders = st->folders;
        s->files = st->files;
        s->big = st->big;
        s->unread = st->unread;
        find_end(s->find);
        s->find = NULL;
    }
}

/* the results are not files on a disk (a server, an archive) */
BOOL search_foreign(Pane *p)
{
    return p->srch && p->srch->foreign;
}

BOOL search_running(Pane *p)
{
    return p->srch && !p->srch->done;
}

/* does it need our time? (Not the ones in a process of their own: they
 * run below us and would not get any if we asked again and again) */
BOOL search_hungry(Pane *p)
{
    return search_running(p) && !p->srch->find;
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
BOOL search_start(Pane *p, const char *root, const char *pat, const char *text)
{
    ZSearch *s;
    BPTR l = 0;
    BOOL archive = FALSE, remote = url_is_remote(root);
    search_free(p);
    if (!(s = AllocVec(sizeof(ZSearch), MEMF_ANY | MEMF_CLEAR)))
        return FALSE;
    NewList((struct List *)&s->dirs);
    if (!(s->fib = AllocDosObject(DOS_FIB, NULL))) {
        FreeVec(s);
        return FALSE;
    }
    xstrlcpy(s->root, root, sizeof(s->root));
    if (!remote) {
        /* a folder; an archive or a folder in one */
        if ((l = Lock((STRPTR)root, SHARED_LOCK))) {
            if (!NameFromLock(l, s->root, sizeof(s->root)))
                xstrlcpy(s->root, root, sizeof(s->root));
            archive = Examine(l, s->fib) && s->fib->fib_DirEntryType < 0;
            UnLock(l);
        } else
            archive = TRUE;
    }
    match_compile(&s->name, pat);
    xstrlcpy(s->text, text, sizeof(s->text));
    s->foreign = remote || archive;
    if (s->foreign || s->text[0]) {
        if (!(s->find = find_start(s->root, archive, pat, text))) {
            FreeDosObject(DOS_FIB, s->fib);
            FreeVec(s);
            return FALSE;
        }
    } else
        queue_dir(s, s->root);
    s->lastshow = zticks;
    p->srch = s;
    return TRUE;
}

/* what the process found goes into the listing */
static void take_found(Pane *p, ZSearch *s, ULONG ms)
{
    ULONG t0 = zmillis();
    BOOL ended = find_done(s->find);    /* before the list: nothing comes after it */
    const ZFindState *st = find_state(s->find);
    ZFound *r;
    while ((r = find_next(s->find))) {
        ZEntry *e = lst_new_found(&p->lst, r->rel, r->dir);
        if (e) {
            e->dtype = r->dir ? ST_USERDIR : ST_FILE;
            e->prot = r->prot;
            e->size = r->size;
            e->date = r->date;
            if (r->comment[0])
                e->comment = pool_strdup(p->lst.pool, r->comment);
            if ((e->target = pool_strdup(p->lst.pool, r->full)))
                lst_finish_entry(&p->lst, e);
        }
        FreeVec(r);
        if (p->lst.count >= SEARCH_MAX) {
            s->full = TRUE;
            break;
        }
        if (zmillis() - t0 >= ms)
            return;
    }
    s->folders = st->folders;
    s->files = st->files;
    s->big = st->big;
    s->unread = st->unread;
    if (ended || s->full) {
        xstrlcpy(s->error, st->error, sizeof(s->error));
        close_scan(s);
        s->done = TRUE;
    }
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
    if (!(e = lst_new_found(&p->lst, rel, dir)))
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
    if (s->find) {
        take_found(p, s, ms);
        goto show;
    }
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
            if (path_join(sub, sizeof(sub), s->cur, (char *)fib->fib_FileName))
                queue_dir(s, sub);
        }
        if (match_name(&s->name, (char *)fib->fib_FileName)) {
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
show:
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
    {
        char what[160], looked[80], left[80];
        if (s->text[0])
            snprintf(what, sizeof(what), "\"%s\" inside %s%s%s", s->text, s->name.pat[0] ? "\"" : "",
                     s->name.pat[0] ? s->name.pat : "files", s->name.pat[0] ? "\"" : "");
        else
            snprintf(what, sizeof(what), "\"%s\"", s->name.pat);
        if (s->text[0])
            snprintf(looked, sizeof(looked), "%ld file%s", (long)s->files, s->files == 1 ? "" : "s");
        else
            snprintf(looked, sizeof(looked), "%ld folder%s", (long)s->folders, s->folders == 1 ? "" : "s");
        left[0] = 0;
        if (s->big)
            snprintf(left, sizeof(left), ", %ld over 1 MB left out", (long)s->big);
        if (s->unread)
            snprintf(left + strlen(left), sizeof(left) - strlen(left), ", %ld not readable", (long)s->unread);
        if (!s->done)
            snprintf(buf, len, "Searching %s in %s ...  %ld found, %s (Esc stops)",
                     what, s->root, (long)n, looked);
        else if (s->error[0])
            snprintf(buf, len, "Search in %s: %s (%ld found)", s->root, s->error, (long)n);
        else
            snprintf(buf, len, "%ld found for %s in %s (%s%s)%s",
                     (long)n, what, s->root, looked, left,
                     s->full ? ": the first " "5000" " only" : s->stopped ? ", stopped" : "");
    }
}
