/*
 * Zorro - file operations: copy, move, delete in a worker process;
 * rename and new folder in place; the internal clipboard.
 *
 * One job runs at a time in its own process ("Zorro Worker"), so the
 * window stays responsive; the others wait for their turn (zwaiting). The worker writes its progress into the job
 * structure; the main task shows it in the status bar on every tick.
 * Conflicts and errors are asked about from the worker with EasyRequest
 * (an Intuition requester works from any process).
 *
 * Workbench icons travel with their objects: copying, moving, renaming
 * or deleting "Foo" also handles "Foo.info" when it exists.
 */
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <intuition/intuition.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/utility.h>
#include <proto/icon.h>
#include <workbench/workbench.h>
#include <stdarg.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#include "zorro.h"
#include "fileops.h"
#include "desktop.h"
#include "archive.h"
#include "net.h"
#include "xad/xad_inline.h"
#include <dos/dostags.h>

#define COPYBUF_BIG   (256 * 1024)
#define COPYBUF_SMALL (16 * 1024)

ZJob *zjob;                     /* the running job, or NULL */
ZJob *zwaiting;                 /* the ones after it, in their order */
int   zheld;                    /* why: 0 the user wants it, 1 the last one was stopped, 2 it left something out */
BOOL  zhold;                    /* paused: the running one stands still, and none is started.
                                 * Never set when there is no job at all */

/* ------------------------------------------------------------------ */
/* clipboard                                                           */

static char **clip;
static ULONG nclip;
static BOOL clipcut;

static void clip_clear(void)
{
    ULONG i;
    for (i = 0; i < nclip; i++)
        FreeVec(clip[i]);
    if (clip)
        FreeVec(clip);
    clip = NULL;
    nclip = 0;
}

ULONG clip_count(void)
{
    return nclip;
}

/* collect the full paths of the selected entries (or the cursor entry) */
static char **collect_selected(Pane *p, ULONG *count)
{
    ULONG c = pane_selected_count(p), i = 0;
    LONG k;
    char **v;
    ZEntry *cur = pane_cursor(p);

    if (!c && !cur) {
        *count = 0;
        return NULL;
    }
    if (!(v = AllocVec((c ? c : 1) * sizeof(char *), MEMF_ANY | MEMF_CLEAR)))
        return NULL;
    if (c) {
        for (k = 0; k < p->nrows && i < c; k++)
            if (p->rows[k]->sel && (v[i] = AllocVec(ZPATH_MAX, MEMF_ANY)))
                pane_entry_path(p, p->rows[k], v[i++], ZPATH_MAX);
    } else if ((v[0] = AllocVec(ZPATH_MAX, MEMF_ANY)))
        pane_entry_path(p, cur, v[i++], ZPATH_MAX);
    *count = i;
    return v;
}

static void free_paths(char **v, ULONG n)
{
    ULONG i;
    if (!v) return;
    for (i = 0; i < n; i++)
        if (v[i]) FreeVec(v[i]);
    FreeVec(v);
}

void clip_set(Pane *p, BOOL cut)
{
    char msg[64];
    clip_clear();
    clip = collect_selected(p, &nclip);
    clipcut = cut;
    if (zjob)
        zjob->fromclip = FALSE;         /* it will not empty this one at its end */
    {
        ZJob *j;
        for (j = zwaiting; j; j = j->next)
            j->fromclip = FALSE;
    }
    if (nclip) {
        snprintf(msg, sizeof(msg), "%u item%s %s to the clipboard",
                 nclip, nclip == 1 ? "" : "s", cut ? "cut" : "copied");
        gui_flash(msg);
    }
}

/* ------------------------------------------------------------------ */
/* the job                                                             */

static struct Task *mainTask;
static BYTE donesig = -1;

/* ---- undo: what was moved or renamed, to put it back ---------------- */

#define UNDO_STEPS 10

struct UPair {                  /* one Rename(from, to), or a move to another disk */
    struct UPair *next;
    char  *to;
    char   from[1];
};
struct UStep {
    struct UStep *next;
    struct UPair *pairs;
    ULONG  n;
    int    kind;
};
static struct UStep *usteps;    /* the last one first */
static BOOL ustale;             /* something else was done since, which cannot be undone */

static void pairs_free(struct UPair *u)
{
    struct UPair *next;
    for (; u; u = next) {
        next = u->next;
        FreeVec(u);
    }
}

static BOOL pair_add(struct UPair **head, const char *from, const char *to)
{
    ULONG a = strlen(from) + 1, b = strlen(to) + 1;
    struct UPair *u = AllocVec(sizeof(*u) + a + b, MEMF_ANY);
    if (!u)
        return FALSE;
    memcpy(u->from, from, a);
    u->to = memcpy(u->from + a, to, b);
    u->next = *head;
    *head = u;
    return TRUE;
}

/* takes the pairs */
static void undo_push(int kind, struct UPair *pairs, ULONG n)
{
    struct UStep *s, **pp;
    int k = 0;
    if (!pairs)
        return;
    if (!(s = AllocVec(sizeof(*s), MEMF_ANY))) {
        pairs_free(pairs);
        return;
    }
    s->pairs = pairs;
    s->n = n;
    s->kind = kind;
    s->next = usteps;
    usteps = s;
    for (pp = &usteps; (s = *pp); )
        if (++k > UNDO_STEPS) {
            *pp = s->next;
            pairs_free(s->pairs);
            FreeVec(s);
        } else
            pp = &s->next;
}

static struct UPair *ubatch;
static BOOL ubroken;

void undo_begin(void)
{
    pairs_free(ubatch);
    ubatch = NULL;
    ubroken = FALSE;
}

void undo_add(const char *from, const char *to)
{
    if (!ubroken && !pair_add(&ubatch, from, to))
        ubroken = TRUE;
}

void undo_end(BOOL ok, ULONG n)
{
    if (ok && !ubroken && ubatch) {
        undo_push(U_RENAME, ubatch, n);
        ustale = FALSE;
    } else {
        pairs_free(ubatch);
        if (ok)
            ustale = TRUE;
    }
    ubatch = NULL;
}

static void job_free(ZJob *j)
{
    if (!j) return;
    pairs_free(j->undo);
    free_paths(j->src, j->nsrc);
    free_paths(j->dsts, j->nsrc);
    FreeVec(j);
}

/* ---- worker side --------------------------------------------------- */

static LONG ask(ZJob *j, const char *title, const char *gadgets, const char *fmt, ...)
    __attribute__((format(printf, 4, 5)));

static LONG ask(ZJob *j, const char *title, const char *gadgets, const char *fmt, ...)
{
    struct EasyStruct es = { sizeof(struct EasyStruct), 0, (STRPTR)title, (STRPTR)"%s", (STRPTR)gadgets };
    char text[ZPATH_MAX + 128];
    va_list ap;
    if (j->abort)
        return 0;
    va_start(ap, fmt);
    vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);
    return gui_easy(j->win, &es, NULL, (ULONG)text);
}

/* one of the things to do was left out: a move keeps its original then */
static BOOL skipped(ZJob *j)
{
    j->left++;
    return TRUE;
}

/* report an error with its text; returns FALSE if the user wants to stop */
static BOOL report_text(ZJob *j, const char *what, const char *path, const char *why)
{
    ULONG l = strlen(path);
    if (j->abort)
        return FALSE;
    /* the end of a long path, or the buttons would be off the screen */
    if (ask(j, "Zorro", "Skip|Cancel", "%s\n\"%s%s\"\n\n%s", what, l > 64 ? "..." : "",
            l > 64 ? path + l - 60 : path, why) == 1)
        return skipped(j);
    j->abort = TRUE;
    return FALSE;
}

/* the same for a DOS error */
static BOOL report(ZJob *j, LONG err, const char *what, const char *path)
{
    char f[96];
    Fault(err, NULL, f, sizeof(f));
    return report_text(j, what, path, f);
}

/* 1/50 s, 64 parts of each, since the first time it was asked */
static ULONG pace_now(void)
{
    static LONG day = -1;
    struct DateStamp ds;
    DateStamp(&ds);
    if (day < 0)
        day = ds.ds_Days;
    return (((ds.ds_Days - day) * 1440 + ds.ds_Minute) * 3000 + ds.ds_Tick) << 6;
}

/* between two steps of the work: here it stands still while it is paused */
static void breathe(ZJob *j)
{
    while (zhold && !j->abort) {
        j->still = TRUE;
        Delay(5);
    }
    j->still = FALSE;
    j->moved = pace_now();
}

/* n bytes more went over the network, for this task: wait until they may have,
 * with the speed limit */
void net_pace(ULONG n)
{
    ZJob *j = zjob;
    ULONG limit = zprefs.netlimit, now;
    if (!j || j->task != FindTask(NULL))
        return;                         /* a picture to look at, a search: as fast as it goes */
    breathe(j);
    if (!limit)
        return;
    now = pace_now();
    /* late by more than half a second: that is not made up for */
    if ((LONG)(now - j->due) > 25 << 6 || (LONG)(j->due - now) > 3600L * 50 << 6)
        j->due = now;
    j->due += n * (50 << 6 >> 7) / (limit << 10 >> 7);
    while (!j->abort && !zhold && zprefs.netlimit == limit && (LONG)(j->due - (now = pace_now())) >= 1 << 6) {
        ULONG t = (j->due - now) >> 6;
        Delay(t > 10 ? 10 : t);
    }
}

BOOL net_stopping(void)
{
    return zjob && zjob->task == FindTask(NULL) && zjob->abort;
}

ULONG net_chunk(ULONG most)
{
    ULONG n = zprefs.netlimit << 8;     /* a quarter of a second */
    if (!n || !zjob || zjob->task != FindTask(NULL) || n >= most)
        return most;
    return n < 2048 ? 2048 : n;
}

static void set_current(ZJob *j, const char *path)
{
    breathe(j);
    xstrlcpy(j->current, path_file(path), sizeof(j->current));
}

/* Folders are walked with one path in one buffer of ZPATH_MAX, made longer
 * on the way down and cut again on the way up: a buffer for each level
 * would need more stack than there is. FALSE: it does not fit, and a path
 * that was cut short would name something else. */
static BOOL down(char *path, const char *name, ULONG max)
{
    ULONG n = strlen(path), k = strlen(name);
    if (n + k + 2 > max)
        return FALSE;
    if (n && path[n - 1] != ':' && path[n - 1] != '/')
        path[n++] = '/';
    memcpy(path + n, name, k + 1);
    return TRUE;
}

#define DOS_PATH 256            /* AmigaDOS takes no more, with the 0 */
#define path_down(path, name) down(path, name, DOS_PATH)

#define DEPTH_MAX 64

static BOOL too_long(ZJob *j, const char *path, const char *name)
{
    char t[ZNAME_MAX + 40];
    snprintf(t, sizeof(t), "The path to \"%.100s\" is too long.", name);
    return report_text(j, "Cannot go on in", path, t);
}

/* do two paths name the same file or folder? */
static BOOL same_object(const char *a, const char *b)
{
    BPTR la = Lock((STRPTR)a, SHARED_LOCK), lb = Lock((STRPTR)b, SHARED_LOCK);
    BOOL same = la && lb && SameLock(la, lb) == LOCK_SAME;
    if (la) UnLock(la);
    if (lb) UnLock(lb);
    return same;
}

/* is path the folder dir, or somewhere in it? (by locks: the same place
 * can have several names) */
static BOOL inside_of(const char *path, const char *dir)
{
    BPTR cur = Lock((STRPTR)path, SHARED_LOCK), d = Lock((STRPTR)dir, SHARED_LOCK), up;
    BOOL in = FALSE;
    while (d && cur) {
        if (SameLock(cur, d) == LOCK_SAME) {
            in = TRUE;
            break;
        }
        up = ParentDir(cur);
        UnLock(cur);
        cur = up;
    }
    if (cur) UnLock(cur);
    if (d) UnLock(d);
    return in;
}

