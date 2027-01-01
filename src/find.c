/*
 * Zorro - the searches that take time: in the contents of files, on
 * servers and inside archives.
 *
 * They run in a process of their own ("Zorro Search"), which has its own
 * connection to the server and its own open archive, and hands over what
 * it finds through a list; search.c shows it. Zorro stays usable even
 * while a server is slow to answer.
 */
#include <exec/memory.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/utility.h>
#include <clib/alib_protos.h>
#include <string.h>
#include <stdio.h>

#include "zorro.h"
#include "net.h"
#include "archive.h"
#include "find.h"
#include "xad/xad_inline.h"

#define BUFSIZE     32768
#define NEEDLE_MAX  130
#define REMOTE_MAX  (1024 * 1024)   /* bigger files are not fetched to look inside */
#define DEPTH_MAX   32

struct FDir {
    struct MinNode node;
    UWORD depth;
    char  path[1];
};

struct ZFind {
    struct ZFind *next;             /* the ones given up, until they end */
    char  root[ZPATH_MAX];
    ZMatch name;
    char  text[64];
    /* the text to find, lower case, as Latin-1 and as UTF-8 */
    UBYTE needle[2][NEEDLE_MAX];
    ULONG nlen[2];
    int   nneedles;
    UBYTE fold[256];
    ULONG skip[2][256];         /* by the byte in the file, in either case; 0: the last letter */
    ULONG after[2];             /* how far to go on from there */
    UBYTE *buf;
    struct MinList dirs;
    struct SignalSemaphore sem;     /* for results */
    struct MinList results;
    ZFindState st;
    volatile BOOL abort, finished;
    char  tmp[40];
};

static ZFind *orphans;

/* ------------------------------------------------------------------ */
/* the text                                                            */

static void prepare(ZFind *f)
{
    char u[NEEDLE_MAX];
    int i, k;
    for (i = 0; i < 256; i++)
        f->fold[i] = ToLower(i);
    xstrlcpy((char *)f->needle[0], f->text, NEEDLE_MAX);
    f->nneedles = 1;
    net_to_utf8(f->text, u, sizeof(u));
    if (strcmp(u, f->text)) {
        /* letters beyond ASCII: files from other systems have UTF-8.
         * Lower case first, as folding does not know UTF-8 */
        xstrlcpy((char *)f->needle[1], u, NEEDLE_MAX);
        f->nneedles = 2;
    }
    for (k = 0; k < f->nneedles; k++) {
        ULONG n = f->nlen[k] = strlen((char *)f->needle[k]), j;
        for (j = 0; j < n; j++)
            f->needle[k][j] = f->fold[f->needle[k][j]];
        if (!n)
            continue;
        for (j = 0; j < 256; j++) {
            ULONG i = n - 1;            /* the nearest place of this letter before the last */
            while (i > 0 && f->needle[k][i - 1] != f->fold[j])
                i--;
            f->skip[k][j] = n - i;
            if (f->fold[j] == f->needle[k][n - 1]) {
                f->after[k] = n - i;
                f->skip[k][j] = 0;
            }
        }
    }
}

/* Horspool, without regard to case */
static BOOL in_block(ZFind *f, const UBYTE *b, ULONG len)
{
    const UBYTE *fold = f->fold;
    int k;
    for (k = 0; k < f->nneedles; k++) {
        const UBYTE *nd = f->needle[k], *p, *end = b + len;
        const ULONG *sk = f->skip[k];
        ULONG n = f->nlen[k], s;
        if (!n || len < n)
            continue;
        p = b + n - 1;                  /* the last letter would be here */
        while (p < end) {
            if ((s = sk[*p])) {
                p += s;
                continue;
            }
            for (s = 1; s < n && fold[p[-(LONG)s]] == nd[n - 1 - s]; s++)
                ;
            if (s >= n)
                return TRUE;
            p += f->after[k];
        }
    }
    return FALSE;
}

