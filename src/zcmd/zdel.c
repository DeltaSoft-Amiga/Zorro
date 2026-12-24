/*
 * zdel FILE/A/M [ALL] [QUIET]
 *
 * Like Delete, but into the Trashcan of the file's volume (the same one
 * Zorro and Workbench use), so that it can come back. Patterns work
 * (zdel old#?); drawers only with ALL. The icon (.info) goes with its
 * file. A name the Trashcan has already gets " (2)", " (3)"... Without a
 * Trashcan on the volume nothing is deleted: use Delete there.
 */
#include <workbench/workbench.h>
#include <proto/icon.h>
#include <proto/utility.h>
#include "zcmd.h"

static const char ver[] __attribute__((used)) = "$VER: zdel 1.1 (24.12.2026)";

struct Library *IconBase;

/* the Trashcan of the volume path is on (a root drawer whose icon is of
 * type WBGARBAGE), as in src/fileops.c */
static BOOL find_trash(const char *path, char *out, ULONG len)
{
    char vol[ZC_PATH];
    struct FileInfoBlock *fib;
    struct DiskObject *d;
    BOOL found = FALSE;
    BPTR l;
    char *c;

    strncpy(vol, path, sizeof(vol) - 16);
    vol[sizeof(vol) - 16] = 0;
    if (!(c = strchr(vol, ':')))
        return FALSE;
    c[1] = 0;
    snprintf(out, len, "%sTrashcan", vol);
    if ((d = GetDiskObject((STRPTR)out))) {
        found = d->do_Type == WBGARBAGE;
        FreeDiskObject(d);
        if (found)
            return TRUE;
    }
    if (!(l = Lock((STRPTR)vol, SHARED_LOCK)))
        return FALSE;
    if ((fib = AllocDosObject(DOS_FIB, NULL))) {
        if (Examine(l, fib))
            while (!found && ExNext(l, fib)) {
                if (fib->fib_DirEntryType <= 0 || strlen((char *)fib->fib_FileName) > 100)
                    continue;
                snprintf(out, len, "%s%s", vol, (char *)fib->fib_FileName);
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

static BOOL exists(const char *path)
{
    BPTR l = Lock((STRPTR)path, SHARED_LOCK);
    if (l)
        UnLock(l);
    return l != 0;
}

/* is path inside the drawer dir (or dir itself)? */
static BOOL inside(const char *path, const char *dir)
{
    BPTR l = Lock((STRPTR)path, SHARED_LOCK), d = Lock((STRPTR)dir, SHARED_LOCK);
    BOOL in = FALSE;
    if (l && d) {
        BPTR cur = DupLock(l), up;
        while (cur && !in) {
            if (SameLock(cur, d) == LOCK_SAME)
                in = TRUE;
            up = ParentDir(cur);
            UnLock(cur);
            cur = up;
        }
        if (cur)
            UnLock(cur);
    }
    if (l) UnLock(l);
    if (d) UnLock(d);
    return in;
}

/* a link: path, what the name leads to, is somewhere else. The link
 * was meant, not that. (A name with a colon can be of an assign with
 * several drawers: there only the file's own name tells.) */
static BOOL is_link(const char *name, const char *path)
{
    static char dir[ZC_PATH], full[ZC_PATH];
    const char *fp = (const char *)FilePart((STRPTR)name);
    if (!*fp)
        return FALSE;
    if (Stricmp((STRPTR)fp, FilePart((STRPTR)path)))
        return TRUE;
    if (strchr(name, ':') || strlen(name) >= sizeof(dir))
        return FALSE;
    strcpy(dir, name);
    *PathPart((STRPTR)dir) = 0;
    return full_path(dir, full, sizeof(full)) && AddPart((STRPTR)full, (STRPTR)fp, sizeof(full)) &&
           Stricmp((STRPTR)full, (STRPTR)path) != 0;
}

/* move one file or drawer (full path) into its Trashcan */
static LONG trash_one(const char *path, BOOL all, BOOL quiet)
{
    static char trash[ZC_PATH], to[ZC_PATH], name[108], base[108], info[ZC_PATH], toinfo[ZC_PATH];
    const char *fp = (const char *)FilePart((STRPTR)path);
    int k;

    if (!*fp) {
        say_err("zdel", "a whole volume cannot go to the Trashcan:", path);
        return RETURN_ERROR;
    }
    if (is_dir(path) && !all) {
        say_err("zdel", "is a drawer (use ALL):", path);
        return RETURN_WARN;
    }
    if (!find_trash(path, trash, sizeof(trash))) {
        say_err("zdel", "no Trashcan on the volume of", path);
        return RETURN_ERROR;
    }
    if (inside(path, trash)) {
        say_err("zdel", "already in the Trashcan:", path);
        return RETURN_WARN;
    }
    strncpy(base, fp, sizeof(base) - 1);
    base[sizeof(base) - 1] = 0;
    strcpy(name, base);
    for (k = 2; ; k++) {
        snprintf(to, sizeof(to), "%s/%s", trash, name);
        snprintf(toinfo, sizeof(toinfo), "%s.info", to);
        if (!exists(to) && !exists(toinfo))
            break;
        if (k > 999) {
            say_err("zdel", "the Trashcan is too full for", path);
            return RETURN_ERROR;
        }
        {
            /* "name (2).ext" keeps the extension */
            char *dot = strrchr(base, '.');
            int stem = dot && dot != base ? dot - base : (int)strlen(base);
            snprintf(name, sizeof(name), "%.*s (%d)%s", stem > 90 ? 90 : stem, base, k, dot && dot != base ? dot : "");
        }
    }
    if (!Rename((STRPTR)path, (STRPTR)to)) {
        LONG e = IoErr();
        Fault(e, (STRPTR)"", (STRPTR)info, sizeof(info));
        say_err("zdel", path, info);
        return RETURN_ERROR;
    }
    /* its icon goes with it */
    snprintf(info, sizeof(info), "%s.info", path);
    snprintf(toinfo, sizeof(toinfo), "%s.info", to);
    if (strlen(fp) < 5 || Stricmp((STRPTR)(fp + strlen(fp) - 5), (STRPTR)".info"))
        if (exists(info) && !exists(toinfo))
            Rename((STRPTR)info, (STRPTR)toinfo);
    if (!quiet) {
        FPuts(Output(), (STRPTR)path);
        FPuts(Output(), (STRPTR)"  -> ");
        FPuts(Output(), (STRPTR)to);
        FPutC(Output(), '\n');
    }
    return RETURN_OK;
}

/* the names a pattern matches, gathered first: renaming while ExNext
 * walks the drawer would skip some */
typedef struct Hit { struct Hit *next; char path[1]; } Hit;

int main(void)
{
    static char path[ZC_PATH], pat[ZC_PATH * 2 + 2];
    LONG args[3] = { 0, 0, 0 };
    struct RDArgs *rd = ReadArgs((STRPTR)"FILE/A/M,ALL/S,QUIET/S", args, NULL);
    STRPTR *files;
    LONG rc = RETURN_OK, r;
    Hit *hits = NULL, **tail = &hits, *h;

    if (!rd) {
        PrintFault(IoErr(), (STRPTR)"zdel");
        return RETURN_FAIL;
    }
    if (!(IconBase = OpenLibrary((STRPTR)"icon.library", 44))) {
        say_err("zdel", "needs icon.library 44", NULL);
        FreeArgs(rd);
        return RETURN_FAIL;
    }
    for (files = (STRPTR *)args[0]; *files && !ctrl_c(); files++) {
        if (ParsePattern(*files, (STRPTR)pat, sizeof(pat)) == 1) {
            struct AnchorPath *ap = AllocVec(sizeof(struct AnchorPath) + ZC_PATH, MEMF_CLEAR);
            LONG e;
            BOOL any = FALSE;
            if (!ap)
                break;
            ap->ap_Strlen = ZC_PATH;
            for (e = MatchFirst(*files, ap); !e; e = MatchNext(ap)) {
                if (!full_path((char *)ap->ap_Buf, path, sizeof(path)))
                    continue;
                if (is_link((char *)ap->ap_Buf, path)) {
                    say_err("zdel", "is a link (use Delete):", (char *)ap->ap_Buf);
                    any = TRUE;
                    if (rc < RETURN_WARN)
                        rc = RETURN_WARN;
                    continue;
                }
                {
                    const char *fp = (const char *)FilePart((STRPTR)path);
                    int n = strlen(fp);
                    /* icons follow their files; a lone .info only if asked for */
                    if (n > 5 && !Stricmp((STRPTR)(fp + n - 5), (STRPTR)".info")) {
                        char f[ZC_PATH];
                        strncpy(f, path, sizeof(f) - 1);
                        f[sizeof(f) - 1] = 0;
                        f[strlen(f) - 5] = 0;
                        if (exists(f))
                            continue;
                    }
                }
                if ((h = AllocVec(sizeof(Hit) + strlen(path), MEMF_ANY))) {
                    strcpy(h->path, path);
                    h->next = NULL;
                    *tail = h;
                    tail = &h->next;
                    any = TRUE;
                }
            }
            MatchEnd(ap);
            FreeVec(ap);
            if (!any) {
                say_err("zdel", "nothing matches", (char *)*files);
                if (rc < RETURN_WARN)
                    rc = RETURN_WARN;
            }
        } else if (!full_path((char *)*files, path, sizeof(path))) {
            say_err("zdel", "not found:", (char *)*files);
            rc = RETURN_ERROR;
        } else if (is_link((char *)*files, path)) {
            say_err("zdel", "is a link (use Delete):", (char *)*files);
            if (rc < RETURN_WARN)
                rc = RETURN_WARN;
        } else if ((h = AllocVec(sizeof(Hit) + strlen(path), MEMF_ANY))) {
            strcpy(h->path, path);
            h->next = NULL;
            *tail = h;
            tail = &h->next;
        }
    }
    for (h = hits; h; h = h->next) {
        if (ctrl_c()) {
            PrintFault(ERROR_BREAK, NULL);
            rc = RETURN_WARN;
            break;
        }
        if ((r = trash_one(h->path, args[1] != 0, args[2] != 0)) > rc)
            rc = r;
    }
    while (hits) {
        h = hits->next;
        FreeVec(hits);
        hits = h;
    }
    CloseLibrary(IconBase);
    FreeArgs(rd);
    return rc;
}
