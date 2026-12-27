/*
 * Zorro - directory listings: reading (ExAll), kinds, sorting.
 */
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/exall.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/icon.h>
#include <proto/utility.h>
#include <string.h>

#include "zorro.h"

#define POOL_PUDDLE 16384
#define POOL_THRESH 4096

/* ------------------------------------------------------------------ */
/* kinds                                                               */

static const char *kind_names[KIND_COUNT] = {
    "Folder", "File", "Text", "Image", "Audio", "Video", "Archive",
    "Disk image", "Program", "Script", "Library", "Font", "Document",
    "Icon", "Link", "Drive"
};

const char *kind_name(int kind)
{
    return (kind >= 0 && kind < KIND_COUNT) ? kind_names[kind] : "File";
}

struct ExtKind { const char *ext; UBYTE kind; };

/* sorted by nothing in particular; short and scanned linearly */
static const struct ExtKind ext_table[] = {
    /* text and source */
    {"txt",KIND_TEXT},{"readme",KIND_TEXT},{"asc",KIND_TEXT},{"me",KIND_TEXT},
    {"md",KIND_TEXT},{"log",KIND_TEXT},{"nfo",KIND_TEXT},{"diz",KIND_TEXT},
    {"c",KIND_TEXT},{"h",KIND_TEXT},{"cpp",KIND_TEXT},{"s",KIND_TEXT},
    {"asm",KIND_TEXT},{"i",KIND_TEXT},{"e",KIND_TEXT},{"py",KIND_TEXT},
    {"json",KIND_TEXT},{"xml",KIND_TEXT},{"ini",KIND_TEXT},{"cfg",KIND_TEXT},
    {"conf",KIND_TEXT},{"csv",KIND_TEXT},{"cd",KIND_TEXT},{"ct",KIND_TEXT},
    {"sfd",KIND_TEXT},{"fd",KIND_TEXT},{"mk",KIND_TEXT},{"history",KIND_TEXT},
    {"doc",KIND_DOCUMENT},
    /* images */
    {"iff",KIND_IMAGE},{"ilbm",KIND_IMAGE},{"lbm",KIND_IMAGE},{"png",KIND_IMAGE},
    {"jpg",KIND_IMAGE},{"jpeg",KIND_IMAGE},{"gif",KIND_IMAGE},{"bmp",KIND_IMAGE},
    {"tga",KIND_IMAGE},{"tif",KIND_IMAGE},{"tiff",KIND_IMAGE},{"pcx",KIND_IMAGE},
    {"webp",KIND_IMAGE},{"svg",KIND_IMAGE},{"ham",KIND_IMAGE},{"pic",KIND_IMAGE},
    {"brush",KIND_IMAGE},{"ico",KIND_IMAGE},
    /* audio */
    {"mod",KIND_AUDIO},{"8svx",KIND_AUDIO},{"wav",KIND_AUDIO},{"mp3",KIND_AUDIO},
    {"aiff",KIND_AUDIO},{"aif",KIND_AUDIO},{"ogg",KIND_AUDIO},{"flac",KIND_AUDIO},
    {"med",KIND_AUDIO},{"mmd0",KIND_AUDIO},{"mmd1",KIND_AUDIO},{"xm",KIND_AUDIO},
    {"s3m",KIND_AUDIO},{"it",KIND_AUDIO},{"sid",KIND_AUDIO},{"snd",KIND_AUDIO},
    {"ahx",KIND_AUDIO},{"p61",KIND_AUDIO},{"sng",KIND_AUDIO},{"mid",KIND_AUDIO},
    /* video */
    {"anim",KIND_VIDEO},{"avi",KIND_VIDEO},{"mpg",KIND_VIDEO},{"mpeg",KIND_VIDEO},
    {"mp4",KIND_VIDEO},{"mov",KIND_VIDEO},{"cdxl",KIND_VIDEO},{"flc",KIND_VIDEO},
    {"fli",KIND_VIDEO},{"mkv",KIND_VIDEO},{"anm",KIND_VIDEO},
    /* archives */
    {"lha",KIND_ARCHIVE},{"lzh",KIND_ARCHIVE},{"lzx",KIND_ARCHIVE},{"zip",KIND_ARCHIVE},
    {"rar",KIND_ARCHIVE},{"7z",KIND_ARCHIVE},{"tar",KIND_ARCHIVE},{"gz",KIND_ARCHIVE},
    {"tgz",KIND_ARCHIVE},{"bz2",KIND_ARCHIVE},{"xz",KIND_ARCHIVE},{"z",KIND_ARCHIVE},
    {"arc",KIND_ARCHIVE},{"zoo",KIND_ARCHIVE},{"run",KIND_ARCHIVE},{"xpk",KIND_ARCHIVE},
    {"lzma",KIND_ARCHIVE},
    /* disk images */
    {"adf",KIND_DISKIMAGE},{"adz",KIND_DISKIMAGE},{"dms",KIND_DISKIMAGE},
    {"hdf",KIND_DISKIMAGE},{"hdz",KIND_DISKIMAGE},{"iso",KIND_DISKIMAGE},
    {"img",KIND_DISKIMAGE},{"ipf",KIND_DISKIMAGE},{"dsk",KIND_DISKIMAGE},
    {"warp",KIND_DISKIMAGE},{"cue",KIND_DISKIMAGE},
    /* scripts */
    {"rexx",KIND_SCRIPT},{"rx",KIND_SCRIPT},{"sh",KIND_SCRIPT},{"script",KIND_SCRIPT},
    {"bat",KIND_SCRIPT},{"lua",KIND_SCRIPT},
    /* system modules */
    {"library",KIND_LIBRARY},{"device",KIND_LIBRARY},{"class",KIND_LIBRARY},
    {"datatype",KIND_LIBRARY},{"gadget",KIND_LIBRARY},{"image",KIND_LIBRARY},
    {"resource",KIND_LIBRARY},{"catalog",KIND_LIBRARY},{"o",KIND_LIBRARY},
    {"a",KIND_LIBRARY},{"usbclass",KIND_LIBRARY},
    /* fonts */
    {"font",KIND_FONT},{"otag",KIND_FONT},{"ttf",KIND_FONT},{"otf",KIND_FONT},
    /* documents */
    {"pdf",KIND_DOCUMENT},{"guide",KIND_DOCUMENT},{"html",KIND_DOCUMENT},
    {"htm",KIND_DOCUMENT},{"docx",KIND_DOCUMENT},{"ps",KIND_DOCUMENT},
    {"rtf",KIND_DOCUMENT},{"odt",KIND_DOCUMENT},{"epub",KIND_DOCUMENT},
    {"xls",KIND_DOCUMENT},{"amigaguide",KIND_DOCUMENT},{"pptx",KIND_DOCUMENT},
    /* icons */
    {"info",KIND_INFO},
    {0,0}
};

