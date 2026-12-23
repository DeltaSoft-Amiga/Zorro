/*
 * Zorro - file operations: copy, move, delete in a worker process;
 * rename and new folder in place; the internal clipboard.
 *
 * One job runs at a time in its own process ("Zorro Worker"), so the
 * window stays responsive. The worker writes its progress into the job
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
#include <proto/listbrowser.h>
#include <gadgets/listbrowser.h>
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
    struct Node *n;
    ULONG c = 0, i = 0;
    char **v;
    ZEntry *cur;

    for (n = p->lbnodes.lh_Head; n->ln_Succ; n = n->ln_Succ) {
        ULONG s = 0;
        GetListBrowserNodeAttrs(n, LBNA_Selected, (ULONG)&s, TAG_DONE);
        if (s) c++;
    }
    cur = pane_cursor(p);
    if (!c && !cur) {
        *count = 0;
        return NULL;
    }
    if (!(v = AllocVec((c ? c : 1) * sizeof(char *), MEMF_ANY | MEMF_CLEAR)))
        return NULL;
    if (c) {
        for (n = p->lbnodes.lh_Head; n->ln_Succ && i < c; n = n->ln_Succ) {
            ULONG s = 0;
            ZEntry *e = NULL;
            GetListBrowserNodeAttrs(n, LBNA_Selected, (ULONG)&s, LBNA_UserData, (ULONG)&e, TAG_DONE);
            if (s && e && (v[i] = AllocVec(ZPATH_MAX, MEMF_ANY)))
                pane_entry_path(p, e, v[i++], ZPATH_MAX);
        }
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
    if (nclip) {
        snprintf(msg, sizeof(msg), "%u item%s %s to the clipboard",
                 nclip, nclip == 1 ? "" : "s", cut ? "cut" : "copied");
        gui_flash(msg);
    }
}

/* ------------------------------------------------------------------ */
/* the job                                                             */

ZJob *zjob;                     /* the running job, or NULL */
static struct Task *mainTask;
static BYTE donesig = -1;

static void job_free(ZJob *j)
{
    if (!j) return;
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
    va_start(ap, fmt);
    vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);
    return EasyRequest(j->win, &es, NULL, (ULONG)text);
}

/* report a DOS error; returns FALSE if the user wants to stop */
static BOOL report(ZJob *j, LONG err, const char *what, const char *path)
{
    char f[96];
    if (j->abort)
        return FALSE;
    Fault(err, NULL, f, sizeof(f));
    if (ask(j, "Zorro", "Skip|Cancel", "%s\n\"%s\"\n\n%s", what, path, f) == 1)
        return TRUE;
    j->abort = TRUE;
    return FALSE;
}

static void set_current(ZJob *j, const char *path)
{
    xstrlcpy(j->current, path_file(path), sizeof(j->current));
}

static BOOL is_dir(const char *path, struct FileInfoBlock *fib)
{
    BPTR l = Lock((STRPTR)path, SHARED_LOCK);
    BOOL d = FALSE;
    if (l) {
        if (Examine(l, fib))
            d = fib->fib_DirEntryType > 0;
        UnLock(l);
    }
    return d;
}

/* count files and bytes below a path (for the progress percentage) */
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

static void join_remote(char *out, ULONG len, const char *dir, const char *name)
{
    if (!strcmp(dir, "/"))
        snprintf(out, len, "/%s", name);
    else
        snprintf(out, len, "%s/%s", dir, name);
}

static void scan_remote(ZJob *j, ZRemote *f, const char *rpath, int depth)
{
    ZListing l;
    ULONG i;
    if (depth > 32 || j->abort)
        return;
    if (!rem_isdir(f, rpath)) {
        ULONG sz;
        j->total_files++;
        if (rem_size(f, rpath, &sz))
            j->total_bytes += sz;
        return;
    }
    listing_init(&l);
    if (!rem_list(f, rpath, &l))
        for (i = 0; i < l.count; i++) {
            ZEntry *e = l.ent[i];
            j->total_files++;
            if (e->dtype > 0) {
                char sub[ZPATH_MAX];
                join_remote(sub, sizeof(sub), rpath, e->name);
                scan_remote(j, f, sub, depth + 1);
            } else
                j->total_bytes += e->size;
        }
    listing_free(&l);
}

