/*
 * Zorro - browsing archives and disk images like folders (xadmaster).
 *
 * An archive is read once with xadGetInfo(); its file list is then shown
 * one level at a time. Folders that only exist implicitly (an entry
 * "a/b/c.txt" without entries "a" and "a/b") are synthesized.
 *
 * Disk images (ADF, DMS...) go through xad's disk archive layer and its
 * file system clients (OFS/FFS), so they browse the same way.
 */
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/utility.h>
#include <string.h>
#include <stdio.h>

#include "zorro.h"
#include "net.h"
#include "archive.h"
#include "update/unlha.h"
#include "xad/xad_inline.h"

struct Library *xadMasterBase;

BOOL arc_available(void)
{
    if (!xadMasterBase)
        xadMasterBase = OpenLibrary((STRPTR)"xadmaster.library", 12);
    return xadMasterBase != NULL;
}

void arc_cleanup(void)
{
    if (xadMasterBase) {
        CloseLibrary(xadMasterBase);
        xadMasterBase = NULL;
    }
}

const char *arc_error(LONG err)
{
    if (!xadMasterBase)
        return "xadmaster.library (V12+) is not installed";
    return (const char *)xadGetErrorText(err);
}

ZArc *arc_open(const char *path, LONG *err)
{
    ZArc *a;
    LONG e;
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR oldwin;

    *err = 0;
    if (!arc_available()) {
        *err = -1;
        return NULL;
    }
    if (!(a = AllocVec(sizeof(ZArc), MEMF_ANY | MEMF_CLEAR)))
        return NULL;
    xstrlcpy(a->path, path, sizeof(a->path));
    oldwin = me->pr_WindowPtr;
    me->pr_WindowPtr = (APTR)-1;

    /* 1. a file archive (lha, zip, lzx, tar...) */
    if ((a->ai = xadAllocObjectA(XADOBJ_ARCHIVEINFO, NULL))) {
        e = xadGetInfoA(a->ai, XADTAGS(XAD_INFILENAME, (ULONG)a->path, TAG_DONE));
        if (!e && a->ai->xai_FileInfo) {
            a->kind = ARC_FILES;
            goto ok;
        }
        if (!e)
            xadFreeInfo(a->ai);
        /* 2. a disk image: the file system inside it */
        e = xadGetInfoA(a->ai, XADTAGS(XAD_INDISKARCHIVE,
                        (ULONG)XADTAGS(XAD_INFILENAME, (ULONG)a->path, TAG_DONE), TAG_DONE));
        if (!e && a->ai->xai_FileInfo) {
            a->kind = ARC_DISK;
            goto ok;
        }
        if (!e)
            xadFreeInfo(a->ai);
        *err = e ? e : XADERR_FILETYPE;
        xadFreeObjectA(a->ai, NULL);
    }
    me->pr_WindowPtr = oldwin;
    FreeVec(a);
    return NULL;

ok:
    me->pr_WindowPtr = oldwin;
    {
        /* names like "/a" or "a//b" (archives of other systems): without
         * the extra slashes, so that what is listed is also found */
        struct xadFileInfo *fi;
        for (fi = a->ai->xai_FileInfo; fi; fi = fi->xfi_Next) {
            char *s = (char *)fi->xfi_FileName, *d = s;
            if (!s)
                continue;
            for (; *s; s++)
                if (*s != '/' || (d != (char *)fi->xfi_FileName && d[-1] != '/')) {
                    if (d != s)
                        *d = *s;
                    d++;
                }
            /* "a/" is a folder, also when XAD does not say so (the -lhd-
             * entries of LhA for Unix, level 2) */
            if (d != (char *)fi->xfi_FileName && d[-1] == '/') {
                d--;
                fi->xfi_Flags |= XADFIF_DIRECTORY;
                *d = 0;
            } else if (d != s)
                *d = 0;
        }
    }
    if (a->ai->xai_Client && a->ai->xai_Client->xc_ArchiverName)
        xstrlcpy(a->type, (char *)a->ai->xai_Client->xc_ArchiverName, sizeof(a->type));
    return a;
}