int kind_from_name(const char *name, LONG dtype, ULONG prot)
{
    const char *dot = NULL, *s;
    const struct ExtKind *k;

    if (dtype > 0)
        return (dtype == ST_SOFTLINK || dtype == ST_LINKDIR) ? KIND_LINKDIR : KIND_DIR;

    for (s = name; *s; s++)
        if (*s == '.')
            dot = s;
    if (dot && dot[1]) {
        char ext[12];
        int i;
        for (i = 0; i < 11 && dot[1 + i]; i++) {
            char c = dot[1 + i];
            ext[i] = (c >= 'A' && c <= 'Z') ? c + 32 : c;
        }
        ext[i] = 0;
        if (!dot[1 + i])
            for (k = ext_table; k->ext; k++)
                if (k->ext[0] == ext[0] && !strcmp(k->ext, ext))
                    return k->kind;
    }
    if (prot & FIBF_SCRIPT)
        return KIND_SCRIPT;
    /* well known names */
    if (!strcmp(name, "Startup-Sequence") || !strcmp(name, "User-Startup") ||
        !strcmp(name, "Startup-sequence"))
        return KIND_SCRIPT;
    return KIND_FILE;
}

/* refine the kind of an unknown file from its first bytes */
BOOL sniff_kind(ZEntry *e, const char *dirpath)
{
    char path[ZPATH_MAX];
    UBYTE b[32];
    LONG n, i, printable = 0;
    BPTR fh;
    ULONG w0;

    e->flags |= ZEF_SNIFFED;
    if (e->dtype > 0 || e->size == 0)
        return FALSE;
    path_join(path, sizeof(path), dirpath, e->name);
    if (!(fh = Open(path, MODE_OLDFILE)))
        return FALSE;
    n = Read(fh, b, sizeof(b));
    Close(fh);
    if (n < 4)
        return FALSE;

    w0 = ((ULONG)b[0] << 24) | ((ULONG)b[1] << 16) | ((ULONG)b[2] << 8) | b[3];
    if (w0 == 0x000003F3UL)                              { e->kind = KIND_EXEC; return TRUE; }
    if (w0 == 0x000003E7UL)                              { e->kind = KIND_LIBRARY; return TRUE; }
    if (w0 == 0x464F524DUL && n >= 12) {                 /* FORM */
        if (!memcmp(b + 8, "ILBM", 4) || !memcmp(b + 8, "ACBM", 4) ||
            !memcmp(b + 8, "PBM ", 4) || !memcmp(b + 8, "DEEP", 4) ||
            !memcmp(b + 8, "RGB8", 4) || !memcmp(b + 8, "RGBN", 4))
            e->kind = KIND_IMAGE;
        else if (!memcmp(b + 8, "8SVX", 4) || !memcmp(b + 8, "AIFF", 4) ||
                 !memcmp(b + 8, "MAUD", 4) || !memcmp(b + 8, "16SV", 4))
            e->kind = KIND_AUDIO;
        else if (!memcmp(b + 8, "ANIM", 4))
            e->kind = KIND_VIDEO;
        else if (!memcmp(b + 8, "FTXT", 4))
            e->kind = KIND_TEXT;
        else if (!memcmp(b + 8, "SMUS", 4))
            e->kind = KIND_AUDIO;
        return TRUE;
    }
    if (b[0] == 'P' && b[1] == 'K' && b[2] == 3 && b[3] == 4)        { e->kind = KIND_ARCHIVE; return TRUE; }
    if (n >= 7 && b[2] == '-' && b[3] == 'l' && (b[4] == 'h' || b[4] == 'z') && b[6] == '-')
                                                          { e->kind = KIND_ARCHIVE; return TRUE; }
    if (b[0] == 0x1F && (b[1] == 0x8B || b[1] == 0x9D))  { e->kind = KIND_ARCHIVE; return TRUE; }
    if (!memcmp(b, "Rar!", 4) || !memcmp(b, "BZh", 3) || !memcmp(b, "LZX", 3) ||
        (b[0] == '7' && b[1] == 'z' && b[2] == 0xBC))   { e->kind = KIND_ARCHIVE; return TRUE; }
    if (!memcmp(b, "DMS!", 4))                           { e->kind = KIND_DISKIMAGE; return TRUE; }
    if (!memcmp(b, "DOS", 3) && b[3] < 8 && (e->size == 901120 || e->size == 1802240))
                                                          { e->kind = KIND_DISKIMAGE; return TRUE; }
    if (b[0] == 0x89 && !memcmp(b + 1, "PNG", 3))        { e->kind = KIND_IMAGE; return TRUE; }
    if (b[0] == 0xFF && b[1] == 0xD8 && b[2] == 0xFF)    { e->kind = KIND_IMAGE; return TRUE; }
    if (!memcmp(b, "GIF8", 4) || (b[0] == 'B' && b[1] == 'M' && e->size > 54))
                                                          { e->kind = KIND_IMAGE; return TRUE; }
    if (!memcmp(b, "%PDF", 4))                           { e->kind = KIND_DOCUMENT; return TRUE; }
    if (n >= 9 && (!memcmp(b, "@database", 9) || !memcmp(b, "@DATABASE", 9)))
                                                          { e->kind = KIND_DOCUMENT; return TRUE; }
    if (!memcmp(b, "/*", 2) && n > 8) {                  /* ARexx scripts start with a comment */
        e->kind = KIND_SCRIPT;
        return TRUE;
    }
    for (i = 0; i < n; i++) {
        UBYTE c = b[i];
        if (c == 9 || c == 10 || c == 13 || c == 27 || (c >= 32 && c != 127))
            printable++;
    }
    if (printable == n) {
        e->kind = KIND_TEXT;
        return TRUE;
    }
    return FALSE;
}