/* the folder src, locked by l, is reached through a link (or may be, when
 * nothing is known of it): its real path, to be freed, else NULL. The files
 * are asked for with that, because the RAM disk does not find them through
 * a soft link. loop: the link is in the folder it points to */
static char *link_target(char *src, BPTR l, struct FileInfoBlock *known, BOOL *loop)
{
    char *real;
    *loop = FALSE;
    if (known && known->fib_DirEntryType != ST_SOFTLINK && known->fib_DirEntryType != ST_LINKDIR)
        return NULL;
    if (!(real = AllocVec(ZPATH_MAX, MEMF_ANY)))
        return NULL;
    if (!NameFromLock(l, (STRPTR)real, ZPATH_MAX)) {
        FreeVec(real);
        return NULL;
    }
    if (known) {
        /* the folder the link is in, not what it points to */
        char *cut = (char *)PathPart((STRPTR)src), c = *cut;
        *cut = 0;
        *loop = inside_of(src, real);
        *cut = c;
    }
    return real;
}

/* the local name of something that comes from a server or an archive: no
 * character that means a drive or another folder to AmigaDOS */
static void local_name(const char *name, char *out, ULONG len)
{
    const char *b = strrchr(name, '/');
    xstrlcpy(out, b ? b + 1 : name, len);
    for (; *out; out++)
        if (*out == ':')
            *out = '_';
}

/* the archive a virtual path ("Work:a.lha/x/y") points into; opened once
 * per job. inner receives the path inside the archive. */
static ZArc *job_arc(ZJob *j, const char *path, char *inner, ULONG ilen)
{
    char ap[ZPATH_MAX];
    LONG err;
    BPTR l;
    if (url_is_remote(path))
        return NULL;
    if ((l = Lock((STRPTR)path, SHARED_LOCK))) {
        UnLock(l);
        return NULL;                    /* a real file or folder */
    }
    if (!arc_split(path, ap, sizeof(ap), inner, ilen))
        return NULL;
    if (j->arc && !Stricmp((STRPTR)j->arc->path, (STRPTR)ap))
        return j->arc;
    if (j->arc)
        arc_close(j->arc);
    j->arc = arc_open(ap, &err);
    return j->arc;
}

static BOOL may_replace(ZJob *j, const char *dst);

/* ---- servers ------------------------------------------------------ */

/* the job's connection to the server of url; rpath gets the remote path */
static ZRemote *job_ftp(ZJob *j, const char *url, char *rpath, ULONG rlen)
{
    ZUrl u;
    char err[160];
    if (!url_parse(url, &u))
        return NULL;
    xstrlcpy(rpath, u.path, rlen);
    if (rem_same(j->rem, &u))
        return j->rem;
    if (j->rem)
        rem_close(j->rem);
    if (!(j->rem = rem_open(&u, err, sizeof(err))))
        ask(j, "Zorro", "OK", "Cannot connect to \"%s\":\n%s", u.host, err);
    return j->rem;
}

/* the same for a server's path, "/" is its root */
#define remote_down(path, name) down(path, name, ZPATH_MAX)

/* After something failed on server f. TRUE: the connection had broken, and there
 * is a new one: do it again. It is tried seven times in about a minute, then the
 * user is asked; from the start again when something got through in between. */
static BOOL again(ZJob *j, ZRemote *f)
{
    static const UBYTE waits[] = { 0, 1, 2, 5, 10, 20, 30 };
    char err[160];
    if (!f->lost)
        return FALSE;
    xstrlcpy(err, f->error, sizeof(err));
    if (j->bytes_done > j->best || j->files_done > j->bestf) {
        j->best = j->bytes_done;
        j->bestf = j->files_done;
        j->tries = 0;
    }
    while (!j->abort) {
        if (j->tries < (int)sizeof(waits)) {
            ULONG t = waits[j->tries++] * 5;
            j->broken = TRUE;
            while (t-- && !j->abort)
                Delay(10);
            breathe(j);
            if (!j->abort && rem_reopen(f, err, sizeof(err))) {
                j->broken = FALSE;
                j->again++;
                return TRUE;
            }
            continue;
        }
        j->broken = FALSE;
        if (ask(j, "Zorro", "Try Again|Cancel", "The connection to \"%s\" was lost,\n"
                "and a new one does not come about:\n\n%s", f->url.host, err) != 1)
            j->abort = TRUE;
        j->tries = 0;
    }
    j->broken = FALSE;
    return FALSE;
}

/* something asked of server f (by job j), again if the connection breaks. When a
 * new one breaks at the same thing five times, it is that thing which the server
 * cannot do: an error like another */
#define NET(ok) ({ BOOL ok_; int n_ = 0; while (!(ok_ = (ok)) && again(j, f) && ++n_ < 5) ; ok_; })

/* The same for a question whether something is there. Some servers hang up when
 * it is not (the one of impacket): three times in a row means no, and when a
 * server did that once, two times */
static BOOL hangs_up(ZJob *j, ZRemote *f, int *n)
{
    if (!again(j, f))
        return TRUE;
    if (++*n < (j->hangs ? 2 : 3))
        return FALSE;
    return j->hangs = TRUE;
}
#define ASK(ok) ({ BOOL ok_; int n_ = 0; while (!(ok_ = (ok)) && !hangs_up(j, f, &n_)) ; ok_; })

static BOOL is_dir(ZJob *j, ZRemote *f, const char *path)
{
    return ASK(rem_isdir(f, path));
}

/* is e certainly a folder (1), certainly a file (0), or a link (-1)? */
static int entry_dir(const ZEntry *e)
{
    return e->flags & ZEF_LINK ? -1 : e->dtype > 0;
}

/* dir: what is known about rpath, as entry_dir() says */
static void scan_remote(ZJob *j, ZRemote *f, char *rpath, int dir, int depth)
{
    ZListing l;
    ULONG i, n = strlen(rpath);
    if (depth > DEPTH_MAX || j->abort)
        return;
    breathe(j);
    if (dir < 0)
        dir = is_dir(j, f, rpath);
    j->total_files++;
    if (!dir) {
        ULONG sz;
        if (ASK(rem_size(f, rpath, &sz)))
            j->total_bytes += sz;
        return;
    }
    listing_init(&l);
    if (NET(!rem_list(f, rpath, &l)))
        for (i = 0; i < l.count && !j->abort; i++) {
            ZEntry *e = l.ent[i];
            if (entry_dir(e)) {
                if (remote_down(rpath, e->name))
                    scan_remote(j, f, rpath, entry_dir(e), depth + 1);
                rpath[n] = 0;
            } else {
                j->total_files++;
                j->total_bytes += e->size;
            }
        }
    listing_free(&l);
}

#define NO_SIZE 0xFFFFFFFFUL
#define GO_ON   (256UL << 10)   /* a file this big is gone on with, after the connection broke */

/* size: of the file, as its folder's listing says; else NO_SIZE */
static BOOL download(ZJob *j, ZRemote *f, char *rpath, char *dst, int dir, ULONG size, int depth)
{
    BPTR fh, l;
    LONG err, date;
    ULONG rn = strlen(rpath), dn = strlen(dst);
    char name[ZNAME_MAX];
    BOOL ok = TRUE;

    if (j->abort)
        return FALSE;
    set_current(j, rpath);
    if (depth > DEPTH_MAX)
        return report(j, ERROR_TOO_MANY_LEVELS, "Cannot read", rpath);
    local_name(rpath, name, sizeof(name));
    if (!name[0])
        xstrlcpy(name, f->url.host, sizeof(name));      /* the whole server */
    if (!path_down(dst, name))
        return too_long(j, dst, name);
    if (dir < 0)
        dir = is_dir(j, f, rpath);
    if (j->abort)
        goto stop;
    if (dir) {
        ZListing ls;
        ULONG i;
        if ((l = CreateDir((STRPTR)dst)))
            UnLock(l);
        else if (IoErr() != ERROR_OBJECT_EXISTS) {
            ok = report(j, IoErr(), "Cannot create", dst);
            goto out;
        }
        j->files_done++;
        listing_init(&ls);
        if (!NET(!rem_list(f, rpath, &ls)))
            ok = report_text(j, "Cannot read", rpath, f->error);
        for (i = 0; i < ls.count && ok && !j->abort; i++) {
            if (remote_down(rpath, ls.ent[i]->name))
                ok = download(j, f, rpath, dst, entry_dir(ls.ent[i]), ls.ent[i]->size, depth + 1);
            else
                ok = too_long(j, rpath, ls.ent[i]->name);
            rpath[rn] = 0;
        }
        listing_free(&ls);
        goto out;
    }
    if ((l = Lock((STRPTR)dst, SHARED_LOCK))) {
        UnLock(l);
        if (!may_replace(j, dst)) {
            j->files_done++;
            ok = !j->abort && skipped(j);
            goto out;
        }
        SetProtection((STRPTR)dst, 0);
    }
    if (!(fh = Open((STRPTR)dst, MODE_NEWFILE))) {
        ok = report(j, IoErr(), "Cannot create", dst);
        goto out;
    }
    {
        ULONG base = j->bytes_done, from = 0;
        char was[80], is[80];
        BOOL known = size >= GO_ON && ASK(rem_stamp(f, rpath, was, sizeof(was)));
        if (known)
            size = strtoul(was, NULL, 10);
        for (;;) {
            BOOL cut;
            err = rem_get(f, rpath, fh, from, &date, &j->abort, &j->bytes_done);
            /* An end that came too early, which the server calls a good one: what
             * was under way was lost (unless the file is shorter now) */
            if (!err && !j->abort && size != NO_SIZE) {
                ULONG now;
                ULONG conn = j->again;
                LONG n = Seek(fh, 0, OFFSET_CURRENT);
                /* (no answer, because that connection broke too: not good either) */
                if (n >= 0 && (ULONG)n < size && (ASK(rem_size(f, rpath, &now)) ? (ULONG)n < now : j->abort || j->again != conn)) {
                    err = ERROR_WRITE_PROTECTED;
                    xstrlcpy(f->error, "The file ended early", sizeof(f->error));
                    f->lost = TRUE;
                }
            }
            if (!err || j->abort)
                break;
            cut = f->lost && err != ERROR_DISK_FULL;
            if (!(cut ? again(j, f) : from && err == ERROR_SEEK_ERROR))
                break;
            /* what is here already is the start of the file, if that is still
             * the same one on the server */
            from = 0;
            if (cut && known && ASK(rem_stamp(f, rpath, is, sizeof(is))) && !strcmp(was, is)) {
                LONG n = Seek(fh, 0, OFFSET_CURRENT);
                if (n > 0)
                    from = n;
            }
            if (!from) {
                Close(fh);
                if (!(fh = Open((STRPTR)dst, MODE_NEWFILE))) {
                    err = IoErr();
                    DeleteFile((STRPTR)dst);
                    ok = report(j, err, "Cannot create", dst);
                    goto out;
                }
            }
            j->bytes_done = base + from;
        }
    }
    if (!Close(fh) && !err)
        err = IoErr();                  /* the last of it did not fit */
    if (!err && date > 0) {
        struct DateStamp ds;
        ds.ds_Days = date / 86400;
        ds.ds_Minute = date % 86400 / 60;
        ds.ds_Tick = date % 60 * TICKS_PER_SECOND;
        SetFileDate((STRPTR)dst, &ds);
    }
    j->files_done++;
    if (err) {
        DeleteFile((STRPTR)dst);
        ok = report_text(j, "Cannot download", rpath, f->error);
    }
    goto out;
stop:
    ok = FALSE;
out:
    dst[dn] = 0;
    return ok;
}