void arc_close(ZArc *a)
{
    if (!a)
        return;
    if (a->lha)
        Close(a->lha);
    zip_close(&a->zip);
    if (a->ai) {
        xadFreeInfo(a->ai);
        xadFreeObjectA(a->ai, NULL);
    }
    FreeVec(a);
}

struct xadFileInfo *arc_files(ZArc *a)
{
    return a && a->ai ? a->ai->xai_FileInfo : NULL;
}

void arc_date(struct xadFileInfo *fi, struct DateStamp *ds)
{
    memset(ds, 0, sizeof(*ds));
    if (!(fi->xfi_Flags & XADFIF_NODATE))
        xadConvertDatesA(XADTAGS(XAD_DATEXADDATE, (ULONG)&fi->xfi_Date,
                                 XAD_GETDATEDATESTAMP, (ULONG)ds, TAG_DONE));
}

/* add one entry to the listing (shared with dir.c's format) */
static ZEntry *add(ZListing *l, const char *name, LONG nlen, BOOL dir, struct xadFileInfo *fi)
{
    ZEntry *e = AllocPooled(l->pool, sizeof(ZEntry));
    char tmp[32];
    if (!e)
        return NULL;
    memset(e, 0, sizeof(*e));
    if (!(e->name = AllocPooled(l->pool, nlen + 1)))
        return NULL;
    CopyMem((APTR)name, e->name, nlen);
    e->name[nlen] = 0;
    e->dtype = dir ? ST_USERDIR : ST_FILE;
    if (fi) {
        e->prot = fi->xfi_Protection;
        arc_date(fi, &e->date);
        if (fi->xfi_Comment && fi->xfi_Comment[0])
            e->comment = pool_strdup(l->pool, (char *)fi->xfi_Comment);
        if (!dir)
            e->size = fi->xfi_Size;
    } else
        e->prot = 0;
    e->kind = kind_from_name(e->name, e->dtype, e->prot);
    if (dir) {
        e->sizetxt = (STRPTR)"";
        l->ndirs++;
    } else {
        fmt_size(tmp, sizeof(tmp), e->size);
        e->sizetxt = pool_strdup(l->pool, tmp);
        l->nfiles++;
        l->totalsize += e->size;
    }
    if (fi && !(fi->xfi_Flags & XADFIF_NODATE)) {
        fmt_date(tmp, sizeof(tmp), &e->date);
        e->datetxt = pool_strdup(l->pool, tmp);
    } else
        e->datetxt = (STRPTR)"";
    if (!e->sizetxt || !e->datetxt)
        return NULL;
    if (l->count == l->cap) {
        ULONG ncap = l->cap ? l->cap * 2 : 128;
        ZEntry **n = AllocPooled(l->pool, ncap * sizeof(ZEntry *));
        if (!n)
            return NULL;
        if (l->ent)
            CopyMemQuick(l->ent, n, l->count * sizeof(ZEntry *));
        l->ent = n;
        l->cap = ncap;
    }
    l->ent[l->count++] = e;
    return e;
}

static ZEntry *find_dir(ZListing *l, const char *name, LONG nlen)
{
    ULONG i;
    for (i = 0; i < l->count; i++) {
        ZEntry *e = l->ent[i];
        if (e->dtype > 0 && !Strnicmp(e->name, (STRPTR)name, nlen) && !e->name[nlen])
            return e;
    }
    return NULL;
}