/* ------------------------------------------------------------------ */
/* listings                                                            */

void listing_init(ZListing *l)
{
    memset(l, 0, sizeof(*l));
}

void listing_free(ZListing *l)
{
    ULONG i;
    for (i = 0; i < l->count; i++) {
        if (l->ent[i]->icon)
            FreeDiskObject(l->ent[i]->icon);
        thumb_free(l->ent[i]->thumb);
    }
    if (l->pool)
        DeletePool(l->pool);
    memset(l, 0, sizeof(*l));
}

static BOOL listing_add(ZListing *l, ZEntry *e)
{
    if (l->count == l->cap) {
        ULONG ncap = l->cap ? l->cap * 2 : 128;
        ZEntry **n = AllocPooled(l->pool, ncap * sizeof(ZEntry *));
        if (!n)
            return FALSE;
        if (l->ent)
            CopyMemQuick(l->ent, n, l->count * sizeof(ZEntry *));
        /* the old array stays in the pool until the listing is freed */
        l->ent = n;
        l->cap = ncap;
    }
    l->ent[l->count++] = e;
    return TRUE;
}

/* case-insensitive hash of a name (for matching .info files) */
static ULONG name_hash(const char *s, LONG len)
{
    ULONG h = 5381;
    while (len-- > 0) {
        UBYTE c = *s++;
        if (c >= 'A' && c <= 'Z') c += 32;
        h = (h << 5) + h + c;
    }
    return h;
}