/* known: what the folder's listing says about src, or NULL */
static BOOL upload(ZJob *j, ZRemote *f, char *src, char *rdir, struct FileInfoBlock *known, int depth)
{
    struct FileInfoBlock *fib = known;
    ULONG sn = strlen(src), rn = strlen(rdir), osz;
    const char *name;
    BPTR l = 0, fh;
    BOOL ok = TRUE;
    LONG date;

    if (j->abort)
        return FALSE;
    set_current(j, src);
    if (depth > DEPTH_MAX)
        return report(j, ERROR_TOO_MANY_LEVELS, "Cannot read", src);
    if (!known || known->fib_DirEntryType >= 0 || known->fib_DirEntryType == ST_LINKFILE) {
        if (!(fib = AllocDosObject(DOS_FIB, NULL)))
            return report(j, ERROR_NO_FREE_STORE, "Cannot read", src);
        if (!(l = Lock((STRPTR)src, SHARED_LOCK)) || !Examine(l, fib)) {
            ok = report(j, IoErr(), "Cannot read", src);
            goto out;
        }
    }
    name = path_file(src);
    if (!*name)
        name = (char *)fib->fib_FileName;               /* a whole volume */
    if (!remote_down(rdir, name)) {
        ok = too_long(j, rdir, name);
        goto out;
    }
    if (fib->fib_DirEntryType > 0) {
        LONG e;
        if (!NET(rem_mkdir(f, rdir)) && !is_dir(j, f, rdir)) {       /* fine if it exists */
            ok = report_text(j, "Cannot create folder", rdir, f->error);
            goto out;
        }
        j->files_done++;
        while (ok && !j->abort) {
            if (!ExNext(l, fib)) {
                if ((e = IoErr()) && e != ERROR_NO_MORE_ENTRIES)
                    ok = report(j, e, "Cannot read", src);
                break;
            }
            if (path_down(src, (char *)fib->fib_FileName))
                ok = upload(j, f, src, rdir, fib, depth + 1);
            else
                ok = too_long(j, src, (char *)fib->fib_FileName);
            src[sn] = 0;
        }
        goto out;
    }
    date = fib->fib_Date.ds_Days * 86400 + fib->fib_Date.ds_Minute * 60 + fib->fib_Date.ds_Tick / TICKS_PER_SECOND;
    if (j->policy != POL_REPLACE_ALL && ASK(rem_size(f, rdir, &osz)) && !may_replace(j, rdir)) {
        j->files_done++;
        ok = !j->abort && skipped(j);
        goto out;
    }
    if (!(fh = Open((STRPTR)src, MODE_OLDFILE))) {
        ok = report(j, IoErr(), "Cannot open", src);
        goto out;
    }
    {
        ULONG base = j->bytes_done;
        LONG err;
        BOOL half;
        /* (always from its start: what of it got there cannot be told for sure) */
        for (;;) {
            err = rem_put(f, rdir, fh, date, &j->abort, &j->bytes_done);
            /* FTP has no other way to say that it ends than to hang up, and the
             * server cannot tell a broken connection from that */
            if (!err && f->ftp && !j->abort && (fib->fib_Size >= GO_ON || j->again)
                && ASK(rem_size(f, rdir, &osz)) && osz < (ULONG)fib->fib_Size) {
                err = ERROR_WRITE_PROTECTED;
                xstrlcpy(f->error, "Not all of it arrived", sizeof(f->error));
                f->lost = TRUE;
            }
            if (!err || j->abort || !again(j, f))
                break;
            j->bytes_done = base;
            if (Seek(fh, 0, OFFSET_BEGINNING) < 0)
                break;
        }
        half = err && j->bytes_done > base;
        /* Stopped: FTP cannot go on with its connection then, and needs another
         * one for this. Not when the server is silent */
        if (half && f->lost && (!j->abort || j->broken || (LONG)(pace_now() - j->moved) > 3 * 50 << 6 || !rem_reopen(f, f->error, sizeof(f->error))))
            half = FALSE;
        if (err)
            ok = report_text(j, "Cannot upload", src, f->error);
        if (half)
            rem_delete(f, rdir);        /* no half copies */
    }
    Close(fh);
    j->files_done++;
out:
    rdir[rn] = 0;
    if (l) UnLock(l);
    if (fib && fib != known) FreeDosObject(DOS_FIB, fib);
    return ok;
}

static BOOL delete_remote(ZJob *j, ZRemote *f, char *rpath, int dir, int depth)
{
    ULONG n = strlen(rpath), left = j->left, conn = j->again, sz;
    BOOL ok = TRUE;
    if (j->abort)
        return FALSE;
    set_current(j, rpath);
    if (depth > DEPTH_MAX)
        return report(j, ERROR_TOO_MANY_LEVELS, "Cannot delete", rpath);
    /* A link to a folder goes, never what is in that folder: only what is
     * a folder for certain, or will not go as a file, is emptied */
    if (dir <= 0) {
        BOOL gone = NET(rem_delete(f, rpath)), link;
        /* SMB says yes for a folder with something in it, and leaves it */
        if (gone && dir < 0 && f->smb && is_dir(j, f, rpath))
            gone = FALSE;
        /* it went, and the connection before the answer came */
        if (!gone && conn != j->again && !is_dir(j, f, rpath) && !ASK(rem_size(f, rpath, &sz)) && !f->lost && !j->abort)
            gone = TRUE;
        if (gone) {
            j->files_done++;
            return TRUE;
        }
        if (depth || !is_dir(j, f, rpath))
            return report_text(j, "Cannot delete", rpath, f->error);
        do
            link = rem_islink(f, rpath);
        while (!link && again(j, f));
        if (link || f->lost)            /* (not known is as good as yes) */
            return report_text(j, "Cannot delete", rpath, f->error);
    }
    {
        ZListing ls;
        ULONG i;
        listing_init(&ls);
        if (!NET(!rem_list(f, rpath, &ls)))
            ok = report_text(j, "Cannot read", rpath, f->error);
        for (i = 0; i < ls.count; i++)
            if (entry_dir(ls.ent[i]) == 1) {
                if (!NET(rem_mark_links(f, rpath, &ls))) {
                    /* what a link leads to must not be emptied: leave all of it */
                    ok = report_text(j, "Cannot read", rpath, f->error);
                    listing_free(&ls);
                    return ok;
                }
                break;
            }
        for (i = 0; i < ls.count && ok && !j->abort; i++) {
            if (remote_down(rpath, ls.ent[i]->name))
                ok = delete_remote(j, f, rpath, entry_dir(ls.ent[i]), depth + 1);
            else
                ok = too_long(j, rpath, ls.ent[i]->name);
            rpath[n] = 0;
        }
        listing_free(&ls);
    }
    if (!ok || j->abort || j->left != left)
        return ok;                      /* something in it stays, so it does too */
    conn = j->again;
    if (!NET(rem_rmdir(f, rpath)) && (conn == j->again || is_dir(j, f, rpath) || j->abort))
        return report_text(j, "Cannot delete", rpath, f->error);
    j->files_done++;
    return TRUE;
}

/* copy one source, to or from a server; FALSE if neither end is remote */
static BOOL remote_copy(ZJob *j, char *src, char *dst, BOOL *ok)
{
    char rp[ZPATH_MAX];
    ZRemote *f;
    BOOL rs = url_is_remote(src), rdst = url_is_remote(dst);
    if (!rs && !rdst)
        return FALSE;
    *ok = FALSE;
    if (rs && rdst) {
        ask(j, "Zorro", "OK", "Copying between two servers is not supported.\nCopy to a local folder first.");
        j->abort = TRUE;
    } else if (!(f = job_ftp(j, rs ? src : dst, rp, sizeof(rp))))
        j->abort = TRUE;
    else if (rs)
        *ok = download(j, f, rp, dst, -1, NO_SIZE, 0);
    else
        *ok = upload(j, f, src, rp, NULL, 0);
    return TRUE;
}

static BOOL in_tree(const char *name, const char *inner, LONG n)
{
    return n == 0 || (!Strnicmp((STRPTR)name, (STRPTR)inner, n) && (name[n] == 0 || name[n] == '/'));
}

/* count files and bytes below a path (for the progress percentage) */
static void scan_dir(ZJob *j, char *path, struct FileInfoBlock *known, int depth)
{
    struct FileInfoBlock *fib;
    char *real = NULL;
    BOOL loop = FALSE;
    ULONG n;
    BPTR l;

    breathe(j);
    j->total_files++;
    if (j->op == OP_DELETE && known && known->fib_DirEntryType != ST_USERDIR)
        return;                         /* only the link goes */
    if (depth > DEPTH_MAX || !(fib = AllocDosObject(DOS_FIB, NULL)))
        return;
    if ((l = Lock((STRPTR)path, SHARED_LOCK))) {
        if (Examine(l, fib)) {
            if (fib->fib_DirEntryType > 0) {
                if ((real = link_target(path, l, known, &loop)))
                    path = real;
                n = strlen(path);
                while (!j->abort && !loop && ExNext(l, fib))
                    if (fib->fib_DirEntryType > 0) {
                        if (path_down(path, (char *)fib->fib_FileName))
                            scan_dir(j, path, fib, depth + 1);
                        path[n] = 0;
                    } else {
                        j->total_files++;
                        j->total_bytes += fib->fib_Size;
                    }
            } else
                j->total_bytes += fib->fib_Size;
        }
        UnLock(l);
    }
    if (real)
        FreeVec(real);
    FreeDosObject(DOS_FIB, fib);
}

/* path: a buffer of ZPATH_MAX */
static void scan(ZJob *j, char *path)
{
    char inner[ZPATH_MAX];
    ZArc *a;

    if (url_is_remote(path)) {
        ZRemote *f = job_ftp(j, path, inner, sizeof(inner));
        if (f)
            scan_remote(j, f, inner, -1, 0);
        else
            j->abort = TRUE;
    } else if ((a = job_arc(j, path, inner, sizeof(inner)))) {
        struct xadFileInfo *fi;
        LONG n = strlen(inner);
        for (fi = arc_files(a); fi; fi = fi->xfi_Next)
            if (fi->xfi_FileName && in_tree((char *)fi->xfi_FileName, inner, n)) {
                j->total_files++;
                if (!(fi->xfi_Flags & XADFIF_DIRECTORY))
                    j->total_bytes += fi->xfi_Size;
            }
    } else
        scan_dir(j, path, NULL, 0);
}

static void copy_attrs(const char *dst, struct FileInfoBlock *fib)
{
    /* a new file has no bits set: nothing to write then */
    if (fib->fib_DirEntryType > 0 || (fib->fib_Protection & ~FIBF_ARCHIVE))
        SetProtection((STRPTR)dst, fib->fib_Protection & ~FIBF_ARCHIVE);
    SetFileDate((STRPTR)dst, &fib->fib_Date);
    if (fib->fib_Comment[0])
        SetComment((STRPTR)dst, fib->fib_Comment);
}

/* resolve a conflict with an existing destination file:
 * TRUE = go on and overwrite, FALSE = skip this one */
static BOOL may_replace(ZJob *j, const char *dst)
{
    LONG r;
    if (j->policy == POL_REPLACE_ALL) return TRUE;
    if (j->policy == POL_SKIP_ALL) return FALSE;
    r = ask(j, "Zorro - File exists", "Replace|Replace All|Skip|Skip All|Cancel",
            "\"%s\" already exists in the destination.\nReplace it?", path_file(dst));
    switch (r) {
    case 1: return TRUE;
    case 2: j->policy = POL_REPLACE_ALL; return TRUE;
    case 3: return FALSE;
    case 4: j->policy = POL_SKIP_ALL; return FALSE;
    default: j->abort = TRUE; return FALSE;
    }
}