LONG arc_list(ZArc *a, const char *inner, ZListing *l)
{
    struct xadFileInfo *fi;
    char prefix[ZPATH_MAX];
    LONG plen;

    listing_free(l);
    if (!(l->pool = CreatePool(MEMF_ANY, 16384, 4096)))
        return l->error = ERROR_NO_FREE_STORE;
    if (inner[0])
        snprintf(prefix, sizeof(prefix), "%s/", inner);
    else
        prefix[0] = 0;
    plen = strlen(prefix);

    for (fi = arc_files(a); fi; fi = fi->xfi_Next) {
        const char *name = (const char *)fi->xfi_FileName, *rest, *slash;
        BOOL isdir = (fi->xfi_Flags & XADFIF_DIRECTORY) != 0;
        if (!name || (plen && Strnicmp((STRPTR)name, (STRPTR)prefix, plen)))
            continue;
        rest = name + plen;
        while (*rest == '/')
            rest++;
        if (!*rest)
            continue;
        if ((slash = strchr(rest, '/')) && slash[1]) {
            /* deeper entry: make sure its first folder is listed */
            if (!find_dir(l, rest, slash - rest) && !add(l, rest, slash - rest, TRUE, NULL))
                return l->error = ERROR_NO_FREE_STORE;
            continue;
        }
        {
            LONG n = slash ? slash - rest : (LONG)strlen(rest);
            ZEntry *d;
            if (isdir && (d = find_dir(l, rest, n))) {
                /* a synthesized folder: take the real attributes */
                d->prot = fi->xfi_Protection;
                arc_date(fi, &d->date);
                continue;
            }
            if (!add(l, rest, n, isdir || slash, fi))
                return l->error = ERROR_NO_FREE_STORE;
        }
    }
    return l->error = 0;
}

/* does the archive contain this inner folder? */
BOOL arc_has_dir(ZArc *a, const char *inner)
{
    struct xadFileInfo *fi;
    LONG n = strlen(inner);
    if (!n)
        return TRUE;
    for (fi = arc_files(a); fi; fi = fi->xfi_Next) {
        const char *name = (const char *)fi->xfi_FileName;
        if (name && !Strnicmp((STRPTR)name, (STRPTR)inner, n) && (name[n] == '/' ||
            (name[n] == 0 && (fi->xfi_Flags & XADFIF_DIRECTORY))))
            return TRUE;
    }
    return FALSE;
}

BOOL arc_has_file(ZArc *a, const char *inner)
{
    struct xadFileInfo *fi;
    for (fi = arc_files(a); fi; fi = fi->xfi_Next)
        if (fi->xfi_FileName && !(fi->xfi_Flags & XADFIF_DIRECTORY) &&
            !Stricmp(fi->xfi_FileName, (STRPTR)inner))
            return TRUE;
    return FALSE;
}

/* .lha and .zip files are unpacked here: XAD takes 0.15 s for each file on a 68020,
 * however small it is. What is not known here, and what does not come out
 * right, is left to XAD */
static long lha_rd(void *h, long pos, void *buf, long n)
{
    if (Seek((BPTR)h, pos, OFFSET_BEGINNING) < 0)
        return -1;
    return Read((BPTR)h, buf, n);
}

static int lha_wr(void *h, const unsigned char *buf, long n)
{
    return Write((BPTR)h, (APTR)buf, n) == n;
}

static BOOL lha_extract(ZArc *a, struct xadFileInfo *fi, BPTR out)
{
    LhaEntry e;
    long pos;
    if (a->kind != ARC_FILES || a->lhapos < 0 || !(fi->xfi_Flags & XADFIF_SEEKDATAPOS))
        return FALSE;
    memset(&e, 0, sizeof(e));
    if (!a->lha && !(a->lha = Open((STRPTR)a->path, MODE_OLDFILE))) {
        a->lhapos = -1;
        return FALSE;
    }
    /* mostly the one after the last one */
    for (pos = a->lhapos; ; pos = 0) {
        while (lha_entry(lha_rd, (void *)a->lha, pos, &e) > 0 && e.data < (long)fi->xfi_DataPos)
            pos = e.next;
        if (e.data == (long)fi->xfi_DataPos || !a->lhapos)
            break;
        a->lhapos = 0;
    }
    if (e.data != (long)fi->xfi_DataPos || e.osize != fi->xfi_Size || e.csize != fi->xfi_CrunchSize) {
        if (!pos)
            a->lhapos = -1;             /* no .lha at all */
        return FALSE;
    }
    a->lhapos = e.next;
    return lha_unpack(lha_rd, (void *)a->lha, &e, lha_wr, (void *)out) == NULL;
}