/* 1 yes, 0 no, -1 cannot be read */
static int in_file(ZFind *f, const char *path)
{
    BPTR fh = Open((STRPTR)path, MODE_OLDFILE);
    ULONG keep = 0, over = 0;
    LONG n = 0;
    int k, r = 0;
    if (!fh)
        return -1;
    for (k = 0; k < f->nneedles; k++)
        if (f->nlen[k] > over + 1)
            over = f->nlen[k] - 1;
    while (!f->abort && (n = Read(fh, f->buf + keep, BUFSIZE - keep)) > 0) {
        ULONG have = keep + n;
        if (in_block(f, f->buf, have)) {
            r = 1;
            break;
        }
        /* a match can lie across two blocks */
        keep = have < over ? have : over;
        memmove(f->buf, f->buf + have - keep, keep);
    }
    if (n < 0)
        r = -1;
    Close(fh);
    return r;
}

/* ------------------------------------------------------------------ */
/* results and folders                                                 */

static void found(ZFind *f, const char *rel, const char *full, BOOL dir, ULONG size, ULONG prot,
                  const struct DateStamp *date, const char *comment)
{
    ULONG lr = strlen(rel) + 1, lf = strlen(full) + 1, lc = comment ? strlen(comment) + 1 : 1;
    ZFound *r = AllocVec(sizeof(ZFound) + lr + lf + lc, MEMF_ANY | MEMF_CLEAR);
    if (!r)
        return;
    r->rel = (char *)(r + 1);
    r->full = r->rel + lr;
    r->comment = r->full + lf;
    strcpy(r->rel, rel);
    strcpy(r->full, full);
    if (comment)
        strcpy(r->comment, comment);
    r->dir = dir;
    r->size = size;
    r->prot = prot;
    r->date = *date;
    ObtainSemaphore(&f->sem);
    AddTail((struct List *)&f->results, (struct Node *)r);
    ReleaseSemaphore(&f->sem);
}

static void queue(ZFind *f, const char *path, UWORD depth)
{
    struct FDir *d;
    if (depth > DEPTH_MAX || !(d = AllocVec(sizeof(*d) + strlen(path), MEMF_ANY)))
        return;
    d->depth = depth;
    strcpy(d->path, path);
    AddTail((struct List *)&f->dirs, (struct Node *)d);
}

/* FALSE: too long, the caller leaves it out */
static BOOL join(char *out, ULONG len, const char *dir, const char *name)
{
    ULONG n = strlen(dir);
    return (ULONG)snprintf(out, len, "%s%s%s", dir, n && dir[n - 1] != '/' && dir[n - 1] != ':' ? "/" : "", name) < len;
}

/* path below the root */
static const char *below(const char *root, const char *path)
{
    const char *r = path + strlen(root);
    while (*r == '/')
        r++;
    return r;
}

/* ------------------------------------------------------------------ */

static void find_local(ZFind *f)
{
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
    struct FDir *d;
    char full[ZPATH_MAX];
    if (!fib)
        return;
    queue(f, f->root, 0);
    while (!f->abort && (d = (struct FDir *)RemHead((struct List *)&f->dirs))) {
        BPTR l = Lock((STRPTR)d->path, SHARED_LOCK);
        if (l && Examine(l, fib) && fib->fib_DirEntryType > 0) {
            f->st.folders++;
            while (!f->abort && ExNext(l, fib)) {
                BOOL dir = fib->fib_DirEntryType > 0;
                int r;
                if (!join(full, sizeof(full), d->path, (char *)fib->fib_FileName)) {
                    f->st.unread++;
                    continue;
                }
                /* not into links: they can make loops */
                if (fib->fib_DirEntryType == ST_USERDIR)
                    queue(f, full, d->depth + 1);
                if (dir || !match_name(&f->name, (char *)fib->fib_FileName))
                    continue;
                f->st.files++;
                if ((r = in_file(f, full)) < 0)
                    f->st.unread++;
                else if (r)
                    found(f, below(f->root, full), full, FALSE, fib->fib_Size, fib->fib_Protection,
                          &fib->fib_Date, (char *)fib->fib_Comment);
            }
        }
        if (l)
            UnLock(l);
        FreeVec(d);
    }
    FreeDosObject(DOS_FIB, fib);
}