/* mark entries that have a matching "<name>.info" */
static void match_icons(ZListing *l)
{
    ULONG nb = 64, i;
    ZEntry **tab;

    while (nb < l->count * 2)
        nb <<= 1;
    if (!(tab = AllocPooled(l->pool, nb * sizeof(ZEntry *))))
        return;
    memset(tab, 0, nb * sizeof(ZEntry *));
    for (i = 0; i < l->count; i++) {
        ZEntry *e = l->ent[i];
        ULONG h;
        if (e->kind == KIND_INFO)
            continue;
        h = name_hash(e->name, strlen(e->name)) & (nb - 1);
        while (tab[h]) h = (h + 1) & (nb - 1);
        tab[h] = e;
    }
    for (i = 0; i < l->count; i++) {
        ZEntry *e = l->ent[i];
        LONG len;
        ULONG h;
        if (e->kind != KIND_INFO)
            continue;
        len = strlen(e->name) - 5;
        if (len <= 0)
            continue;
        h = name_hash(e->name, len) & (nb - 1);
        while (tab[h]) {
            ZEntry *f = tab[h];
            if ((LONG)strlen(f->name) == len && !Strnicmp(f->name, e->name, len)) {
                f->flags |= ZEF_HASINFO;
                break;
            }
            h = (h + 1) & (nb - 1);
        }
        /* Workbench shows these too, and opens them by their tool */
        if (!tab[h] && Stricmp(e->name, (STRPTR)"Disk.info"))
            e->flags |= ZEF_LONEICON | ZEF_HASINFO;
    }
}