/* the same for .zip */
static BOOL zip_extract(ZArc *a, struct xadFileInfo *fi, BPTR out)
{
    ZipEntry e;
    if (a->kind != ARC_FILES || a->nozip || !(fi->xfi_Flags & XADFIF_SEEKDATAPOS) || (fi->xfi_Flags & XADFIF_CRYPTED))
        return FALSE;
    if (!a->zip.dir) {
        LONG size;
        a->nozip = TRUE;
        if (!a->lha && !(a->lha = Open((STRPTR)a->path, MODE_OLDFILE)))
            return FALSE;
        if (Seek(a->lha, 0, OFFSET_END) < 0 || (size = Seek(a->lha, 0, OFFSET_CURRENT)) < 22 ||
            !zip_open(lha_rd, (void *)a->lha, size, &a->zip))
            return FALSE;
        a->nozip = FALSE;
    }
    return zip_find(lha_rd, (void *)a->lha, &a->zip, fi->xfi_DataPos, fi->xfi_CrunchSize, fi->xfi_Size, &e) &&
           zip_unpack(lha_rd, (void *)a->lha, &e, lha_wr, (void *)out) == NULL;
}

LONG arc_extract_entry(ZArc *a, struct xadFileInfo *fi, const char *out)
{
    /* the file opened here: XAD asks the disk about it again and again.
     * Only when its folder is not there yet, XAD makes that and all */
    BPTR fh = Open((STRPTR)out, MODE_NEWFILE);
    LONG e;
    if (fh) {
        if (lha_extract(a, fi, fh))
            e = 0;
        else if (Seek(fh, 0, OFFSET_BEGINNING), zip_extract(a, fi, fh))
            e = SetFileSize(fh, 0, OFFSET_CURRENT) < 0 ? XADERR_OUTPUT : 0;
        else {
            Seek(fh, 0, OFFSET_BEGINNING);      /* over what may be there */
            SetFileSize(fh, 0, OFFSET_BEGINNING);
            e = xadFileUnArcA(a->ai, XADTAGS(XAD_ENTRYNUMBER, fi->xfi_EntryNumber,
                                             XAD_OUTFILEHANDLE, (ULONG)fh,
                                             TAG_DONE));
        }
        if (!Close(fh) && !e)
            e = XADERR_OUTPUT;                  /* the last of it did not fit */
        if (e)
            DeleteFile((STRPTR)out);            /* no half files */
    } else
        e = xadFileUnArcA(a->ai, XADTAGS(XAD_ENTRYNUMBER, fi->xfi_EntryNumber,
                                         XAD_OUTFILENAME, (ULONG)out,
                                         XAD_MAKEDIRECTORY, TRUE,
                                         XAD_OVERWRITE, TRUE,
                                         TAG_DONE));
    if (!e) {
        struct DateStamp ds;
        arc_date(fi, &ds);
        if (ds.ds_Days || ds.ds_Minute)
            SetFileDate((STRPTR)out, &ds);
        if (!fh || (fi->xfi_Protection & ~FIBF_ARCHIVE))    /* a new file has no bits set */
            SetProtection((STRPTR)out, fi->xfi_Protection & ~FIBF_ARCHIVE);
        if (fi->xfi_Comment && fi->xfi_Comment[0])
            SetComment((STRPTR)out, fi->xfi_Comment);
    }
    return e;
}

/* extract one file to T:Zorro/ (to open or preview it); out gets the path */
BOOL arc_extract_temp(ZArc *a, const char *inner, char *out, ULONG len)
{
    struct xadFileInfo *fi;
    for (fi = arc_files(a); fi; fi = fi->xfi_Next)
        if (fi->xfi_FileName && !Stricmp(fi->xfi_FileName, (STRPTR)inner) &&
            !(fi->xfi_Flags & XADFIF_DIRECTORY)) {
            temp_path(inner, out, len);
            return arc_extract_entry(a, fi, out) == 0;
        }
    return FALSE;
}