static BOOL download(ZJob *j, ZRemote *f, const char *rpath, const char *dstdir, int depth)
{
    char dst[ZPATH_MAX];
    BPTR fh, l;
    LONG err, date;

    if (depth > 32 || j->abort)
        return FALSE;
    path_join(dst, sizeof(dst), dstdir, path_file(rpath));
    set_current(j, rpath);
    if (rem_isdir(f, rpath)) {
        ZListing ls;
        ULONG i;
        BOOL ok = TRUE;
        if ((l = CreateDir((STRPTR)dst)))
            UnLock(l);
        else if (IoErr() != ERROR_OBJECT_EXISTS)
            return report(j, IoErr(), "Cannot create", dst);
        j->files_done++;
        listing_init(&ls);
        if (rem_list(f, rpath, &ls)) {
            listing_free(&ls);
            return report(j, ERROR_OBJECT_NOT_FOUND, "Cannot read", rpath);
        }
        for (i = 0; i < ls.count && ok && !j->abort; i++) {
            char sub[ZPATH_MAX];
            join_remote(sub, sizeof(sub), rpath, ls.ent[i]->name);
            ok = download(j, f, sub, dst, depth + 1);
        }
        listing_free(&ls);
        return ok;
    }
    if ((l = Lock((STRPTR)dst, SHARED_LOCK))) {
        UnLock(l);
        if (!may_replace(j, dst)) {
            j->files_done++;
            return !j->abort;
        }
    }
    if (!(fh = Open((STRPTR)dst, MODE_NEWFILE)))
        return report(j, IoErr(), "Cannot create", dst);
    err = rem_get(f, rpath, fh, &date, &j->abort, &j->bytes_done);
    Close(fh);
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
        if (j->abort)
            return FALSE;
        if (ask(j, "Zorro", "Skip|Cancel", "Cannot download\n\"%s\"\n\n%s", rpath, f->error) != 1) {
            j->abort = TRUE;
            return FALSE;
        }
    }
    return TRUE;
}

static BOOL upload(ZJob *j, ZRemote *f, const char *src, const char *rdir, int depth)
{
    struct FileInfoBlock *fib;
    char rpath[ZPATH_MAX];
    BPTR l, fh;
    BOOL ok = TRUE;
    ULONG osz;
    LONG date;

    if (depth > 32 || j->abort)
        return FALSE;
    if (!(fib = AllocDosObject(DOS_FIB, NULL)))
        return FALSE;
    if (!(l = Lock((STRPTR)src, SHARED_LOCK)) || !Examine(l, fib)) {
        LONG e = IoErr();
        if (l) UnLock(l);
        FreeDosObject(DOS_FIB, fib);
        return report(j, e, "Cannot read", src);
    }
    join_remote(rpath, sizeof(rpath), rdir, fib->fib_FileName);
    set_current(j, src);
    if (fib->fib_DirEntryType > 0) {
        rem_mkdir(f, rpath);                    /* fine if it exists */
        j->files_done++;
        while (ok && !j->abort && ExNext(l, fib)) {
            char sub[ZPATH_MAX];
            path_join(sub, sizeof(sub), src, fib->fib_FileName);
            ok = upload(j, f, sub, rpath, depth + 1);
        }
        UnLock(l);
        FreeDosObject(DOS_FIB, fib);
        return ok;
    }
    UnLock(l);
    date = fib->fib_Date.ds_Days * 86400 + fib->fib_Date.ds_Minute * 60 + fib->fib_Date.ds_Tick / TICKS_PER_SECOND;
    FreeDosObject(DOS_FIB, fib);
    if (j->policy != POL_REPLACE_ALL && rem_size(f, rpath, &osz)) {
        char shown[ZPATH_MAX];
        url_format(&f->url, rpath, shown, sizeof(shown));
        if (!may_replace(j, shown)) {
            j->files_done++;
            return !j->abort;
        }
    }
    if (!(fh = Open((STRPTR)src, MODE_OLDFILE)))
        return report(j, IoErr(), "Cannot open", src);
    if (rem_put(f, rpath, fh, date, &j->abort, &j->bytes_done)) {
        Close(fh);
        if (j->abort)
            return FALSE;
        if (ask(j, "Zorro", "Skip|Cancel", "Cannot upload\n\"%s\"\n\n%s", path_file(src), f->error) != 1) {
            j->abort = TRUE;
            return FALSE;
        }
    } else
        Close(fh);
    j->files_done++;
    return TRUE;
}