static BOOL copy_file(ZJob *j, const char *src, const char *dst, struct FileInfoBlock *fib)
{
    BPTR in, out;
    LONG n = 0, err = 0;
    ULONG got = 0;
    BPTR l;

    /* (nothing can be in a folder that was just made; every question less
     * counts: RAM: looks through all the names for each) */
    if (!j->fresh && (l = Lock((STRPTR)dst, SHARED_LOCK))) {
        UnLock(l);
        if (same_object(src, dst))
            return report_text(j, "Cannot copy", src, "It would be copied onto itself.");
        if (!may_replace(j, dst)) {
            j->files_done++;
            j->bytes_done += fib->fib_Size;
            return !j->abort && skipped(j);
        }
        SetProtection((STRPTR)dst, 0);      /* allow overwriting protected files */
    }
    if (!(in = Open((STRPTR)src, MODE_OLDFILE)))
        return report(j, IoErr(), "Cannot open", src);
    if (!(out = Open((STRPTR)dst, MODE_NEWFILE))) {
        err = IoErr();
        Close(in);
        return report(j, err, "Cannot create", dst);
    }
    while (!j->abort && (n = Read(in, j->buf, j->bufsize)) > 0) {
        if (Write(out, j->buf, n) != n) {
            err = IoErr();
            break;
        }
        j->bytes_done += n;
        breathe(j);
        got += n;
        if (n < (LONG)j->bufsize && got == (ULONG)fib->fib_Size)
            break;                          /* all of it: no read for the end */
    }
    if (n < 0)
        err = IoErr();
    Close(in);
    if (!Close(out) && !err)
        err = IoErr();                      /* the last of it did not fit */
    if (err || j->abort) {
        DeleteFile((STRPTR)dst);           /* no half copies */
        if (err)
            return report(j, err, "Copy failed", src);
        return FALSE;
    }
    copy_attrs(dst, fib);
    j->files_done++;
    return TRUE;
}

static BOOL copy_tree(ZJob *j, char *src, char *dst, struct FileInfoBlock *known, int depth);

/* the folder src, which l is a lock of, becomes the folder dst */
static BOOL copy_dir(ZJob *j, char *src, char *dst, BPTR l, struct FileInfoBlock *fib, int depth)
{
    struct FileInfoBlock *f2;
    ULONG n = strlen(src);
    BPTR nd;
    BOOL ok = TRUE, fresh = j->fresh;

    j->fresh = FALSE;
    if ((nd = CreateDir((STRPTR)dst))) {
        UnLock(nd);
        j->fresh = TRUE;
    }
    else if (IoErr() != ERROR_OBJECT_EXISTS)
        return report(j, IoErr(), "Cannot create folder", dst);

    if (!(f2 = AllocDosObject(DOS_FIB, NULL))) {
        j->fresh = fresh;
        return report(j, ERROR_NO_FREE_STORE, "Cannot read", src);
    }
    if (Examine(l, f2))
        while (ok && !j->abort) {
            if (!ExNext(l, f2)) {
                LONG e = IoErr();
                /* never take a folder that was read in part for all of it */
                if (e && e != ERROR_NO_MORE_ENTRIES)
                    ok = report(j, e, "Cannot read", src);
                break;
            }
            if (path_down(src, (char *)f2->fib_FileName))
                ok = copy_tree(j, src, dst, f2, depth + 1);
            else
                ok = too_long(j, src, (char *)f2->fib_FileName);
            src[n] = 0;
        }
    else
        ok = report(j, IoErr(), "Cannot read", src);
    FreeDosObject(DOS_FIB, f2);
    j->fresh = fresh;
    copy_attrs(dst, fib);
    j->files_done++;
    return ok && !j->abort;
}

/* where an entry of an archive goes: always below dir. "a//b" and "/b" go
 * up a folder in AmigaDOS and "x:b" to another drive; FALSE: too long */
static BOOL arc_out_path(char *out, const char *dir, const char *name)
{
    ULONG n = xstrlcpy(out, dir, ZPATH_MAX);
    if (n && out[n - 1] != ':' && out[n - 1] != '/' && n < ZPATH_MAX - 1)
        out[n++] = '/';
    for (; *name; name++) {
        if (*name == '/' && (out[n - 1] == '/' || out[n - 1] == ':'))
            continue;
        if (n >= ZPATH_MAX - 1)
            return FALSE;
        out[n++] = *name == ':' ? '_' : *name;
    }
    out[n] = 0;
    return TRUE;
}

/* extract 'inner' (a file, a folder, or "" = everything) into dstdir */
static BOOL extract_tree(ZJob *j, ZArc *a, const char *inner, const char *dstdir)
{
    struct xadFileInfo *fi;
    LONG n = strlen(inner), plen = 0, i;
    char out[ZPATH_MAX];
    BPTR l;

    for (i = 0; i < n; i++)
        if (inner[i] == '/')
            plen = i + 1;                       /* keep the last component */
    for (fi = arc_files(a); fi && !j->abort; fi = fi->xfi_Next) {
        const char *name = (const char *)fi->xfi_FileName;
        LONG e;
        if (!name || !in_tree(name, inner, n))
            continue;
        set_current(j, name);
        if (!arc_out_path(out, dstdir, name + plen)) {
            if (!too_long(j, dstdir, path_file(name)))
                return FALSE;
            continue;
        }
        if (fi->xfi_Flags & XADFIF_DIRECTORY) {
            /* create the folder and its parents */
            char *s;
            for (s = out; *s; s++)
                if (*s == '/') {
                    *s = 0;
                    if ((l = CreateDir((STRPTR)out))) UnLock(l);
                    *s = '/';
                }
            if ((l = CreateDir((STRPTR)out))) UnLock(l);
            j->files_done++;
            continue;
        }
        if ((l = Lock((STRPTR)out, SHARED_LOCK))) {
            UnLock(l);
            if (!may_replace(j, out)) {
                j->files_done++;
                j->bytes_done += fi->xfi_Size;
                skipped(j);
                continue;
            }
            SetProtection((STRPTR)out, 0);
        }
        if ((e = arc_extract_entry(a, fi, out))) {
            if (j->abort)
                return FALSE;
            if (!report_text(j, "Cannot extract", name, arc_error(e)))
                return FALSE;
        }
        j->files_done++;
        j->bytes_done += fi->xfi_Size;
    }
    return !j->abort;
}

/* Copy src into the folder dst (both buffers of ZPATH_MAX). known: what
 * the listing of src's folder says about it, or NULL; that saves a lock
 * and a look at every single file */
static BOOL copy_tree(ZJob *j, char *src, char *dst, struct FileInfoBlock *known, int depth)
{
    struct FileInfoBlock *fib = known;
    ULONG dn = strlen(dst);
    const char *name;
    BPTR l = 0;
    BOOL ok;

    if (!depth) {
        char inner[ZPATH_MAX];
        ZArc *a = job_arc(j, src, inner, sizeof(inner));
        if (a)
            return extract_tree(j, a, inner, dst);
    }
    set_current(j, src);
    if (depth > DEPTH_MAX)
        return report(j, ERROR_TOO_MANY_LEVELS, "Folders nested too deep", src);
    if (!known || known->fib_DirEntryType >= 0 || known->fib_DirEntryType == ST_LINKFILE) {
        if (!(fib = AllocDosObject(DOS_FIB, NULL)))
            return report(j, ERROR_NO_FREE_STORE, "Cannot read", src);
        if (!(l = Lock((STRPTR)src, SHARED_LOCK)) || !Examine(l, fib)) {
            ok = report(j, IoErr(), "Cannot read", src);
            goto out;
        }
    }
    /* the name it has here: a link's target can have another one */
    name = path_file(src);
    if (!*name)
        name = (char *)fib->fib_FileName;               /* a whole volume */
    if (fib->fib_DirEntryType > 0 && !depth && inside_of(dst, src)) {
        ask(j, "Zorro", "Cancel", "Cannot copy \"%s\" into itself.", name);
        j->abort = TRUE;
        ok = FALSE;
    } else if (!path_down(dst, name))
        ok = too_long(j, dst, name);
    else if (!depth && same_object(src, dst))
        ok = report_text(j, "Cannot copy", src, "It would be copied onto itself.");
    else if (fib->fib_DirEntryType > 0) {
        BOOL loop;
        char *real = link_target(src, l, known, &loop);
        if (loop)
            ok = report_text(j, "Not copied", src, "It is a link to a folder it is in itself.");
        else
            ok = copy_dir(j, real ? real : src, dst, l, fib, depth);
        if (real)
            FreeVec(real);
    } else {
        if (l) UnLock(l);
        l = 0;
        ok = copy_file(j, src, dst, fib);
    }
out:
    dst[dn] = 0;
    if (l) UnLock(l);
    if (fib != known) FreeDosObject(DOS_FIB, fib);
    return ok;
}

/* a folder with something in it, and not a link to one (its parent is
 * where path says) */
static BOOL full_folder(char *path)
{
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
    BPTR l = Lock((STRPTR)path, SHARED_LOCK), up, here;
    BOOL full = FALSE;
    if (l && fib && Examine(l, fib) && fib->fib_DirEntryType > 0 &&
        !Stricmp(fib->fib_FileName, (STRPTR)path_file(path)) && ExNext(l, fib)) {
        char *f = (char *)path_file(path), c = *f;
        up = ParentDir(l);
        *f = 0;
        here = Lock((STRPTR)path, SHARED_LOCK);
        *f = c;
        full = up && here && SameLock(up, here) == LOCK_SAME;
        if (up) UnLock(up);
        if (here) UnLock(here);
    }
    if (l) UnLock(l);
    if (fib) FreeDosObject(DOS_FIB, fib);
    return full;
}

static BOOL delete_tree(ZJob *j, char *path, int depth);

typedef struct DName { struct DName *next; char name[1]; } DName;

/* what is in the folder path. The names are read first: deleting while
 * ExNext() goes through the folder is not reliable */
static BOOL delete_contents(ZJob *j, char *path, int depth)
{
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
    APTR pool = CreatePool(MEMF_ANY, 2048, 512);
    DName *list = NULL, **tail = &list, *d;
    ULONG n = strlen(path);
    BPTR l;
    LONG e = 0;
    BOOL ok = TRUE;

    if (!fib || !pool)
        e = ERROR_NO_FREE_STORE;
    else if ((l = Lock((STRPTR)path, SHARED_LOCK))) {
        if (Examine(l, fib)) {
            while (ExNext(l, fib)) {
                if (!(d = AllocPooled(pool, sizeof(DName) + strlen((char *)fib->fib_FileName)))) {
                    SetIoErr(ERROR_NO_FREE_STORE);
                    break;
                }
                strcpy(d->name, (char *)fib->fib_FileName);
                d->next = NULL;
                *tail = d;
                tail = &d->next;
            }
        }
        if ((e = IoErr()) == ERROR_NO_MORE_ENTRIES)
            e = 0;
        UnLock(l);
    } else
        e = IoErr();
    if (fib) FreeDosObject(DOS_FIB, fib);
    for (d = list; d && ok && !j->abort; d = d->next) {
        if (path_down(path, d->name))
            ok = delete_tree(j, path, depth + 1);
        else
            ok = too_long(j, path, d->name);
        path[n] = 0;
    }
    if (ok && e && !j->abort)
        ok = report(j, e, "Cannot read", path);
    if (pool) DeletePool(pool);
    return ok && !j->abort;
}