/* split "Work:a/b.lha/x/y" into the archive file and the inner path */
BOOL arc_split(const char *vpath, char *arcpath, ULONG alen, char *inner, ULONG ilen)
{
    char tmp[ZPATH_MAX];
    LONG n;

    xstrlcpy(tmp, vpath, sizeof(tmp));
    n = strlen(tmp);
    while (n > 0) {
        BPTR l;
        struct FileInfoBlock *fib;
        BOOL isfile = FALSE;
        while (n > 0 && tmp[n - 1] == '/')
            n--;
        tmp[n] = 0;
        if (n == 0 || tmp[n - 1] == ':')
            return FALSE;
        if ((l = Lock((STRPTR)tmp, SHARED_LOCK))) {
            if ((fib = AllocDosObject(DOS_FIB, NULL))) {
                if (Examine(l, fib))
                    isfile = fib->fib_DirEntryType < 0;
                FreeDosObject(DOS_FIB, fib);
            }
            UnLock(l);
            if (!isfile)
                return FALSE;           /* a real folder that has no such child */
            xstrlcpy(arcpath, tmp, alen);
            {
                const char *r = vpath + n;
                while (*r == '/') r++;
                xstrlcpy(inner, r, ilen);
                /* no trailing slash */
                n = strlen(inner);
                while (n > 0 && inner[n - 1] == '/')
                    inner[--n] = 0;
            }
            return TRUE;
        }
        /* cut the last component */
        while (n > 0 && tmp[n - 1] != '/' && tmp[n - 1] != ':')
            n--;
    }
    return FALSE;
}

/* ------------------------------------------------------------------ */
/* disk images: mounted with the OS 3.2 DAControl / trackfile.device   */

#define DA_UNITS 10
static BOOL da_ours[DA_UNITS];

static BOOL device_exists(const char *name)
{
    struct DosList *dl = LockDosList(LDF_DEVICES | LDF_READ);
    BOOL found = FindDosEntry(dl, (STRPTR)name, LDF_DEVICES) != NULL;
    UnLockDosList(LDF_DEVICES | LDF_READ);
    return found;
}

static LONG run_quiet(const char *cmd)
{
    BPTR nil = Open((STRPTR)"NIL:", MODE_NEWFILE);
    LONG rc = SystemTags((STRPTR)cmd, SYS_Input, (ULONG)nil, SYS_Output, 0, TAG_DONE);
    if (nil) Close(nil);
    return rc;
}

BOOL arc_is_mountable(const char *name)
{
    return str_endsi(name, ".adf") || str_endsi(name, ".hdf");
}

/* mount an image read-only; volpath receives "DAn:" */
BOOL arc_mount_image(const char *path, char *volpath, ULONG len)
{
    char cmd[ZPATH_MAX + 96], dev[8];
    int u, i;
    BPTR l;

    if (!(l = Lock((STRPTR)"C:DAControl", SHARED_LOCK)))
        return FALSE;
    UnLock(l);
    if (!(l = Lock((STRPTR)"DEVS:trackfile.device", SHARED_LOCK)))
        return FALSE;
    UnLock(l);
    /* DA9 downwards: the low units are what people mount by hand */
    for (u = DA_UNITS - 1; u >= 0; u--) {
        snprintf(dev, sizeof(dev), "DA%d", u);
        if (!device_exists(dev))
            break;
    }
    if (u < 0)
        return FALSE;
    snprintf(cmd, sizeof(cmd), "C:DAControl LOAD DEVICE=%s: \"%s\" WRITEPROTECTED=YES QUIET", dev, path);
    if (run_quiet(cmd) != 0)
        return FALSE;
    da_ours[u] = TRUE;
    snprintf(volpath, len, "%s:", dev);
    /* wait for the file system to come up (up to 3 s) */
    for (i = 0; i < 30; i++) {
        struct Process *me = (struct Process *)FindTask(NULL);
        APTR old = me->pr_WindowPtr;
        me->pr_WindowPtr = (APTR)-1;
        l = Lock((STRPTR)volpath, SHARED_LOCK);
        me->pr_WindowPtr = old;
        if (l) {
            UnLock(l);
            return TRUE;
        }
        Delay(5);
    }
    return TRUE;
}