static BOOL delete_remote(ZJob *j, ZRemote *f, const char *rpath, int depth)
{
    set_current(j, rpath);
    if (depth > 32 || j->abort)
        return FALSE;
    if (rem_isdir(f, rpath)) {
        ZListing ls;
        ULONG i;
        listing_init(&ls);
        if (!rem_list(f, rpath, &ls))
            for (i = 0; i < ls.count && !j->abort; i++) {
                char sub[ZPATH_MAX];
                join_remote(sub, sizeof(sub), rpath, ls.ent[i]->name);
                delete_remote(j, f, sub, depth + 1);
            }
        listing_free(&ls);
        if (!rem_rmdir(f, rpath))
            goto fail;
    } else if (!rem_delete(f, rpath))
        goto fail;
    j->files_done++;
    return TRUE;
fail:
    if (ask(j, "Zorro", "Skip|Cancel", "Cannot delete\n\"%s\"\n\n%s", rpath, f->error) != 1)
        j->abort = TRUE;
    return FALSE;
}

/* copy one source, to or from a server; FALSE if neither end is remote */
static BOOL remote_copy(ZJob *j, const char *src, BOOL *ok)
{
    char rp[ZPATH_MAX], rd[ZPATH_MAX];
    ZRemote *f;
    BOOL rs = url_is_remote(src), rdst = url_is_remote(j->dest);
    if (!rs && !rdst)
        return FALSE;
    *ok = FALSE;
    if (rs && rdst) {
        ask(j, "Zorro", "OK", "Copying between two servers is not supported.\nCopy to a local folder first.");
        j->abort = TRUE;
    } else if (rs) {
        if ((f = job_ftp(j, src, rp, sizeof(rp))))
            *ok = download(j, f, rp, j->dest, 0);
        else
            j->abort = TRUE;
    } else {
        if ((f = job_ftp(j, j->dest, rd, sizeof(rd))))
            *ok = upload(j, f, src, rd, 0);
        else
            j->abort = TRUE;
    }
    return TRUE;
}

static BOOL in_tree(const char *name, const char *inner, LONG n)
{
    return n == 0 || (!Strnicmp((STRPTR)name, (STRPTR)inner, n) && (name[n] == 0 || name[n] == '/'));
}

static void scan(ZJob *j, const char *path, int depth)
{
    struct FileInfoBlock *fib;
    BPTR l;
    char inner[ZPATH_MAX];
    ZArc *a;

    if (url_is_remote(path)) {
        ZRemote *f = job_ftp(j, path, inner, sizeof(inner));
        if (f)
            scan_remote(j, f, inner, 0);
        else
            j->abort = TRUE;
        return;
    }
    if ((a = job_arc(j, path, inner, sizeof(inner)))) {
        struct xadFileInfo *fi;
        LONG n = strlen(inner);
        for (fi = arc_files(a); fi; fi = fi->xfi_Next)
            if (fi->xfi_FileName && in_tree((char *)fi->xfi_FileName, inner, n)) {
                j->total_files++;
                if (!(fi->xfi_Flags & XADFIF_DIRECTORY))
                    j->total_bytes += fi->xfi_Size;
            }
        return;
    }
    if (!(fib = AllocDosObject(DOS_FIB, NULL)))
        return;
    if ((l = Lock((STRPTR)path, SHARED_LOCK))) {
        if (Examine(l, fib)) {
            if (fib->fib_DirEntryType > 0 && depth < 64) {
                char sub[ZPATH_MAX];
                while (!j->abort && ExNext(l, fib)) {
                    path_join(sub, sizeof(sub), path, fib->fib_FileName);
                    if (fib->fib_DirEntryType > 0)
                        scan(j, sub, depth + 1);
                    else {
                        j->total_files++;
                        j->total_bytes += fib->fib_Size;
                    }
                }
                j->total_files++;           /* the directory itself */
            } else {
                j->total_files++;
                j->total_bytes += fib->fib_Size;
            }
        }
        UnLock(l);
    }
    FreeDosObject(DOS_FIB, fib);
}