static BOOL delete_tree(ZJob *j, char *path, int depth)
{
    BOOL asked = FALSE, emptied = FALSE;
    ULONG left = j->left, n = strlen(path);

    set_current(j, path);
    if (!n || path[n - 1] == ':')
        return report_text(j, "Cannot delete", path, "This is a whole drive.");
    if (depth > DEPTH_MAX)
        return report(j, ERROR_TOO_MANY_LEVELS, "Cannot delete", path);
    /* Simply delete it. A folder that is not empty stays, and is emptied
     * then; a link to a folder goes, and nothing in that folder */
    while (!DeleteFile((STRPTR)path)) {
        LONG err = IoErr(), r;
        if (err == ERROR_OBJECT_NOT_FOUND)
            return TRUE;
        if (err == ERROR_DELETE_PROTECTED && !asked) {
            r = j->policy == POL_REPLACE_ALL ? 1 :
                ask(j, "Zorro", "Delete|Delete All|Skip|Cancel",
                    "\"%s\" is protected from deletion.\nDelete it anyway?", path_file(path));
            if (r == 3) {
                j->files_done++;
                return skipped(j);
            }
            if (r != 1 && r != 2) {
                j->abort = TRUE;
                return FALSE;
            }
            if (r == 2)
                j->policy = POL_REPLACE_ALL;
            SetProtection((STRPTR)path, 0);
            asked = TRUE;
        } else if (!emptied && (err == ERROR_DIRECTORY_NOT_EMPTY || full_folder(path))) {
            emptied = TRUE;
            if (!delete_contents(j, path, depth))
                return FALSE;
            if (j->left != left)
                return TRUE;            /* something in it stays, so it does too */
        } else
            return report(j, err, "Cannot delete", path);
    }
    j->files_done++;
    return TRUE;
}

/* the original after it was copied somewhere else: only if all of it was */
static void delete_moved(ZJob *j, char *src, ULONG left)
{
    if (j->abort)
        return;
    if (j->left != left)
        j->kept = TRUE;
    else
        delete_tree(j, src, 0);
}

static BOOL there(const char *path)
{
    BPTR l = Lock((STRPTR)path, SHARED_LOCK);
    if (l) UnLock(l);
    return l != 0;
}

/* src went to dst: that can be undone */
static void note_move(ZJob *j, const char *src, const char *dst, BOOL icon)
{
    if (!pair_add(&j->undo, src, dst))
        j->unsure = TRUE;
    else if (!icon)
        j->nundo++;
}

/* Something of this name was thrown away before: a name of its own for the
 * new one ("name_2"), so that both can come back. dst[n] is where it starts.
 * Old disks take 30 letters, with ".info": a shorter one if it must be */
static void trash_name(char *dst, ULONG n)
{
    char base[DOS_PATH];
    ULONG m;
    int k, pass;
    if (dst[n] == '/') n++;
    xstrlcpy(base, dst + n, sizeof(base));
    for (pass = 0; pass < 2; pass++) {
        if (pass && strlen(base) > 21)
            base[21] = 0;
        m = strlen(base);
        if (n + m + 10 > DOS_PATH)
            continue;
        for (k = 2; k < 100; k++) {
            snprintf(dst + n, DOS_PATH - n, "%s_%d", base, k);
            if (!there(dst))
                return;
        }
    }
}

/* one thing back to where it was. FALSE: the user wants to stop */
static BOOL undo_one(ZJob *j, char *src, char *dst)
{
    static const char what[] = "Cannot undo the move of";
    const char *a = strchr(src, ':'), *b = strchr(dst, ':');
    ULONG left = j->left;
    char *f;

    if (!there(src))
        return str_endsi(src, ".info") || report_text(j, what, src, "It is not there any more.");
    if (there(dst) && !same_object(src, dst))
        return report_text(j, what, src, "Something else has its old name and place now.");
    if (Rename((STRPTR)src, (STRPTR)dst))
        return TRUE;
    if (a && b && a - src == b - dst && !Strnicmp((STRPTR)src, (STRPTR)dst, a - src))
        return report(j, IoErr(), what, src);
    /* it came from another disk */
    f = (char *)path_file(dst);
    *f = 0;
    if (f > dst && f[-1] == '/')
        f[-1] = 0;
    if (!there(dst))
        return report_text(j, what, src, "The folder it was in is not there any more.");
    if (!copy_tree(j, src, dst, NULL, 0) || j->abort)
        return FALSE;
    delete_moved(j, src, left);
    return !j->abort;
}

static void undo_all(ZJob *j)
{
    struct UPair *u;
    while ((u = j->undo) && !j->abort) {
        xstrlcpy(j->sbuf, u->to, ZPATH_MAX);
        xstrlcpy(j->dbuf, u->from, ZPATH_MAX);
        set_current(j, u->from);
        if (!undo_one(j, j->sbuf, j->dbuf))
            break;                      /* it stays in the list, with the rest */
        j->undo = u->next;
        FreeVec(u);
        j->files_done++;
    }
}

/* "Foo" -> "Foo.info" if it exists and is not selected itself */
static BOOL companion(ZJob *j, ULONG idx, char *buf, ULONG len)
{
    ULONG i;
    BPTR l;
    if (str_endsi(j->src[idx], ".info") || url_is_remote(j->src[idx]) ||
        (j->dest[0] && url_is_remote(j->dest)))
        return FALSE;               /* icons stay home on servers */
    if (strlen(j->src[idx]) + 6 > len || path_file(j->src[idx])[0] == 0)
        return FALSE;
    snprintf(buf, len, "%s.info", j->src[idx]);
    for (i = 0; i < j->nsrc; i++)
        if (!Stricmp((STRPTR)j->src[i], (STRPTR)buf))
            return FALSE;
    if ((l = Lock((STRPTR)buf, SHARED_LOCK))) {
        UnLock(l);
        return TRUE;
    }
    /* out of an archive (scan() has opened it) */
    if (j->arc) {
        ULONG n = strlen(j->arc->path);
        if (!Strnicmp((STRPTR)buf, (STRPTR)j->arc->path, n) && buf[n] == '/')
            return arc_has_file(j->arc, buf + n + 1);
    }
    return FALSE;
}

#define PACK_CMD 4096
#define PACK_TASK "Zorro Archiver"
#define PACK_FILES 50           /* LhA leaves out what comes after 127 words, and says nothing */

/* name in quotes at the end of a command; FALSE: no room */
static BOOL add_quoted(char *cmd, ULONG *len, const char *name)
{
    ULONG n = *len;
    if (n + 4 > PACK_CMD)
        return FALSE;
    cmd[n++] = ' ';
    cmd[n++] = '"';
    for (; *name; name++) {
        if (n + 4 > PACK_CMD) {
            cmd[*len] = 0;
            return FALSE;
        }
        if (*name == '"' || *name == '*')
            cmd[n++] = '*';
        cmd[n++] = *name;
    }
    cmd[n++] = '"';
    cmd[n] = 0;
    *len = n;
    return TRUE;
}

/* a soft link? (LhA gives up at the first one, and all after it are left out) */
static BOOL is_softlink(BPTR dir, const char *name)
{
    char to[300];
    return ReadLink(((struct FileLock *)BADDR(dir))->fl_Task, dir, (STRPTR)name, (STRPTR)to, sizeof(to)) > 0;
}

/* the archiver, run in the folder of the files; again and again if there
 * are more names than one command can take (both add to what is there) */
static void pack(ZJob *j)
{
    char *cmd = AllocVec(PACK_CMD, MEMF_ANY);
    BPTR dir, old, nil;
    ULONG k = 0, len, links = 0;
    BOOL zip = str_endsi(j->dest, ".zip"), there;
    if ((dir = Lock((STRPTR)j->dest, SHARED_LOCK)))
        UnLock(dir);
    there = dir != 0;
    if (!cmd) {
        report(j, ERROR_NO_FREE_STORE, "Cannot create", j->dest);
        return;
    }
    xstrlcpy(j->sbuf, j->src[0], ZPATH_MAX);
    path_parent(j->sbuf);
    j->total_files = j->nsrc;
    if ((dir = Lock((STRPTR)j->sbuf, SHARED_LOCK))) {
        old = CurrentDir(dir);
        while (k < j->nsrc && !j->rc && !j->abort) {
            ULONG first = k, names = 0;
            breathe(j);
            strcpy(cmd, zip ? "C:Zip -r -q" : "C:LhA -r -q a");
            len = strlen(cmd);
            add_quoted(cmd, &len, j->dest);
            xstrlcpy(j->current, path_file(j->dest), sizeof(j->current));
            for (; k < j->nsrc && k - first < PACK_FILES; k++) {
                if (!zip && is_softlink(dir, path_file(j->src[k]))) {
                    links++;
                    continue;
                }
                if (!add_quoted(cmd, &len, path_file(j->src[k])))
                    break;
                names++;
            }
            if (k == first)
                break;
            if (!names)
                continue;
            nil = Open((STRPTR)"NIL:", MODE_NEWFILE);
            j->rc = SystemTags((STRPTR)cmd, SYS_Input, (ULONG)nil, SYS_Output, 0,
                               NP_Name, (ULONG)PACK_TASK, TAG_DONE);
            if (nil) Close(nil);
            j->files_done = k;
        }
        CurrentDir(old);
        UnLock(dir);
        if (j->abort && !there)
            DeleteFile((STRPTR)j->dest);        /* no half archive */
        if (j->rc || links)
            j->left++;
        if (j->rc && !j->abort)
            ask(j, "Zorro - Compress", "OK", "%s could not pack everything (return code %d):\n"
                "files may be missing from \"%s\".", zip ? "Zip" : "LhA", (int)j->rc, path_file(j->dest));
        else if (links && !j->abort)
            ask(j, "Zorro - Compress", "OK", "LhA cannot pack links: %d left out.\n"
                "(A .zip archive takes them.)", (int)links);
    } else
        report(j, IoErr(), "Cannot read", j->sbuf);
    FreeVec(cmd);
}

/* src: a buffer of ZPATH_MAX, on a server or not */
static BOOL delete_any(ZJob *j, char *src)
{
    char rp[ZPATH_MAX];
    ZRemote *f;
    if (!url_is_remote(src))
        return delete_tree(j, src, 0);
    if ((f = job_ftp(j, src, rp, sizeof(rp))))
        return delete_remote(j, f, rp, -1, 0);
    j->abort = TRUE;
    return FALSE;
}