void arc_unmount_all(void)
{
    int u;
    char cmd[64];
    for (u = 0; u < DA_UNITS; u++)
        if (da_ours[u]) {
            snprintf(cmd, sizeof(cmd), "C:DAControl EJECT DEVICE=DA%d: QUIET", u);
            run_quiet(cmd);
            da_ours[u] = FALSE;
        }
}

/* ------------------------------------------------------------------ */
/* the preview                                                         */

#define SHOW_MS  1500           /* a long one: what was found until then */
#define SHOW_XAD (2UL << 20)    /* bigger ones are not read by XAD for it */

typedef struct {
    ULONG files, drawers, packed, size;
    BOOL  cut;                  /* there is more */
    char *names;
    ULONG n, len;
} Sum;

static ULONG plus(ULONG a, ULONG b)
{
    return a + b < a ? 0xFFFFFFFF : a + b;
}

static void count(Sum *s, const char *name, BOOL dir, ULONG packed, ULONG size)
{
    ULONG l;
    if (name[0] == '.' && name[1] == '/')
        name += 2;                      /* (of a .tar) */
    if (!(l = strlen(name)))
        return;
    if (l && name[l - 1] == '/')
        dir = TRUE;
    if (dir) {
        s->drawers++;
        return;
    }
    s->files++;
    s->packed = plus(s->packed, packed);
    s->size = plus(s->size, size);
    if (l && s->n + l + 2 < s->len) {
        memcpy(s->names + s->n, name, l);
        s->n += l;
        s->names[s->n++] = '\n';
        s->names[s->n] = 0;
    } else
        s->len = s->n;          /* the first ones, without gaps */
}

#define BL(b, n) (((const ULONG *)(b))[n])

static BOOL block(BPTR fh, ULONG n, ULONG *b)
{
    return Seek(fh, n * 512, OFFSET_BEGINNING) >= 0 && Read(fh, b, 512) == 512;
}

/* the picture of an Amiga floppy disk: its name and what is at its top. XAD
 * does not read these, and to put it in a drive only for a look is too much */
static BOOL adf_details(BPTR fh, ULONG size, char *out, ULONG len)
{
    static const char *const fs[] = { "OFS", "FFS", "OFS, international", "FFS, international", "OFS, dir cache", "FFS, dir cache" };
    ULONG *b, *e, root = size / 1024, files = 0, drawers = 0, n = 0, i, hops = 0;
    char *names, name[32], vol[32];
    UBYTE boot[4];
    BOOL ok = FALSE, cut = FALSE;
    if ((size != 901120 && size != 1802240) || Seek(fh, 0, OFFSET_BEGINNING) < 0 || Read(fh, boot, 4) != 4 ||
        boot[0] != 'D' || boot[1] != 'O' || boot[2] != 'S' || boot[3] > 5)
        return FALSE;
    if (!(b = AllocVec(1024 + len, MEMF_ANY)))
        return FALSE;
    e = b + 128;
    names = (char *)(b + 256);
    names[0] = 0;
    if (block(fh, root, b) && BL(b, 0) == 2 && BL(b, 127) == 1) {
        UBYTE *v = (UBYTE *)b + 432;
        LONG l = v[0] > 30 ? 30 : v[0];
        memcpy(vol, v + 1, l);
        vol[l] = 0;
        ok = TRUE;
        for (i = 6; i < 78; i++) {
            ULONG at = BL(b, i);
            /* (a damaged chain may go round and round) */
            while (at && at < root * 2 && ++hops < 2000 && block(fh, at, e) && BL(e, 0) == 2) {
                LONG sec = (LONG)BL(e, 127);
                v = (UBYTE *)e + 432;
                l = v[0] > 30 ? 30 : v[0];
                memcpy(name, v + 1, l);
                name[l] = 0;
                if (sec > 0) drawers++;
                else files++;
                if (n + l + 3 < len - 200)
                    n += snprintf(names + n, len - 200 - n, "%s%s\n", name, sec > 0 ? "/" : "");
                at = BL(e, 124);
            }
            cut |= at != 0;
        }
        snprintf(out, len, "Disk \"%s\" (%s)\n%lu file%s, %lu drawer%s%s\n\n%s", vol, fs[boot[3]],
                 (unsigned long)files, files == 1 ? "" : "s", (unsigned long)drawers, drawers == 1 ? "" : "s",
                 cut ? "\nThe disk is damaged" : "", names);
    }
    FreeVec(b);
    return ok;
}