static void copy_attrs(const char *dst, struct FileInfoBlock *fib)
{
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
    BPTR l;

    set_current(j, src);
    if ((l = Lock((STRPTR)dst, SHARED_LOCK))) {
        UnLock(l);
        if (!may_replace(j, dst)) {
            j->files_done++;
            j->bytes_done += fib->fib_Size;
            return !j->abort;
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
    }
    if (n < 0)
        err = IoErr();
    Close(in);
    Close(out);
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

static BOOL copy_tree(ZJob *j, const char *src, const char *dstdir, int depth);

static BOOL copy_dir(ZJob *j, const char *src, const char *dst, struct FileInfoBlock *fib, int depth)
{
    struct FileInfoBlock *f2;
    BPTR l, nd;
    BOOL ok = TRUE;

    set_current(j, src);
    /* never copy a directory into itself */
    {
        LONG ls = strlen(src);
        if (!Strnicmp((STRPTR)dst, (STRPTR)src, ls) && (dst[ls] == '/' || dst[ls] == 0)) {
            ask(j, "Zorro", "Cancel", "Cannot copy \"%s\" into itself.", path_file(src));
            j->abort = TRUE;
            return FALSE;
        }
    }
    if ((nd = CreateDir((STRPTR)dst)))
        UnLock(nd);
    else if (IoErr() != ERROR_OBJECT_EXISTS)
        return report(j, IoErr(), "Cannot create folder", dst);

    if (!(f2 = AllocDosObject(DOS_FIB, NULL)))
        return FALSE;
    if ((l = Lock((STRPTR)src, SHARED_LOCK))) {
        if (Examine(l, f2))
            while (ok && !j->abort && ExNext(l, f2)) {
                char sub[ZPATH_MAX];
                path_join(sub, sizeof(sub), src, f2->fib_FileName);
                ok = copy_tree(j, sub, dst, depth + 1);
            }
        UnLock(l);
    }
    FreeDosObject(DOS_FIB, f2);
    copy_attrs(dst, fib);
    j->files_done++;
    return ok && !j->abort;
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
        path_join(out, sizeof(out), dstdir, name + plen);
        set_current(j, name);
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
                continue;
            }
        }
        if ((e = arc_extract_entry(a, fi, out))) {
            if (j->abort)
                return FALSE;
            if (ask(j, "Zorro", "Skip|Cancel", "Cannot extract\n\"%s\"\n\n%s", name, arc_error(e)) != 1) {
                j->abort = TRUE;
                return FALSE;
            }
        }
        j->files_done++;
        j->bytes_done += fi->xfi_Size;
    }
    return !j->abort;
}