static void worker(void)
{
    ZJob *j = zjob;
    struct Process *me = (struct Process *)FindTask(NULL);
    ULONG i, left;
    char info[ZPATH_MAX], *src = j->sbuf, *dst = j->dbuf;

    j->task = &me->pr_Task;
    me->pr_WindowPtr = j->win;           /* DOS requesters on our screen */

    j->bufsize = COPYBUF_BIG;
    if (!(j->buf = AllocVec(j->bufsize, MEMF_ANY))) {
        j->bufsize = COPYBUF_SMALL;
        j->buf = AllocVec(j->bufsize, MEMF_ANY);
    }
    if (!j->buf)
        j->abort = TRUE;

    /* totals first, for the percentage */
    j->phase = PHASE_SCAN;
    for (i = 0; i < j->nsrc && !j->abort && j->op != OP_PACK && j->op != OP_EXTRACT; i++) {
        if (j->op == OP_SYNC && j->dsts[i])
            xstrlcpy(j->dest, j->dsts[i], sizeof(j->dest));
        {
            ULONG b = j->total_bytes;
            xstrlcpy(src, j->src[i], ZPATH_MAX);
            scan(j, src);
            if (j->op == OP_SYNC && !j->dsts[i])
                j->total_bytes = b;         /* nothing to copy */
        }
        if (j->op != OP_SYNC && companion(j, i, info, sizeof(info)))
            scan(j, info);
    }
    if (j->op == OP_UNDO) {
        struct UPair *u;
        for (u = j->undo; u; u = u->next)
            j->total_files++;
    }
    j->phase = PHASE_WORK;
    if (j->op == OP_UNDO)
        undo_all(j);

    for (i = 0; i < j->nsrc && !j->abort; i++) {
        breathe(j);
        BOOL hasinfo = j->op != OP_SYNC && companion(j, i, info, sizeof(info));
        BOOL ok;
        left = j->left;
        xstrlcpy(src, j->src[i], ZPATH_MAX);
        xstrlcpy(dst, j->op == OP_SYNC && j->dsts[i] ? j->dsts[i] : j->dest, ZPATH_MAX);
        switch (j->op) {
        case OP_SYNC:
            /* icons are files like the others here */
            if (!j->dsts[i]) {
                j->policy = POL_ASK;        /* protected files: ask */
                delete_any(j, src);
                break;
            }
            j->policy = POL_REPLACE_ALL;    /* that was decided in the window */
            if (!remote_copy(j, src, dst, &ok))
                copy_tree(j, src, dst, NULL, 0);
            break;
        case OP_COPY:
            if (!remote_copy(j, src, dst, &ok) && copy_tree(j, src, dst, NULL, 0) && hasinfo)
                copy_tree(j, info, dst, NULL, 0);
            break;
        case OP_MOVE: {
            ULONG n = strlen(dst);
            BOOL fits, had, all;
            set_current(j, src);
            if (remote_copy(j, src, dst, &ok)) {
                if (ok && !j->abort) {
                    if (j->left != left)
                        j->kept = TRUE;
                    else
                        delete_any(j, src);
                }
                j->unsure = TRUE;
                break;
            }
            fits = path_down(dst, path_file(src));
            if (fits && same_object(src, dst))
                break;                          /* same place */
            had = fits && there(dst);
            if (had && j->ukind == U_TRASH) {
                trash_name(dst, n);
                had = there(dst);
            }
            if (fits && Rename((STRPTR)src, (STRPTR)dst)) {
                note_move(j, src, dst, FALSE);
                j->files_done++;
                if (hasinfo) {
                    if (strlen(dst) + 6 <= DOS_PATH) {
                        strcat(dst, ".info");
                        if (Rename((STRPTR)info, (STRPTR)dst)) {
                            note_move(j, info, dst, TRUE);
                            break;
                        }
                    }
                    dst[n] = 0;
                    left = j->left;
                    if (copy_tree(j, info, dst, NULL, 0))
                        delete_moved(j, info, left);
                    j->unsure = TRUE;
                }
                break;
            }
            dst[n] = 0;
            /* other volume (or the name exists): copy, then delete */
            all = FALSE;
            if (copy_tree(j, src, dst, NULL, 0) && !j->abort) {
                delete_moved(j, src, left);
                /* what went into something that was there cannot be told from it */
                all = !had && fits && j->left == left && !there(src);
                if (all) {
                    path_down(dst, path_file(src));
                    note_move(j, src, dst, FALSE);
                    dst[n] = 0;
                }
                left = j->left;
                if (hasinfo && !j->abort) {
                    fits = path_down(dst, path_file(info));
                    had = fits && there(dst);
                    dst[n] = 0;
                    if (copy_tree(j, info, dst, NULL, 0))
                        delete_moved(j, info, left);
                    if (all && fits && !had && !there(info)) {
                        path_down(dst, path_file(info));
                        note_move(j, info, dst, TRUE);
                        dst[n] = 0;
                    }
                }
            }
            if (!all)
                j->unsure = TRUE;
            break;
        }
        case OP_EXTRACT: {
            /* "Extract Here": into a folder named after the archive */
            char dir[ZPATH_MAX], *dot;
            LONG err;
            BPTR l;
            ZArc *a;
            path_join(dir, sizeof(dir), j->dest, path_file(j->src[i]));
            if ((dot = strrchr(dir, '.')) && dot > (char *)path_file(dir))
                *dot = 0;
            else        /* the archive itself has that name */
                xstrlcpy(dir + strlen(dir), "_files", sizeof(dir) - strlen(dir));
            set_current(j, j->src[i]);
            if (!(a = arc_open(j->src[i], &err))) {
                if (ask(j, "Zorro", "Skip|Cancel", "Cannot open archive\n\"%s\"\n\n%s",
                        path_file(j->src[i]), arc_error(err)) != 1)
                    j->abort = TRUE;
                j->left++;
                break;
            }
            if ((l = CreateDir((STRPTR)dir))) UnLock(l);    /* it is an archive */
            if (j->arc) arc_close(j->arc);
            j->arc = a;
            {
                struct xadFileInfo *fi;
                for (fi = arc_files(a); fi; fi = fi->xfi_Next) {
                    j->total_files++;
                    j->total_bytes += fi->xfi_Size;
                }
            }
            j->phase = PHASE_WORK;
            extract_tree(j, a, "", dir);
            break;
        }
        case OP_PACK:
            pack(j);
            i = j->nsrc;                    /* one job for all */
            break;
        case OP_DELETE:
            if (delete_any(j, src) && hasinfo)
                delete_tree(j, info, 0);
            break;
        }
    }

    if (j->kept && !j->abort)
        ask(j, "Zorro - Move", "OK", "Not everything could be copied, so the\noriginals of those items were kept.");

    if (j->buf)
        FreeVec(j->buf);
    j->buf = NULL;
    if (j->arc) {
        arc_close(j->arc);
        j->arc = NULL;
    }
    if (j->rem) {
        if (j->abort) {                 /* is the server still there? Seconds at most, see net_stopping() */
            BOOL there = !j->broken && (!j->rem->lost || rem_reopen(j->rem, j->rem->error, sizeof(j->rem->error)));
            if (there) {
                rem_isdir(j->rem, j->rem->url.path);
                there = !j->rem->lost;
            }
            if (!there)
                xstrlcpy(j->silent, j->rem->url.host, sizeof(j->silent));
        }
        rem_close(j->rem);
        j->rem = NULL;
    }
    zssl_close();
    zsock_close();

    Forbid();
    j->finished = TRUE;
    Signal(mainTask, 1UL << donesig);
    /* the process ends when this function returns, still inside Forbid() */
}

/* ---- main task side ------------------------------------------------ */

BOOL fileops_init(void)
{
    mainTask = FindTask(NULL);
    donesig = AllocSignal(-1);
    return donesig >= 0;
}

ULONG fileops_sigmask(void)
{
    return donesig >= 0 ? 1UL << donesig : 0;
}

static BOOL job_run(ZJob *j)
{
    j->next = NULL;
    zjob = j;
    j->win = NULL;              /* not ours: it may be closed while the job runs */
    if (!CreateNewProcTags(NP_Entry, (ULONG)worker,
                           NP_Name, (ULONG)"Zorro Worker",
                           NP_StackSize, 32768,
                           NP_Priority, -1,
                           NP_Output, 0,
                           NP_Input, 0,
                           NP_CloseOutput, FALSE,
                           NP_CloseInput, FALSE,
                           TAG_DONE)) {
        zjob = NULL;
        job_free(j);
        zhold = zwaiting != NULL;
        gui_message("Zorro", "Cannot start the file operation.");
        return FALSE;
    }
    gui_job_progress();
    return TRUE;
}

ULONG fileops_count(void)
{
    ULONG n = 0;
    ZJob *j;
    for (j = zwaiting; j; j = j->next)
        n++;
    return n;
}

/* the next one, if it may start */
static void job_next(void)
{
    while (!zjob && zwaiting && !zhold) {
        ZJob *j = zwaiting;
        zwaiting = j->next;
        job_run(j);
    }
    if (!zjob && !zwaiting)
        zhold = FALSE;
}

/* takes j: starts it, or it waits for those before it. FALSE: not possible */
static BOOL job_start(ZJob *j)
{
    static ULONG ids;
    ZJob **pp;
    char msg[80];
    ULONG n;
    j->id = ++ids;
    if (!zjob && !zwaiting)
        return job_run(j);
    for (pp = &zwaiting; *pp; pp = &(*pp)->next)
        ;
    j->next = NULL;
    *pp = j;
    n = fileops_count() - (zjob ? 0 : 1);
    if (zhold)
        strcpy(msg, "It waits: the file operations are paused (Edit menu)");
    else
        snprintf(msg, sizeof(msg), "It starts after the %lu before it", (unsigned long)n);
    if (!zhold && n == 1)
        strcpy(msg, "It starts after the one before it");
    gui_flash(msg);
    return TRUE;
}

static BOOL leftout;            /* one of those done since the last question left something out */

/* can j spoil something if what was before it was not done? */
static BOOL takes_away(const ZJob *j)
{
    return j->op == OP_DELETE || j->op == OP_MOVE || j->op == OP_SYNC;
}

void fileops_pause(BOOL on)
{
    zhold = on && (zjob || zwaiting);
    zheld = 0;
    if (!on && !zjob)
        leftout = FALSE;                /* the user has seen it, and wants the next one */
    job_next();
    gui_update_status();
}

static ZJob **job_find(ULONG id)
{
    ZJob **pp;
    for (pp = &zwaiting; *pp; pp = &(*pp)->next)
        if ((*pp)->id == id)
            return pp;
    return NULL;
}

/* one that waits is not to be done. FALSE: it does not wait (any more) */
BOOL fileops_remove(ULONG id)
{
    ZJob **pp = job_find(id), *j;
    if (!pp)
        return FALSE;
    j = *pp;
    *pp = j->next;
    job_free(j);
    job_next();
    gui_update_status();
    return TRUE;
}

/* one that waits earlier (up) or later */
BOOL fileops_shift(ULONG id, BOOL up)
{
    ZJob **pp = job_find(id), **qq, *a, *b;
    if (!pp)
        return FALSE;
    if (up) {
        for (qq = &zwaiting; *qq && (*qq)->next != *pp; qq = &(*qq)->next)
            ;
        if (!*qq)
            return FALSE;
        pp = qq;
    }
    a = *pp;
    if (!(b = a->next))
        return FALSE;
    a->next = b->next;
    b->next = a;
    *pp = b;
    return TRUE;
}

/* all of them: the running one is stopped, the others are not done */
void fileops_cancel_all(void)
{
    ZJob *j;
    while ((j = zwaiting)) {
        zwaiting = j->next;
        job_free(j);
    }
    fileops_abort();
    job_next();
    gui_update_status();
}

/* "Copy 3 items to Work:Pictures" */
void fileops_text(const ZJob *j, char *buf, ULONG len)
{
    static const char *const ops[] = { "Copy", "Move", "Delete", "Extract", "Compress", "Synchronize", "Undo" };
    char what[80], to[120];
    const char *name = j->nsrc ? path_file(j->src[0]) : "";
    if (j->nsrc == 1 && j->op != OP_SYNC)
        snprintf(what, sizeof(what), "\"%.60s\"", name[0] ? name : j->src[0]);
    else
        snprintf(what, sizeof(what), "%lu %s", (unsigned long)(j->op == OP_UNDO ? j->nundo : j->nsrc), j->op == OP_SYNC ? "files" : "items");
    to[0] = 0;
    if (j->dest[0] && (j->op == OP_COPY || j->op == OP_MOVE || j->op == OP_EXTRACT || j->op == OP_PACK)) {
        ZUrl u;
        ULONG l;
        const char *d = j->dest;
        if (url_is_remote(d) && url_parse(d, &u)) {     /* without a password that may be in it */
            snprintf(to, sizeof(to), "%s:%s", u.host, u.path);
        } else
            xstrlcpy(to, (l = strlen(d)) > 100 ? d + l - 100 : d, sizeof(to));
    }
    snprintf(buf, len, "%s %s%s%s", ops[j->op], what, to[0] ? j->op == OP_EXTRACT ? " in " : " to " : "", to);
}

static ZJob *job_new(int op, char **src, ULONG n, const char *dest)
{
    ZJob *j = AllocVec(sizeof(ZJob), MEMF_ANY | MEMF_CLEAR);
    if (!j) {
        free_paths(src, n);
        return NULL;
    }
    j->op = op;
    j->src = src;
    j->nsrc = n;
    if (dest)
        xstrlcpy(j->dest, dest, sizeof(j->dest));
    return j;
}