BOOL arc_details(const char *path, ULONG size, char *out, ULONG len)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR oldwin = me->pr_WindowPtr;
    char type[32] = "", a[24], b[24];
    ULONG t = zmillis(), head = 200;
    Sum s;
    BPTR fh;
    LhaEntry *e;

    memset(&s, 0, sizeof(s));
    if (len < head * 2 || !(e = AllocVec(sizeof(*e), MEMF_ANY)))
        return FALSE;
    s.names = out + head;       /* the head goes in front of them later */
    s.len = len - head;
    s.names[0] = 0;
    me->pr_WindowPtr = (APTR)-1;
    if ((fh = Open((STRPTR)path, MODE_OLDFILE))) {
        long pos = 0;
        ZipDir z;
        if (adf_details(fh, size, out, len)) {
            Close(fh);
            FreeVec(e);
            me->pr_WindowPtr = oldwin;
            return TRUE;
        }
        memset(e, 0, sizeof(*e));
        if (lha_entry(lha_rd, (void *)fh, 0, e) > 0) {
            strcpy(type, "LhA");
            while (lha_entry(lha_rd, (void *)fh, pos, e) > 0 && e->next > pos) {
                count(&s, e->name, !strcmp(e->method, "-lhd-"), e->csize, e->osize);
                pos = e->next;
                if (zmillis() - t > SHOW_MS) {
                    s.cut = (ULONG)pos + 1 < size;
                    break;
                }
            }
        } else if (size < 0x7FFFFFFF && zip_open(lha_rd, (void *)fh, size, &z)) {
            unsigned long cs, os;
            int latin;
            strcpy(type, "Zip");
            while (zip_next(&z, &pos, e->name, sizeof(e->name), &latin, &cs, &os)) {
                if (!latin) {
                    char l1[256];
                    net_from_utf8(e->name, l1, sizeof(l1));
                    strcpy(e->name, l1);
                }
                count(&s, e->name, FALSE, cs, os);
            }
            zip_close(&z);
        }
        Close(fh);
    }
    FreeVec(e);
    if (!type[0] && size <= SHOW_XAD && arc_available()) {
        LONG err;
        ZArc *arc = arc_open(path, &err);
        struct xadFileInfo *fi;
        if (arc) {
            xstrlcpy(type, arc->type[0] ? arc->type : "Archive", sizeof(type));
            for (fi = arc_files(arc); fi; fi = fi->xfi_Next)
                count(&s, fi->xfi_FileName ? (char *)fi->xfi_FileName : "?", (fi->xfi_Flags & XADFIF_DIRECTORY) != 0,
                      fi->xfi_CrunchSize, fi->xfi_Size);
            arc_close(arc);
        }
    }
    me->pr_WindowPtr = oldwin;
    if (!type[0])
        return FALSE;
    fmt_size(a, sizeof(a), s.size);
    fmt_size(b, sizeof(b), size);
    {
        ULONG n = snprintf(out, head, "%s, %s%lu file%s\nUnpacked: %s%s\nPacked: %s", type, s.cut ? "more than " : "",
                           (unsigned long)s.files, s.files == 1 ? "" : "s", s.cut ? "more than " : "", a, b);
        /* (the packed bytes of a disk image say nothing) */
        if (!s.cut && s.size && s.size != 0xFFFFFFFF && size < s.size)
            n += size < s.size / 100 ? snprintf(out + n, head - n, " (<1%%)") :
                 snprintf(out + n, head - n, " (%lu%%)", (unsigned long)(size < 40000000 ? size * 100 / s.size : size / (s.size / 100)));
        n += snprintf(out + n, head - n, "\n\n");
        memmove(out + n, s.names, s.n + 1);
        if (s.files && s.n == 0)
            out[n] = 0;
    }
    return TRUE;
}