static BOOL copy_tree(ZJob *j, const char *src, const char *dstdir, int depth)
{
    struct FileInfoBlock *fib;
    char dst[ZPATH_MAX];
    BOOL ok;
    BPTR l;

    if (depth == 0) {
        char inner[ZPATH_MAX];
        ZArc *a = job_arc(j, src, inner, sizeof(inner));
        if (a)
            return extract_tree(j, a, inner, dstdir);
    }

    if (depth > 64)
        return report(j, ERROR_TOO_MANY_LEVELS, "Folders nested too deep", src);
    if (!(fib = AllocDosObject(DOS_FIB, NULL)))
        return FALSE;
    if (!(l = Lock((STRPTR)src, SHARED_LOCK)) || !Examine(l, fib)) {
        LONG e = IoErr();
        if (l) UnLock(l);
        FreeDosObject(DOS_FIB, fib);
        return report(j, e, "Cannot read", src);
    }
    UnLock(l);
    path_join(dst, sizeof(dst), dstdir, fib->fib_FileName);
    if (fib->fib_DirEntryType > 0)
        ok = copy_dir(j, src, dst, fib, depth);
    else
        ok = copy_file(j, src, dst, fib);
    FreeDosObject(DOS_FIB, fib);
    return ok;
}

static BOOL delete_tree(ZJob *j, const char *path, int depth)
{
    struct FileInfoBlock *fib;
    BPTR l;
    BOOL ok = TRUE;

    set_current(j, path);
    if (!(fib = AllocDosObject(DOS_FIB, NULL)))
        return FALSE;
    if (is_dir(path, fib) && depth < 64) {
        /* delete the contents first; restart the scan after each pass
         * because deleting while ExNext()-ing is not reliable */
        BOOL again = TRUE;
        char (*names)[108] = AllocVec(16 * 108, MEMF_ANY);
        if (!names) ok = FALSE;
        while (again && ok && !j->abort) {
            int n = 0, i;
            again = FALSE;
            if ((l = Lock((STRPTR)path, SHARED_LOCK))) {
                if (Examine(l, fib))
                    while (n < 16 && ExNext(l, fib))
                        xstrlcpy(names[n++], fib->fib_FileName, 108);
                UnLock(l);
            }
            for (i = 0; i < n && ok && !j->abort; i++) {
                char sub[ZPATH_MAX];
                path_join(sub, sizeof(sub), path, names[i]);
                ok = delete_tree(j, sub, depth + 1);
            }
            if (n == 16)
                again = TRUE;
        }
        if (names) FreeVec(names);
    }
    FreeDosObject(DOS_FIB, fib);
    if (!ok || j->abort)
        return FALSE;
    if (!DeleteFile((STRPTR)path)) {
        LONG err = IoErr();
        if (err == ERROR_DELETE_PROTECTED) {
            LONG r = j->policy == POL_REPLACE_ALL ? 1 :
                ask(j, "Zorro", "Delete|Delete All|Skip|Cancel",
                    "\"%s\" is protected from deletion.\nDelete it anyway?", path_file(path));
            if (r == 2) { j->policy = POL_REPLACE_ALL; r = 1; }
            if (r == 1) {
                SetProtection((STRPTR)path, 0);
                if (DeleteFile((STRPTR)path)) {
                    j->files_done++;
                    return TRUE;
                }
                err = IoErr();
            } else if (r == 3) {
                j->files_done++;
                return TRUE;
            } else {
                j->abort = TRUE;
                return FALSE;
            }
        }
        if (err == ERROR_OBJECT_NOT_FOUND)
            return TRUE;
        return report(j, err, "Cannot delete", path);
    }
    j->files_done++;
    return TRUE;
}

/* "Foo" -> "Foo.info" if it exists and is not selected itself */
static BOOL companion(ZJob *j, ULONG idx, char *buf, ULONG len)
{
    ULONG i;
    BPTR l;
    if (str_endsi(j->src[idx], ".info") || url_is_remote(j->src[idx]) ||
        (j->dest[0] && url_is_remote(j->dest)))
        return FALSE;               /* icons stay home on servers */
    snprintf(buf, len, "%s.info", j->src[idx]);
    for (i = 0; i < j->nsrc; i++)
        if (!Stricmp((STRPTR)j->src[i], (STRPTR)buf))
            return FALSE;
    if ((l = Lock((STRPTR)buf, SHARED_LOCK))) {
        UnLock(l);
        return TRUE;
    }
    return FALSE;
}