static const char *undo_what[] = { "move", "move to the trash", "renaming" };

const char *fileops_undo_text(void)
{
    static const char *t[] = { "Undo Move", "Undo Move to Trash", "Undo Rename" };
    return usteps ? t[usteps->kind] : NULL;
}

/* the last move or renaming back. If something was done after it that cannot
 * be undone (a copy, a delete), Ctrl+Z may be meant for that: ask */
void fileops_undo(void)
{
    struct UStep *s = usteps;
    ZJob *j;
    if (zjob || zwaiting) {
        gui_message("Zorro", zjob ? "Another file operation is still running.\nPlease wait until it has finished."
                    : "There are file operations that still wait.\nLet them go on, or cancel them (Edit menu).");
        return;
    }
    if (!s) {
        gui_flash("Nothing to undo");
        return;
    }
    if (ustale) {
        struct EasyStruct es = { sizeof(struct EasyStruct), 0, (STRPTR)"Zorro - Undo", (STRPTR)"%s", (STRPTR)"Undo|Cancel" };
        char q[160];
        snprintf(q, sizeof(q), "The last thing you did cannot be undone.\n\nUndo the %s of %lu item%s before it?",
                 undo_what[s->kind], (unsigned long)s->n, s->n == 1 ? "" : "s");
        if (gui_easy(zwin, &es, NULL, (ULONG)q) != 1 || usteps != s || zjob || zwaiting)
            return;
    }
    if (!(j = job_new(OP_UNDO, NULL, 0, NULL)))
        return;
    j->ukind = s->kind;
    j->undo = s->pairs;
    j->nundo = s->n;
    usteps = s->next;
    FreeVec(s);
    job_start(j);
}

/* called when the done signal arrives */
void fileops_done(void)
{
    ZJob *j = zjob;
    int i;
    if (!j || !j->finished)
        return;
    zjob = NULL;
    /* refresh both panes (notification usually did it already) */
    {
        ZWinCtx *cur = zcur, *c;
        FOR_WINDOWS(c) {
            zcur = c;
            for (i = 0; i < ZPANES; i++)
                if (j->silent[0] && zpane[i].rem && !Stricmp((STRPTR)zpane[i].rem->url.host, (STRPTR)j->silent)) {
                    /* Stopped because that server is gone: asking it for the folder
                     * would make the window wait for it after all */
                    zpane[i].rem->lost = TRUE;
                    zpane[i].dirty = FALSE;
                    gui_flash("The server does not answer. Reload connects to it again");
                } else if (zpane[i].path[0])
                    pane_refresh(&zpane[i], TRUE);
        }
        zcur = cur;
    }
    if (j->op == OP_MOVE && j->fromclip && !j->abort)
        clip_clear();
    if (j->op == OP_UNDO) {
        char msg[80];
        ustale = FALSE;
        if (j->undo) {                  /* stopped: the rest can be tried again */
            undo_push(j->ukind, j->undo, j->nundo);
            strcpy(msg, "Undo was stopped");
        } else if (j->left)
            strcpy(msg, "Undone, but not everything could go back");
        else
            snprintf(msg, sizeof(msg), "Undone: %s of %lu item%s", undo_what[j->ukind], (unsigned long)j->nundo, j->nundo == 1 ? "" : "s");
        gui_flash(msg);
    } else {
        if (j->op != OP_MOVE || j->unsure)
            ustale = TRUE;
        else if (j->undo)
            ustale = FALSE;
        undo_push(j->ukind, j->undo, j->nundo);
    }
    j->undo = NULL;
    /* What waits may count on this one: deleting what it was to copy. So none
     * is started by itself after it was stopped, and none that takes something
     * away after it, or one before it, left something out */
    leftout = zwaiting && (leftout || j->left);
    if (zwaiting && !zhold && (j->abort || (leftout && takes_away(zwaiting)))) {
        zhold = TRUE;
        zheld = j->abort ? 1 : 2;
        operations_window(FALSE);
    }
    job_free(j);
    job_next();
    gui_update_status();
}

/* LhA or Zip at work: they know Ctrl+C. It is sent again and again until they
 * end: one that comes while the program is still being loaded is lost */
static void pack_stop(void)
{
    struct Task *t;
    if (!zjob || !zjob->abort || zjob->op != OP_PACK)
        return;
    Forbid();
    if (!zjob->finished && (t = FindTask((STRPTR)PACK_TASK)))
        Signal(t, SIGBREAKF_CTRL_C);
    Permit();
}

/* TRUE: nothing is going on, or the user does not mind */
BOOL fileops_may_quit(void)
{
    struct EasyStruct es = { sizeof(struct EasyStruct), 0, (STRPTR)"Zorro", (STRPTR)"%s", (STRPTR)"Quit|Stay" };
    char q[120];
    ULONG n = fileops_count() + (zjob && !zjob->finished);
    if (!n || zrexx_quiet)
        return TRUE;
    snprintf(q, sizeof(q), "%lu file operation%s not finished yet.\nQuit, and leave %s undone?",
             (unsigned long)n, n == 1 ? " is" : "s are", n == 1 ? "it" : "them");
    return gui_easy(zwin, &es, NULL, (ULONG)q) == 1;
}

/* wait for a running job (at quit) */
void fileops_cleanup(void)
{
    ZJob *w;
    while ((w = zwaiting)) {
        zwaiting = w->next;
        job_free(w);
    }
    if (zjob) {
        fileops_abort();
        while (!zjob->finished) {
            Delay(5);
            pack_stop();
        }
        job_free(zjob);
        zjob = NULL;
    }
    clip_clear();
    while (usteps) {
        struct UStep *s = usteps;
        usteps = s->next;
        pairs_free(s->pairs);
        FreeVec(s);
    }
    undo_begin();
    if (donesig >= 0)
        FreeSignal(donesig);
    donesig = -1;
}

void fileops_abort(void)
{
    if (!zjob)
        return;
    zjob->abort = TRUE;
    Forbid();
    if (zjob->task && !zjob->finished)
        Signal(zjob->task, SIGBREAKF_CTRL_E);           /* a question goes away */
    Permit();
    pack_stop();
    if (zwin)
        gui_job_progress();
}

/* ------------------------------------------------------------------ */
/* commands                                                            */

void fileops_paste(Pane *p)
{
    fileops_paste_to(p->path);
}

/* the clipboard's files into folder dest (a Places row) */
void fileops_paste_to(const char *dest)
{
    char **v;
    ULONG i, n = 0;
    ZJob *j;

    if (!nclip) {
        gui_flash("The clipboard is empty");
        return;
    }
    if (clipcut) {
        /* they can be moved once; the clipboard is emptied when that is done */
        BOOL twice = zjob && zjob->fromclip;
        for (j = zwaiting; j; j = j->next)
            twice |= j->fromclip;
        if (twice) {
            gui_flash("These files are being moved already");
            return;
        }
    }
    if (!(v = AllocVec(nclip * sizeof(char *), MEMF_ANY | MEMF_CLEAR)))
        return;
    for (i = 0; i < nclip; i++)
        if ((v[n] = AllocVec(strlen(clip[i]) + 1, MEMF_ANY)))
            strcpy(v[n++], clip[i]);
    if ((j = job_new(clipcut ? OP_MOVE : OP_COPY, v, n, dest))) {
        j->fromclip = TRUE;
        job_start(j);
    }
}

void fileops_copy_to_other(Pane *p, BOOL move)
{
    Pane *o = &zpane[p->id ^ 1];
    ULONG n;
    char **v;
    ZJob *j;
    if (zsplit == SPLIT_NONE || !o->path[0]) {
        gui_flash("Split the view first (F3)");
        return;
    }
    if (!(v = collect_selected(p, &n)) || !n) {
        free_paths(v, 0);
        return;
    }
    if ((j = job_new(move ? OP_MOVE : OP_COPY, v, n, o->path)))
        job_start(j);
}

static BOOL is_trashcan(const char *path)
{
    struct DiskObject *d = url_is_remote(path) ? NULL : GetDiskObject((STRPTR)path);
    BOOL is = d && d->do_Type == WBGARBAGE;
    if (d) FreeDiskObject(d);
    return is;
}

/* the selected entries of p dragged into dest */
void fileops_drop(Pane *p, const char *dest, BOOL move)
{
    ULONG n;
    char **v;
    ZJob *j;
    if (!(v = collect_selected(p, &n)) || !n) {
        free_paths(v, 0);
        return;
    }
    if ((j = job_new(move ? OP_MOVE : OP_COPY, v, n, dest))) {
        if (move && is_trashcan(dest))
            j->ukind = U_TRASH;
        job_start(j);
    }
}

char **fileops_selected(Pane *p, ULONG *n)
{
    return collect_selected(p, n);
}

void fileops_free_paths(char **v, ULONG n)
{
    free_paths(v, n);
}

BOOL fileops_sync(char **src, char **dst, ULONG n)
{
    ZJob *j = job_new(OP_SYNC, src, n, NULL);
    if (!j) {
        free_paths(dst, n);
        return FALSE;
    }
    j->dsts = dst;
    return job_start(j);
}

/* copy or move the given paths into a folder (drops from the desktop) */
void fileops_transfer(const char **paths, ULONG n, const char *dest, BOOL move)
{
    char **v;
    ULONG i, k = 0;
    ZJob *j;
    if (!n || !(v = AllocVec(n * sizeof(char *), MEMF_ANY | MEMF_CLEAR)))
        return;
    for (i = 0; i < n; i++)
        if ((v[k] = AllocVec(strlen(paths[i]) + 1, MEMF_ANY)))
            strcpy(v[k++], paths[i]);
    if ((j = job_new(move ? OP_MOVE : OP_COPY, v, k, dest))) {
        if (move && is_trashcan(dest))
            j->ukind = U_TRASH;
        job_start(j);
    }
}

/* delete without asking (the caller asked): Empty Trash */
void fileops_delete_paths(const char **paths, ULONG n)
{
    char **v;
    ULONG i, k = 0;
    ZJob *j;
    if (!n || !(v = AllocVec(n * sizeof(char *), MEMF_ANY | MEMF_CLEAR)))
        return;
    for (i = 0; i < n; i++)
        if ((v[k] = AllocVec(strlen(paths[i]) + 1, MEMF_ANY)))
            strcpy(v[k++], paths[i]);
    if ((j = job_new(OP_DELETE, v, k, NULL)))
        job_start(j);
}

/* Workbench's Leave Out: the selected items get an icon on the desktop */
void fileops_leave_out(Pane *p)
{
    ULONG n;
    char **v;
    if (p->virt || p->arc || p->rem) {
        gui_flash("Only files on a disk can be left out");
        return;
    }
    if (!(v = collect_selected(p, &n)) || !n) {
        free_paths(v, n);
        return;
    }
    desktop_leave_out((const char **)v, n);
    free_paths(v, n);
}

void fileops_delete(Pane *p)
{
    ULONG n;
    char **v = collect_selected(p, &n);
    char q[ZPATH_MAX + 64];
    struct EasyStruct es = { sizeof(struct EasyStruct), 0, (STRPTR)"Zorro - Delete", (STRPTR)"%s", (STRPTR)"Delete|Cancel" };
    ZJob *j;

    if (!v || !n) {
        free_paths(v, n);
        return;
    }
    if (n == 1)
        snprintf(q, sizeof(q), "Permanently delete \"%s\"?", path_file(v[0]));
    else
        snprintf(q, sizeof(q), "Permanently delete these %u items?", n);
    if (gui_easy(zwin, &es, NULL, (ULONG)q) != 1) {
        free_paths(v, n);
        return;
    }
    if ((j = job_new(OP_DELETE, v, n, NULL)))
        job_start(j);
}