/* a soft link says nothing about what it leads to: a file (or nothing at
 * all) is not to be opened as a folder */
static void follow_link(BPTR dir, struct ExAllData *ed)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
    APTR win = me->pr_WindowPtr;
    BPTR old = CurrentDir(dir), l;
    me->pr_WindowPtr = (APTR)-1;                /* no "please insert volume" */
    if (!(l = Lock(ed->ed_Name, SHARED_LOCK))) {
        ed->ed_Type = ST_LINKFILE;
        ed->ed_Size = 0;
    } else {
        if (fib && Examine(l, fib) && fib->fib_DirEntryType < 0) {
            ed->ed_Type = ST_LINKFILE;
            ed->ed_Size = fib->fib_Size;
            ed->ed_Prot = fib->fib_Protection;
        }
        UnLock(l);
    }
    me->pr_WindowPtr = win;
    CurrentDir(old);
    if (fib)
        FreeDosObject(DOS_FIB, fib);
}

LONG listing_read(ZListing *l, const char *path)
{
    struct ExAllControl *eac;
    struct ExAllData *buf, *ed;
    BPTR lock;
    BOOL more;
    LONG err = 0;
    const ULONG bufsize = 16384;

    listing_free(l);
    if (!(l->pool = CreatePool(MEMF_ANY, POOL_PUDDLE, POOL_THRESH)))
        return l->error = ERROR_NO_FREE_STORE;

    if (!(lock = Lock((STRPTR)path, SHARED_LOCK)))
        return l->error = IoErr();

    eac = AllocDosObject(DOS_EXALLCONTROL, NULL);
    buf = AllocVec(bufsize, MEMF_ANY);
    if (!eac || !buf) {
        err = ERROR_NO_FREE_STORE;
        goto done;
    }
    eac->eac_LastKey = 0;
    eac->eac_MatchString = NULL;
    eac->eac_MatchFunc = NULL;

    do {
        more = ExAll(lock, buf, bufsize, ED_COMMENT, eac);
        if (!more && IoErr() != ERROR_NO_MORE_ENTRIES) {
            err = IoErr();
            break;
        }
        if (eac->eac_Entries == 0)
            continue;
        for (ed = buf; ed; ed = ed->ed_Next) {
            /* the entry and its texts in one piece: faster, and smaller */
            char sz[24], dt[32], *s;
            BOOL isdir;
            ULONG nl = strlen((char *)ed->ed_Name) + 1, sl = 0, dl, cl = 0;
            struct DateStamp ds;
            ZEntry *e;
            if (ed->ed_Type == ST_SOFTLINK)
                follow_link(lock, ed);
            isdir = ed->ed_Type > 0;
            ds.ds_Days = ed->ed_Days;
            ds.ds_Minute = ed->ed_Mins;
            ds.ds_Tick = ed->ed_Ticks;
            fmt_date(dt, sizeof(dt), &ds);
            dl = strlen(dt) + 1;
            if (!isdir) {
                fmt_size(sz, sizeof(sz), ed->ed_Size);
                sl = strlen(sz) + 1;
            }
            if (ed->ed_Comment && ed->ed_Comment[0])
                cl = strlen((char *)ed->ed_Comment) + 1;
            if (!(e = AllocPooled(l->pool, sizeof(ZEntry) + nl + sl + dl + cl))) {
                err = ERROR_NO_FREE_STORE;
                break;
            }
            memset(e, 0, sizeof(*e));
            s = (char *)(e + 1);
            e->name = (STRPTR)memcpy(s, ed->ed_Name, nl);
            s += nl;
            e->datetxt = (STRPTR)memcpy(s, dt, dl);
            s += dl;
            e->sizetxt = isdir ? (STRPTR)"" : (STRPTR)memcpy(s, sz, sl);
            s += sl;
            if (cl)
                e->comment = (STRPTR)memcpy(s, ed->ed_Comment, cl);
            e->date = ds;
            e->dtype = ed->ed_Type;
            e->prot = ed->ed_Prot;
            e->size = ed->ed_Type > 0 ? 0 : ed->ed_Size;
            if (e->dtype == ST_SOFTLINK || e->dtype == ST_LINKDIR || e->dtype == ST_LINKFILE)
                e->flags |= ZEF_LINK;
            e->kind = kind_from_name(e->name, e->dtype, e->prot);
            if (isdir)
                l->ndirs++;
            else {
                l->nfiles++;
                if (l->totalsize + e->size >= l->totalsize)
                    l->totalsize += e->size;
            }
            if (!listing_add(l, e)) {
                err = ERROR_NO_FREE_STORE;
                break;
            }
        }
        if (err) {
            /* stop the scan properly */
            if (more) {
                eac->eac_LastKey = 0;
                ExAllEnd(lock, buf, bufsize, ED_COMMENT, eac);
            }
            break;
        }
    } while (more);

    match_icons(l);

done:
    if (buf) FreeVec(buf);
    if (eac) FreeDosObject(DOS_EXALLCONTROL, eac);
    UnLock(lock);
    return l->error = err;
}