static void worker(void)
{
    ZJob *j = zjob;
    struct Process *me = (struct Process *)FindTask(NULL);
    ULONG i;
    char info[ZPATH_MAX + 8];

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
            scan(j, j->src[i], 0);
            if (j->op == OP_SYNC && !j->dsts[i])
                j->total_bytes = b;         /* nothing to copy */
        }
        if (j->op != OP_SYNC && companion(j, i, info, sizeof(info)))
            scan(j, info, 0);
    }
    j->phase = PHASE_WORK;

    for (i = 0; i < j->nsrc && !j->abort; i++) {
        BOOL hasinfo = j->op != OP_SYNC && companion(j, i, info, sizeof(info));
        switch (j->op) {
        case OP_SYNC: {
            /* icons are files like the others here */
            BOOL ok;
            if (!j->dsts[i]) {
                j->policy = POL_ASK;        /* protected files: ask */
                if (url_is_remote(j->src[i])) {
                    char rp[ZPATH_MAX];
                    ZRemote *f = job_ftp(j, j->src[i], rp, sizeof(rp));
                    if (f) delete_remote(j, f, rp, 0);
                    else j->abort = TRUE;
                } else
                    delete_tree(j, j->src[i], 0);
                break;
            }
            j->policy = POL_REPLACE_ALL;    /* that was decided in the window */
            xstrlcpy(j->dest, j->dsts[i], sizeof(j->dest));
            if (!remote_copy(j, j->src[i], &ok))
                copy_tree(j, j->src[i], j->dest, 0);
            break;
        }
        case OP_COPY: {
            BOOL ok;
            if (remote_copy(j, j->src[i], &ok))
                break;
        }
            if (copy_tree(j, j->src[i], j->dest, 0) && hasinfo)
                copy_tree(j, info, j->dest, 0);
            break;
        case OP_MOVE: {
            char dst[ZPATH_MAX];
            path_join(dst, sizeof(dst), j->dest, path_file(j->src[i]));
            set_current(j, j->src[i]);
            if (!Stricmp((STRPTR)dst, (STRPTR)j->src[i]))
                break;                          /* same place */
            {
                BOOL ok;
                if (remote_copy(j, j->src[i], &ok)) {
                    char rp[ZPATH_MAX];
                    ZRemote *f;
                    if (ok && !j->abort) {
                        if (url_is_remote(j->src[i])) {
                            if ((f = job_ftp(j, j->src[i], rp, sizeof(rp))))
                                delete_remote(j, f, rp, 0);
                        } else
                            delete_tree(j, j->src[i], 0);
                    }
                    break;
                }
            }
            if (Rename((STRPTR)j->src[i], (STRPTR)dst)) {
                if (hasinfo) {
                    char dinfo[ZPATH_MAX + 8];
                    snprintf(dinfo, sizeof(dinfo), "%s.info", dst);
                    Rename((STRPTR)info, (STRPTR)dinfo);
                }
                j->files_done++;
                break;
            }
            /* other volume (or the name exists): copy, then delete */
            if (copy_tree(j, j->src[i], j->dest, 0) && !j->abort) {
                delete_tree(j, j->src[i], 0);
                if (hasinfo && copy_tree(j, info, j->dest, 0))
                    delete_tree(j, info, 0);
            }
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
            if ((l = CreateDir((STRPTR)dir))) UnLock(l);
            set_current(j, j->src[i]);
            if (!(a = arc_open(j->src[i], &err))) {
                if (ask(j, "Zorro", "Skip|Cancel", "Cannot open archive\n\"%s\"\n\n%s",
                        path_file(j->src[i]), arc_error(err)) != 1)
                    j->abort = TRUE;
                break;
            }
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
        case OP_PACK: {
            /* run the archiver in the source folder */
            char *cmd = AllocVec(4096, MEMF_ANY);
            BPTR dir, old, nil;
            ULONG k, len;
            char parent[ZPATH_MAX];
            if (!cmd) break;
            xstrlcpy(parent, j->src[0], sizeof(parent));
            path_parent(parent);
            if (str_endsi(j->dest, ".zip"))
                len = snprintf(cmd, 4096, "C:Zip -r -q \"%s\"", j->dest);
            else
                len = snprintf(cmd, 4096, "C:LhA -r -q a \"%s\"", j->dest);
            for (k = 0; k < j->nsrc && len < 4000; k++)
                len += snprintf(cmd + len, 4096 - len, " \"%s\"", path_file(j->src[k]));
            xstrlcpy(j->current, path_file(j->dest), sizeof(j->current));
            j->total_files = 1;
            if ((dir = Lock((STRPTR)parent, SHARED_LOCK))) {
                old = CurrentDir(dir);
                nil = Open((STRPTR)"NIL:", MODE_NEWFILE);
                j->rc = SystemTags((STRPTR)cmd, SYS_Input, (ULONG)nil, SYS_Output, 0, TAG_DONE);
                if (nil) Close(nil);
                CurrentDir(old);
                UnLock(dir);
                if (j->rc)
                    ask(j, "Zorro", "OK", "The archiver reported an error (return code %d).", (int)j->rc);
            }
            j->files_done = 1;
            FreeVec(cmd);
            i = j->nsrc;                    /* one command for all */
            break;
        }
        case OP_DELETE:
            if (url_is_remote(j->src[i])) {
                char rp[ZPATH_MAX];
                ZRemote *f = job_ftp(j, j->src[i], rp, sizeof(rp));
                if (f) delete_remote(j, f, rp, 0);
                else j->abort = TRUE;
                break;
            }
            if (delete_tree(j, j->src[i], 0) && hasinfo)
                delete_tree(j, info, 0);
            break;
        }
    }

    if (j->buf)
        FreeVec(j->buf);
    j->buf = NULL;
    if (j->arc) {
        arc_close(j->arc);
        j->arc = NULL;
    }
    if (j->rem) {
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

static BOOL job_start(ZJob *j)
{
    if (zjob) {
        gui_message("Zorro", "Another file operation is still running.\nPlease wait until it has finished.");
        job_free(j);
        return FALSE;
    }
    zjob = j;
    j->win = zwin;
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
        gui_message("Zorro", "Cannot start the file operation.");
        return FALSE;
    }
    gui_job_progress();
    return TRUE;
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
                if (zpane[i].path[0])
                    pane_refresh(&zpane[i], TRUE);
        }
        zcur = cur;
    }
    if (j->op == OP_MOVE && j->fromclip && !j->abort)
        clip_clear();
    job_free(j);
    gui_update_status();
}