/* the Trashcan of the volume path is on (a root drawer whose icon is
 * of type WBGARBAGE), as "Work:Trashcan"; FALSE if it has none */
static BOOL find_trash(const char *path, char *out, ULONG len)
{
    char vol[ZPATH_MAX];
    BPTR l;
    struct FileInfoBlock *fib;
    BOOL found = FALSE;
    char *c;

    if (!(l = Lock((STRPTR)path, SHARED_LOCK)))
        return FALSE;
    if (!NameFromLock(l, (STRPTR)vol, sizeof(vol) - 16)) {
        UnLock(l);
        return FALSE;
    }
    UnLock(l);
    if (!(c = strchr(vol, ':')))
        return FALSE;
    c[1] = 0;                           /* "Work:" */
    {
        /* the usual name first */
        struct DiskObject *d;
        snprintf(out, len, "%sTrashcan", vol);
        if ((d = GetDiskObject((STRPTR)out))) {
            found = d->do_Type == WBGARBAGE;
            FreeDiskObject(d);
            if (found)
                return TRUE;
        }
    }
    if (!(l = Lock((STRPTR)vol, SHARED_LOCK)))
        return FALSE;
    if ((fib = AllocDosObject(DOS_FIB, NULL))) {
        if (Examine(l, fib))
            while (!found && ExNext(l, fib)) {
                int n = strlen((char *)fib->fib_FileName);
                struct DiskObject *d;
                if (fib->fib_DirEntryType <= 0 || n > 100)
                    continue;
                snprintf(out, len, "%s%s", vol, fib->fib_FileName);
                if ((d = GetDiskObject((STRPTR)out))) {
                    found = d->do_Type == WBGARBAGE;
                    FreeDiskObject(d);
                }
            }
        FreeDosObject(DOS_FIB, fib);
    }
    UnLock(l);
    return found;
}

/* Delete: into the volume's Trashcan; permanently where there is none */
void fileops_trash(Pane *p)
{
    ULONG n;
    char **v;
    char trash[ZPATH_MAX], msg[ZPATH_MAX + 64];
    ZJob *j;

    if (p->rem || p->arc || p->virt || url_is_remote(p->path) || !find_trash(p->path, trash, sizeof(trash))) {
        fileops_delete(p);              /* asks first */
        return;
    }
    if (inside_of(p->path, trash)) {    /* already thrown away */
        fileops_delete(p);
        return;
    }
    if (!(v = collect_selected(p, &n)) || !n) {
        free_paths(v, 0);
        return;
    }
    snprintf(msg, sizeof(msg), "%u item%s moved to %s (Ctrl+Z brings %s back)",
             n, n == 1 ? "" : "s", path_file(trash), n == 1 ? "it" : "them");
    if ((j = job_new(OP_MOVE, v, n, trash))) {
        BOOL now = !zjob && !zwaiting;
        j->ukind = U_TRASH;
        if (job_start(j) && now)
            gui_flash(msg);
    }
}

/* a server's folder whose connection is gone: not for AmigaDOS */
static BOOL lost_server(Pane *p)
{
    if (p->rem || !url_is_remote(p->path))
        return FALSE;
    gui_message("Zorro", "There is no connection to the server.\nRefresh connects again.");
    return TRUE;
}

void fileops_rename(Pane *p)
{
    ZEntry *e = pane_cursor(p);
    char name[ZNAME_MAX], from[ZPATH_MAX], to[ZPATH_MAX];

    if (pane_selected_count(p) > 1) {
        rename_window(p);
        return;
    }
    if (!e) {
        gui_flash("Nothing selected");
        return;
    }
    if (strlen(e->name) >= sizeof(name)) {
        gui_message("Zorro", "This name is too long to change it here.");
        return;                         /* it would be cut short */
    }
    if (lost_server(p))
        return;
    xstrlcpy(name, e->name, sizeof(name));
    if (!gui_ask_name("Zorro - Rename", "New name:", name, sizeof(name)) || !name[0] ||
        !strcmp(name, e->name))
        return;
    if (strchr(name, '/') || strchr(name, ':')) {
        gui_message("Zorro", "A name cannot contain \"/\" or \":\".");
        return;
    }
    if (p->rem) {
        pane_remote_path(p, e->name, from, sizeof(from));
        pane_remote_path(p, name, to, sizeof(to));
        if (!rem_rename(p->rem, from, to)) {
            char msg[ZPATH_MAX + 128];
            snprintf(msg, sizeof(msg), "Cannot rename \"%s\":\n%s", e->name, p->rem->error);
            gui_message("Zorro", msg);
            return;
        }
        ustale = TRUE;
        pane_refresh(p, TRUE);
        pane_typeahead(p, name);
        return;
    }
    path_join(from, sizeof(from), p->path, e->name);
    path_join(to, sizeof(to), p->path, name);
    if (!Rename((STRPTR)from, (STRPTR)to)) {
        char f[96], msg[ZPATH_MAX + 128];
        Fault(IoErr(), NULL, f, sizeof(f));
        snprintf(msg, sizeof(msg), "Cannot rename \"%s\":\n%s", e->name, f);
        gui_message("Zorro", msg);
        return;
    }
    undo_begin();
    undo_add(from, to);
    if (!str_endsi(from, ".info")) {
        char fi[ZPATH_MAX + 8], ti[ZPATH_MAX + 8];
        snprintf(fi, sizeof(fi), "%s.info", from);
        snprintf(ti, sizeof(ti), "%s.info", to);
        if (Rename((STRPTR)fi, (STRPTR)ti))
            undo_add(fi, ti);
    }
    undo_end(TRUE, 1);
    pane_refresh(p, TRUE);
    pane_typeahead(p, name);
}

void fileops_mkdir(Pane *p)
{
    char name[ZNAME_MAX] = "New Folder", path[ZPATH_MAX];
    BPTR l;
    if (lost_server(p))
        return;
    if (!gui_ask_name("Zorro - New Folder", "Folder name:", name, sizeof(name)) || !name[0])
        return;
    if (strchr(name, '/') || strchr(name, ':')) {
        gui_message("Zorro", "A name cannot contain \"/\" or \":\".");
        return;
    }
    if (p->rem) {
        pane_remote_path(p, name, path, sizeof(path));
        if (!rem_mkdir(p->rem, path)) {
            char msg[ZPATH_MAX + 128];
            snprintf(msg, sizeof(msg), "Cannot create \"%s\":\n%s", name, p->rem->error);
            gui_message("Zorro", msg);
            return;
        }
        ustale = TRUE;
        pane_refresh(p, TRUE);
        pane_typeahead(p, name);
        return;
    }
    path_join(path, sizeof(path), p->path, name);
    if (!(l = CreateDir((STRPTR)path))) {
        char f[96], msg[ZPATH_MAX + 128];
        Fault(IoErr(), NULL, f, sizeof(f));
        snprintf(msg, sizeof(msg), "Cannot create \"%s\":\n%s", name, f);
        gui_message("Zorro", msg);
        return;
    }
    UnLock(l);
    ustale = TRUE;
    pane_refresh(p, TRUE);
    pane_typeahead(p, name);
}

/* status bar text while a job runs */
ULONG fileops_percent(const ZJob *j)
{
    ULONG pct = 0;
    if (j->op == OP_DELETE) {
        if (j->total_files)
            pct = j->files_done * 100 / j->total_files;
    } else if (j->total_bytes >= 100)
        pct = j->bytes_done / (j->total_bytes / 100);
    else if (j->total_files)
        pct = j->files_done * 100 / j->total_files;
    return pct > 100 ? 100 : pct;
}

void fileops_info(char *buf, ULONG len)
{
    static const char *const ops[] = { "COPY", "MOVE", "DELETE", "EXTRACT", "COMPRESS", "SYNC", "UNDO" };
    ZJob *j = zjob;
    if (!j) {
        xstrlcpy(buf, zhold ? "NONE PAUSED 0 0 0 0 0" : "NONE IDLE 0 0 0 0 0", len);
        return;
    }
    snprintf(buf, len, "%s %s %lu %lu %lu %lu %lu %s", ops[j->op],
             j->abort ? "STOPPING" : zhold ? "PAUSED" : j->broken ? "RECONNECTING" : j->phase == PHASE_SCAN ? "SCANNING" : "WORKING",
             (unsigned long)(j->phase == PHASE_SCAN ? 0 : fileops_percent(j)),
             (unsigned long)j->files_done, (unsigned long)j->total_files,
             (unsigned long)j->bytes_done, (unsigned long)j->total_bytes, j->current);
}

BOOL fileops_progress(char *buf, ULONG len)
{
    ZJob *j = zjob;
    static const char *verbs[] = { "Copying", "Moving", "Deleting", "Extracting", "Compressing", "Syncing", "Undoing" };
    char more[40];
    ULONG n = fileops_count();
    if (!j) {
        if (!n)
            return FALSE;
        snprintf(buf, len, "%lu file operation%s: see Edit, File Operations", (unsigned long)n, n == 1 ? " waits" : "s wait");
        return TRUE;
    }
    more[0] = 0;
    if (n)
        snprintf(more, sizeof(more), "  +%lu waiting", (unsigned long)n);
    if (j->abort) {             /* (Zip hears of it only when it has listed all files) */
        pack_stop();
        xstrlcpy(buf, "Stopping...", len);
        return TRUE;
    }
    if (j->broken) {
        snprintf(buf, len, "The connection was lost: trying again...%s  (Esc cancels)", more);
        return TRUE;
    }
    if (j->phase == PHASE_SCAN) {
        snprintf(buf, len, "%s... %u files found%s  (Esc cancels)", zhold ? "Paused" : "Preparing", j->total_files, more);
        return TRUE;
    }
    snprintf(buf, len, "%s%s %s  -  %u of %u  (%u%%)%s  (Esc cancels)", zhold ? "Paused: " : "",
             verbs[j->op], j->current, j->files_done, j->total_files, fileops_percent(j), more);
    return TRUE;
}

/* ------------------------------------------------------------------ */
/* archives                                                            */

void fileops_extract(Pane *p)
{
    ULONG n;
    char **v;
    ZJob *j;
    if (p->arc) {
        gui_flash("Use Copy (Ctrl+C) and Paste to extract from an open archive");
        return;
    }
    if (!deps_need(DEP_XAD))
        return;
    if (!(v = collect_selected(p, &n)) || !n) {
        free_paths(v, 0);
        return;
    }
    if ((j = job_new(OP_EXTRACT, v, n, p->path)))
        job_start(j);
}

void fileops_compress(Pane *p)
{
    ULONG n;
    char **v, name[ZNAME_MAX], dest[ZPATH_MAX];
    ZJob *j;

    if (p->arc) {
        gui_flash("Archives are read-only");
        return;
    }
    if (!(v = collect_selected(p, &n)) || !n) {
        free_paths(v, 0);
        return;
    }
    if (n == 1)
        snprintf(name, sizeof(name), "%s.lha", path_file(v[0]));
    else
        snprintf(name, sizeof(name), "%s.lha", path_file(p->path)[0] ? path_file(p->path) : "Archive");
    if (!gui_ask_name("Zorro - Compress", "Archive name (.lha or .zip):", name, sizeof(name)) || !name[0]) {
        free_paths(v, n);
        return;
    }
    if (!str_endsi(name, ".lha") && !str_endsi(name, ".lzh") && !str_endsi(name, ".zip")) {
        LONG l2 = strlen(name);
        xstrlcpy(name + l2, ".lha", sizeof(name) - l2);
    }
    {
        if (!deps_need(str_endsi(name, ".zip") ? DEP_ZIP : DEP_LHA)) {
            free_paths(v, n);
            return;
        }
    }
    path_join(dest, sizeof(dest), p->path, name);
    if ((j = job_new(OP_PACK, v, n, dest)))
        job_start(j);
}