/* ------------------------------------------------------------------ */
/* sorting: stable merge sort on the pointer array, folders first      */

static int   sort_by;
static BOOL  sort_rev;

static int cmp_entry(const ZEntry *a, const ZEntry *b)
{
    int r = 0;
    BOOL da = a->dtype > 0, db = b->dtype > 0;

    if (da != db)
        return da ? -1 : 1;                 /* folders first, always */

    switch (sort_by) {
    case SORT_SIZE:
        if (a->size != b->size)
            r = a->size < b->size ? -1 : 1;
        break;
    case SORT_TYPE:
        if (a->kind != b->kind)
            r = strcmp(kind_name(a->kind), kind_name(b->kind));
        break;
    case SORT_DATE:
        if (a->date.ds_Days != b->date.ds_Days)
            r = a->date.ds_Days < b->date.ds_Days ? -1 : 1;
        else if (a->date.ds_Minute != b->date.ds_Minute)
            r = a->date.ds_Minute < b->date.ds_Minute ? -1 : 1;
        else if (a->date.ds_Tick != b->date.ds_Tick)
            r = a->date.ds_Tick < b->date.ds_Tick ? -1 : 1;
        break;
    }
    if (!r)
        r = natcmp(a->name, b->name);
    return sort_rev ? -r : r;
}

static void msort(ZEntry **a, ZEntry **tmp, ULONG n)
{
    ULONG mid, i, j, k;

    if (n < 2)
        return;
    if (n <= 8) {                         /* insertion sort for short runs */
        for (i = 1; i < n; i++) {
            ZEntry *x = a[i];
            j = i;
            while (j > 0 && cmp_entry(a[j - 1], x) > 0) {
                a[j] = a[j - 1];
                j--;
            }
            a[j] = x;
        }
        return;
    }
    mid = n / 2;
    msort(a, tmp, mid);
    msort(a + mid, tmp, n - mid);
    if (cmp_entry(a[mid - 1], a[mid]) <= 0)
        return;                           /* already in order */
    CopyMemQuick(a, tmp, mid * sizeof(ZEntry *));
    i = 0; j = mid; k = 0;
    while (i < mid && j < n)
        a[k++] = cmp_entry(tmp[i], a[j]) <= 0 ? tmp[i++] : a[j++];
    while (i < mid)
        a[k++] = tmp[i++];
}

void listing_sort(ZListing *l, int by, BOOL rev)
{
    ZEntry **tmp;

    if (l->count < 2)
        return;
    sort_by = by;
    sort_rev = rev;
    if ((tmp = AllocVec((l->count / 2 + 1) * sizeof(ZEntry *), MEMF_ANY))) {
        msort(l->ent, tmp, l->count);
        FreeVec(tmp);
    }
}