static void find_remote(ZFind *f)
{
    ZUrl u;
    ZRemote *r;
    struct FDir *d;
    char full[ZPATH_MAX], url[ZPATH_MAX];
    if (!url_parse(f->root, &u)) {
        xstrlcpy(f->st.error, "The address is not complete", sizeof(f->st.error));
        return;
    }
    if (!(r = rem_open(&u, f->st.error, sizeof(f->st.error))))
        return;
    f->st.error[0] = 0;
    queue(f, u.path, 0);
    while (!f->abort && (d = (struct FDir *)RemHead((struct List *)&f->dirs))) {
        ZListing l;
        ULONG i;
        listing_init(&l);
        if (!rem_list(r, d->path, &l)) {
            f->st.folders++;
            for (i = 0; i < l.count && !f->abort; i++) {
                ZEntry *e = l.ent[i];
                BOOL dir = e->dtype > 0;
                if (!strcmp((char *)e->name, ".") || !strcmp((char *)e->name, ".."))
                    continue;
                if (!join(full, sizeof(full), d->path, (char *)e->name)) {
                    f->st.unread++;
                    continue;
                }
                if (dir && !(e->flags & ZEF_LINK))
                    queue(f, full, d->depth + 1);
                if (!match_name(&f->name, (char *)e->name) || (dir && f->text[0]))
                    continue;
                if (f->text[0]) {
                    BPTR fh;
                    LONG err;
                    ULONG bytes = 0;
                    int y;
                    if (e->size > REMOTE_MAX) {
                        f->st.big++;
                        continue;
                    }
                    f->st.files++;
                    if (!(fh = Open((STRPTR)f->tmp, MODE_NEWFILE)))
                        break;
                    err = rem_get(r, full, fh, 0, NULL, &f->abort, &bytes);
                    Close(fh);
                    y = err ? -1 : in_file(f, f->tmp);
                    DeleteFile((STRPTR)f->tmp);
                    if (y < 0)
                        f->st.unread++;
                    if (y <= 0)
                        continue;
                }
                url_format(&r->url, full, url, sizeof(url));
                found(f, below(u.path, full), url, dir, dir ? 0 : e->size, e->prot, &e->date, NULL);
            }
        } else
            f->st.unread++;
        listing_free(&l);
        FreeVec(d);
        if (r->lost) {
            xstrlcpy(f->st.error, "The connection was lost", sizeof(f->st.error));
            break;
        }
    }
    rem_close(r);
}

static void find_archive(ZFind *f)
{
    char ap[ZPATH_MAX], inner[ZPATH_MAX], full[ZPATH_MAX];
    ZArc *a;
    struct xadFileInfo *fi;
    LONG err, n;
    if (!arc_split(f->root, ap, sizeof(ap), inner, sizeof(inner))) {
        xstrlcpy(ap, f->root, sizeof(ap));  /* the archive itself */
        inner[0] = 0;
    }
    if (!(a = arc_open(ap, &err))) {
        xstrlcpy(f->st.error, arc_error(err), sizeof(f->st.error));
        return;
    }
    n = strlen(inner);
    f->st.folders = 1;
    for (fi = arc_files(a); fi && !f->abort; fi = fi->xfi_Next) {
        char name[ZPATH_MAX];
        const char *rest;
        struct DateStamp ds;
        BOOL dir = (fi->xfi_Flags & XADFIF_DIRECTORY) != 0;
        LONG l;
        if (!fi->xfi_FileName)
            continue;
        xstrlcpy(name, (char *)fi->xfi_FileName, sizeof(name));
        l = strlen(name);
        while (l && name[l - 1] == '/')
            name[--l] = 0;
        if (n && (Strnicmp((STRPTR)name, (STRPTR)inner, n) || name[n] != '/'))
            continue;
        rest = name + (n ? n + 1 : 0);
        while (*rest == '/')
            rest++;
        if (!*rest || (dir && f->text[0]) || !match_name(&f->name, path_file(rest)))
            continue;
        if (f->text[0]) {
            int y;
            f->st.files++;
            y = arc_extract_entry(a, fi, f->tmp) ? -1 : in_file(f, f->tmp);
            SetProtection((STRPTR)f->tmp, 0);
            DeleteFile((STRPTR)f->tmp);
            if (y < 0)
                f->st.unread++;
            if (y <= 0)
                continue;
        }
        arc_date(fi, &ds);
        if (!join(full, sizeof(full), f->root, rest)) {
            f->st.unread++;
            continue;
        }
        found(f, rest, full, dir, dir ? 0 : fi->xfi_Size, fi->xfi_Protection, &ds,
              (char *)fi->xfi_Comment);
    }
    arc_close(a);
}