/* wait for a running job (at quit) */
void fileops_cleanup(void)
{
    if (zjob) {
        zjob->abort = TRUE;
        while (!zjob->finished)
            Wait(1UL << donesig);
        job_free(zjob);
        zjob = NULL;
    }
    clip_clear();
    if (donesig >= 0)
        FreeSignal(donesig);
    donesig = -1;
}

void fileops_abort(void)
{
    if (zjob)
        zjob->abort = TRUE;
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
    ULONG i;
    ZJob *j;

    if (!nclip) {
        gui_flash("The clipboard is empty");
        return;
    }
    if (!(v = AllocVec(nclip * sizeof(char *), MEMF_ANY | MEMF_CLEAR)))
        return;
    for (i = 0; i < nclip; i++)
        if ((v[i] = AllocVec(strlen(clip[i]) + 1, MEMF_ANY)))
            strcpy(v[i], clip[i]);
    if ((j = job_new(clipcut ? OP_MOVE : OP_COPY, v, nclip, dest))) {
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
    if (!(v = collect_selected(p, &n)) || !n)
        return;
    if ((j = job_new(move ? OP_MOVE : OP_COPY, v, n, o->path)))
        job_start(j);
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
    if ((j = job_new(move ? OP_MOVE : OP_COPY, v, n, dest)))
        job_start(j);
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
    if ((j = job_new(move ? OP_MOVE : OP_COPY, v, k, dest)))
        job_start(j);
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
    if (EasyRequest(zwin, &es, NULL, (ULONG)q) != 1) {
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

    if (p->rem || p->arc || p->virt || !find_trash(p->path, trash, sizeof(trash))) {
        fileops_delete(p);              /* asks first */
        return;
    }
    {
        /* already in the Trashcan: Delete empties it */
        BPTR a = Lock((STRPTR)p->path, SHARED_LOCK), b = Lock((STRPTR)trash, SHARED_LOCK);
        BOOL inside = a && b && SameLock(a, b) == LOCK_SAME;
        if (a) UnLock(a);
        if (b) UnLock(b);
        if (inside) {
            fileops_delete(p);
            return;
        }
    }
    if (!(v = collect_selected(p, &n)) || !n) {
        free_paths(v, 0);
        return;
    }
    snprintf(msg, sizeof(msg), "%u item%s moved to %s (Shift+Del deletes for good)",
             n, n == 1 ? "" : "s", path_file(trash));
    if ((j = job_new(OP_MOVE, v, n, trash))) {
        job_start(j);
        gui_flash(msg);
    }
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
    xstrlcpy(name, e->name, sizeof(name));
    if (!gui_ask("Zorro - Rename", "New name:", name, sizeof(name)) || !name[0] ||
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
    if (!str_endsi(from, ".info")) {
        char fi[ZPATH_MAX + 8], ti[ZPATH_MAX + 8];
        snprintf(fi, sizeof(fi), "%s.info", from);
        snprintf(ti, sizeof(ti), "%s.info", to);
        Rename((STRPTR)fi, (STRPTR)ti);
    }
    pane_refresh(p, TRUE);
    pane_typeahead(p, name);
}

void fileops_mkdir(Pane *p)
{
    char name[ZNAME_MAX] = "New Folder", path[ZPATH_MAX];
    BPTR l;
    if (!gui_ask("Zorro - New Folder", "Folder name:", name, sizeof(name)) || !name[0])
        return;
    if (p->rem) {
        pane_remote_path(p, name, path, sizeof(path));
        if (!rem_mkdir(p->rem, path)) {
            char msg[ZPATH_MAX + 128];
            snprintf(msg, sizeof(msg), "Cannot create \"%s\":\n%s", name, p->rem->error);
            gui_message("Zorro", msg);
            return;
        }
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
    pane_refresh(p, TRUE);
    pane_typeahead(p, name);
}

/* status bar text while a job runs */
BOOL fileops_progress(char *buf, ULONG len)
{
    ZJob *j = zjob;
    static const char *verbs[] = { "Copying", "Moving", "Deleting", "Extracting", "Compressing", "Syncing" };
    ULONG pct = 0;
    if (!j)
        return FALSE;
    if (j->phase == PHASE_SCAN) {
        snprintf(buf, len, "Preparing... %u files found  (Esc cancels)", j->total_files);
        return TRUE;
    }
    if (j->op == OP_DELETE) {
        if (j->total_files)
            pct = j->files_done * 100 / j->total_files;
    } else if (j->total_bytes >= 100)
        pct = j->bytes_done / (j->total_bytes / 100);
    else if (j->total_files)
        pct = j->files_done * 100 / j->total_files;
    if (pct > 100) pct = 100;
    snprintf(buf, len, "%s %s  -  %u of %u  (%u%%)  (Esc cancels)",
             verbs[j->op], j->current, j->files_done, j->total_files, pct);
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
    if (!(v = collect_selected(p, &n)) || !n)
        return;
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
    if (!(v = collect_selected(p, &n)) || !n)
        return;
    if (n == 1)
        snprintf(name, sizeof(name), "%s.lha", path_file(v[0]));
    else
        snprintf(name, sizeof(name), "%s.lha", path_file(p->path)[0] ? path_file(p->path) : "Archive");
    if (!gui_ask("Zorro - Compress", "Archive name (.lha or .zip):", name, sizeof(name)) || !name[0]) {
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