static ZFind *starting;             /* handed to the new process */

static void finder(void)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    ZFind *f = starting;
    starting = NULL;
    me->pr_WindowPtr = (APTR)-1;    /* no requesters */
    if (url_is_remote(f->root))
        find_remote(f);
    else if (f->st.archive)
        find_archive(f);
    else
        find_local(f);
    zssl_close();
    zsock_close();
    Forbid();
    f->finished = TRUE;             /* until the process is gone nobody looks */
}

/* ------------------------------------------------------------------ */
/* main task side                                                      */

ZFind *find_start(const char *root, BOOL archive, const char *name, const char *text)
{
    static ULONG serial;
    ZFind *f = AllocVec(sizeof(ZFind), MEMF_PUBLIC | MEMF_CLEAR);
    int i;
    if (!f)
        return NULL;
    if (!(f->buf = AllocVec(BUFSIZE, MEMF_PUBLIC))) {
        FreeVec(f);
        return NULL;
    }
    xstrlcpy(f->root, root, sizeof(f->root));
    xstrlcpy(f->text, text, sizeof(f->text));
    match_compile(&f->name, name);
    f->st.archive = archive;
    snprintf(f->tmp, sizeof(f->tmp), "T:zorro-find.%lu.%lx", (unsigned long)++serial,
             (unsigned long)FindTask(NULL));
    NewList((struct List *)&f->dirs);
    NewList((struct List *)&f->results);
    InitSemaphore(&f->sem);
    prepare(f);
    starting = f;
    if (!CreateNewProcTags(NP_Entry, (ULONG)finder, NP_Name, (ULONG)"Zorro Search",
                           NP_StackSize, 32768, NP_Priority, -1,
                           NP_Output, 0, NP_Input, 0,
                           NP_CloseOutput, FALSE, NP_CloseInput, FALSE, TAG_DONE)) {
        starting = NULL;
        FreeVec(f->buf);
        FreeVec(f);
        return NULL;
    }
    for (i = 0; starting && i < 100; i++)
        Delay(1);                   /* it takes its order at once */
    return f;
}

/* the next result (free it with FreeVec), NULL: none now */
ZFound *find_next(ZFind *f)
{
    ZFound *r;
    ObtainSemaphore(&f->sem);
    r = (ZFound *)RemHead((struct List *)&f->results);
    ReleaseSemaphore(&f->sem);
    return r;
}

const ZFindState *find_state(ZFind *f)
{
    return &f->st;
}

BOOL find_done(ZFind *f)
{
    return f->finished;
}

static void find_free(ZFind *f)
{
    struct Node *n;
    while ((n = RemHead((struct List *)&f->results)))
        FreeVec(n);
    while ((n = RemHead((struct List *)&f->dirs)))
        FreeVec(n);
    FreeVec(f->buf);
    FreeVec(f);
}

/* not wanted any more: it stops as soon as it can, and is freed then */
void find_end(ZFind *f)
{
    if (!f)
        return;
    f->abort = TRUE;
    f->next = orphans;
    orphans = f;
    find_reap(FALSE);
}

void find_reap(BOOL wait)
{
    ZFind **pp = &orphans, *f;
    while ((f = *pp)) {
        while (wait && !f->finished)
            Delay(5);
        if (f->finished) {
            *pp = f->next;
            find_free(f);
        } else
            pp = &f->next;
    }
}
