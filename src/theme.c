/*
 * Zorro - icon themes
 *
 * A theme is a folder of .info icons named after the freedesktop icon
 * names (folder.info, drive-harddisk.info, text-x-generic.info...), made
 * from a GNOME, XFCE, Cinnamon or KDE theme by tools/mktheme.py and
 * tools/amiga/zmktheme. Themes live in PROGDIR:Themes/<name>.
 *
 * With a theme on, its images replace the default icons, and the own
 * icons of drawers, disks, the trashcan and documents; programs keep the
 * icons their authors drew.
 */
#include <exec/memory.h>
#include <dos/dosextens.h>
#include <workbench/workbench.h>
#include <workbench/icon.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/icon.h>
#include <proto/utility.h>
#include <string.h>
#include <stdio.h>

#include "zorro.h"

char ztheme[32];                /* "" = Amiga icons */

static const char *keys[] = {
    "folder", "user-trash", "drive-harddisk", "media-floppy", "drive-optical",
    "media-memory", "drive-removable-media", "network-workgroup", "text-x-generic",
    "unknown", "image-x-generic", "audio-x-generic", "video-x-generic",
    "package-x-generic", "application-x-cd-image", "application-x-executable",
    "text-x-script", "application-x-sharedlib", "font-x-generic",
    "x-office-document", "application-pdf", "user-home", "computer", "folder-remote",
    "text-html", "user-desktop",
    NULL
};
#define NKEYS (sizeof(keys) / sizeof(keys[0]) - 1)
static struct DiskObject *tobj[2][NKEYS];    /* [0] big, [1] 16 px */
static BOOL ttried[2][NKEYS];

/* the theme's image for a kind of file */
static const char *kind_key(int kind)
{
    switch (kind) {
    case KIND_DIR: case KIND_LINKDIR: return "folder";
    case KIND_TEXT:      return "text-x-generic";
    case KIND_IMAGE:     return "image-x-generic";
    case KIND_AUDIO:     return "audio-x-generic";
    case KIND_VIDEO:     return "video-x-generic";
    case KIND_ARCHIVE:   return "package-x-generic";
    case KIND_DISKIMAGE: return "application-x-cd-image";
    case KIND_EXEC:      return "application-x-executable";
    case KIND_SCRIPT:    return "text-x-script";
    case KIND_LIBRARY:   return "application-x-sharedlib";
    case KIND_FONT:      return "font-x-generic";
    case KIND_DOCUMENT:  return "x-office-document";
    case KIND_VOLUME:    return "drive-harddisk";
    default:             return "unknown";
    }
}

static struct DiskObject *load_key(const char *key, int small)
{
    int i;
    if (!ztheme[0] || !key)
        return NULL;
    for (i = 0; keys[i]; i++)
        if (!strcmp(keys[i], key)) {
            if (!ttried[small][i]) {
                char path[96];
                /* a render hook may run in input.device (a window is made
                 * larger): no disk access there, the next one loads it */
                if (FindTask(NULL)->tc_Node.ln_Type != NT_PROCESS)
                    return NULL;
                ttried[small][i] = TRUE;
                snprintf(path, sizeof(path), "PROGDIR:Themes/%s/%s%s", ztheme, small ? "16/" : "", key);
                tobj[small][i] = GetIconTags((STRPTR)path,
                                             ICONGETA_FailIfUnavailable, TRUE,
                                             ICONGETA_Screen, (ULONG)zscr,
                                             TAG_DONE);
            }
            return tobj[small][i];
        }
    return NULL;
}

struct DiskObject *theme_icon(const char *key)
{
    return load_key(key, 0);
}

/* the theme's 16 px image (lists, sidebar) */
struct DiskObject *theme_icon16(const char *key)
{
    return load_key(key, 1);
}

const char *theme_kind_key(int kind)
{
    return kind_key(kind);
}

/* the kind of drive behind a volume: "media-floppy" for DF0: ... */
static const char *volume_key(const char *vol)
{
    struct DosList *dl;
    struct MsgPort *task = NULL;
    char dev[32];
    const char *key = "drive-harddisk";
    LONG n = strlen(vol);

    if (!Strnicmp((STRPTR)vol, (STRPTR)"RAM", 3) && (n == 4 || !Stricmp((STRPTR)vol, (STRPTR)"Ram Disk:")))
        return "media-memory";
    dev[0] = 0;
    dl = LockDosList(LDF_VOLUMES | LDF_DEVICES | LDF_READ);
    {
        struct DosList *v = dl;
        while ((v = NextDosEntry(v, LDF_VOLUMES))) {
            UBYTE *b = (UBYTE *)BADDR(v->dol_Name);
            if (b && b[0] == n - 1 && !Strnicmp((STRPTR)(b + 1), (STRPTR)vol, n - 1)) {
                task = v->dol_Task;
                break;
            }
        }
        if (task) {
            v = dl;
            while ((v = NextDosEntry(v, LDF_DEVICES))) {
                UBYTE *b = (UBYTE *)BADDR(v->dol_Name);
                if (v->dol_Task == task && b) {
                    LONG l = b[0] < sizeof(dev) - 1 ? b[0] : sizeof(dev) - 1;
                    memcpy(dev, b + 1, l);
                    dev[l] = 0;
                    break;
                }
            }
        }
    }
    UnLockDosList(LDF_VOLUMES | LDF_DEVICES | LDF_READ);
    if (!Strnicmp((STRPTR)dev, (STRPTR)"DF", 2))
        key = "media-floppy";
    else if (!Strnicmp((STRPTR)dev, (STRPTR)"CD", 2))
        key = "drive-optical";
    else if (!Strnicmp((STRPTR)dev, (STRPTR)"USB", 3) || !Strnicmp((STRPTR)dev, (STRPTR)"PCMCIA", 6) ||
             !Strnicmp((STRPTR)dev, (STRPTR)"CF", 2))
        key = "drive-removable-media";
    else if (!Strnicmp((STRPTR)dev, (STRPTR)"SMB", 3) || !Strnicmp((STRPTR)dev, (STRPTR)"NET", 3))
        key = "network-workgroup";
    return key;
}

/* What is known already, for drawing: a render hook holds the window's
 * layers or runs in input.device, and must not wait for the DOS list */
#define NVOLS 32
static struct { char name[32]; const char *key; } vols[NVOLS];
static UWORD volnext;

const char *theme_volume_known(const char *vol)
{
    int i;
    for (i = 0; i < NVOLS; i++)
        if (vols[i].key && !Stricmp((STRPTR)vols[i].name, (STRPTR)vol))
            return vols[i].key;
    return "drive-harddisk";
}

const char *theme_volume_key(const char *vol)
{
    const char *key = volume_key(vol);
    int i;
    if (strlen(vol) >= sizeof(vols[0].name))
        return key;
    for (i = 0; i < NVOLS; i++)
        if (vols[i].key && !Stricmp((STRPTR)vols[i].name, (STRPTR)vol)) {
            vols[i].key = key;
            return key;
        }
    Forbid();
    strcpy(vols[volnext].name, vol);
    vols[volnext].key = key;
    Permit();
    volnext = (volnext + 1) % NVOLS;
    return key;
}

/* the image to draw instead of an object's own or default icon; NULL:
 * keep that one. own is the object's .info (or NULL), vol its volume
 * name ("Work:") for disks. */
struct DiskObject *theme_for(int kind, struct DiskObject *own, const char *vol)
{
    if (!ztheme[0])
        return NULL;
    if (own) {
        if (own->do_Type == WBTOOL || own->do_Type == WBKICK || own->do_Type == WBAPPICON)
            return NULL;
        if (own->do_Type == WBGARBAGE)
            return theme_icon("user-trash");
        if (own->do_Type == WBDISK && vol)
            return theme_icon(theme_volume_known(vol));
        if (own->do_Type == WBDRAWER)
            return theme_icon("folder");
    }
    if (kind == KIND_VOLUME && vol)
        return theme_icon(theme_volume_known(vol));
    if (kind == KIND_EXEC && own)
        return NULL;
    return theme_icon(kind_key(kind));
}

void theme_free(void)
{
    int i, s;
    for (s = 0; s < 2; s++)
        for (i = 0; i < (int)NKEYS; i++) {
            if (tobj[s][i])
                FreeDiskObject(tobj[s][i]);
            tobj[s][i] = NULL;
            ttried[s][i] = FALSE;
        }
}

void theme_set(const char *name)
{
    theme_free();
    xstrlcpy(ztheme, name ? name : "", sizeof(ztheme));
}

/* the themes in PROGDIR:Themes in alphabetical order; returns how many fit.
 * All are read and sorted first: the first "max" of them, not any "max" */
int theme_list(char names[][32], int max)
{
    static struct FileInfoBlock fib __attribute__((aligned(4)));
    static char all[ZTHEMES_ALL][32];
    BPTR lk = Lock((STRPTR)"PROGDIR:Themes", SHARED_LOCK);
    int n = 0, i, j;
    char t[32];
    if (!lk)
        return 0;
    if (Examine(lk, &fib))
        while (ExNext(lk, &fib))
            if (fib.fib_DirEntryType > 0 && Strnicmp(fib.fib_FileName, (STRPTR)"zorro-theme.", 12)) {
                /* past ZTHEMES_ALL: keep the ones that come first */
                if (n < ZTHEMES_ALL)
                    xstrlcpy(all[n++], fib.fib_FileName, 32);
                else if (Stricmp(fib.fib_FileName, (STRPTR)all[n - 1]) < 0)
                    xstrlcpy(all[n - 1], fib.fib_FileName, 32);
                else
                    continue;
                for (j = n - 1; j > 0 && Stricmp((STRPTR)all[j - 1], (STRPTR)all[j]) > 0; j--) {
                    memcpy(t, all[j], 32);
                    memcpy(all[j], all[j - 1], 32);
                    memcpy(all[j - 1], t, 32);
                }
            }
    UnLock(lk);
    if (n > max)
        n = max;
    for (i = 0; i < n; i++)
        if (names[i] != all[i])
            memcpy(names[i], all[i], 32);
    return n;
}

/* ---- installing a theme ----
 * A .ztheme file (made by tools/mkztheme.py) holds a whole theme:
 *   "ZTP1", name (length byte + text), licence (length long + text), then
 *   sections: folder (length byte + text: "" or "16"), "ZTB1", number of
 *   icons (long), and the icons as tools/mktheme.py describes them.
 * It is written to a drawer of its own first and takes the place of an
 * older one only when it is complete. */
#define TNEW "PROGDIR:Themes/zorro-theme.new"
#define TOLD "PROGDIR:Themes/zorro-theme.old"

static BOOL rd(BPTR fh, void *buf, LONG n)
{
    return Read(fh, buf, n) == n;
}

/* a short text; FALSE: longer than it may be, or a sign no file name has */
static BOOL rd_name(BPTR fh, char *out, ULONG len)
{
    UBYTE n;
    ULONG i;
    if (!rd(fh, &n, 1) || n >= len || (n && !rd(fh, out, n)))
        return FALSE;
    out[n] = 0;
    for (i = 0; i < n; i++)
        if (out[i] == '/' || out[i] == ':' || (UBYTE)out[i] < 32)
            return FALSE;
    return TRUE;
}

static BOOL exists(const char *path)
{
    BPTR lk = Lock((STRPTR)path, SHARED_LOCK);
    if (lk)
        UnLock(lk);
    return lk != 0;
}

/* a theme's drawer with all in it (a theme is two levels deep) */
static void drop(const char *dir, int depth)
{
    struct FileInfoBlock *fib;
    char path[160];
    BPTR lk;
    if (depth > 3 || !(fib = AllocDosObject(DOS_FIB, NULL)))
        return;
    for (;;) {
        /* from the start each time: ExNext and DeleteFile do not mix */
        BOOL got = FALSE;
        if (!(lk = Lock((STRPTR)dir, SHARED_LOCK)))
            break;
        if (Examine(lk, fib) && ExNext(lk, fib)) {
            snprintf(path, sizeof(path), "%s/%s", dir, (char *)fib->fib_FileName);
            got = TRUE;
        }
        UnLock(lk);
        if (!got)
            break;
        if (fib->fib_DirEntryType > 0)
            drop(path, depth + 1);
        else {
            SetProtection((STRPTR)path, 0);
            DeleteFile((STRPTR)path);
        }
        if (exists(path))
            break;                      /* in use or write protected */
    }
    FreeDosObject(DOS_FIB, fib);
    DeleteFile((STRPTR)dir);
}

static BPTR open_theme(const char *file, char *name, char *err, ULONG errlen)
{
    UBYTE m[4];
    BPTR fh = Open((STRPTR)file, MODE_OLDFILE);
    if (!fh) {
        snprintf(err, errlen, "\"%s\" could not be opened.", (char *)FilePart((STRPTR)file));
        return 0;
    }
    if (!rd(fh, m, 4) || memcmp(m, "ZTP1", 4) || !rd_name(fh, name, 32) || !name[0]) {
        snprintf(err, errlen, "\"%s\" is not a Zorro icon theme.", (char *)FilePart((STRPTR)file));
        Close(fh);
        return 0;
    }
    return fh;
}

int theme_peek(const char *file, char *name, char *err, ULONG errlen)
{
    char path[96];
    BPTR fh = open_theme(file, name, err, errlen);
    if (!fh)
        return 0;
    Close(fh);
    snprintf(path, sizeof(path), "PROGDIR:Themes/%s", name);
    return exists(path) ? 2 : 1;
}

/* one icon out of the file, written as dir/<name>.info */
static BOOL one_icon(BPTR fh, const char *dir, BOOL *disk)
{
    char name[32], path[96];
    UBYTE type;
    UWORD whn[3];
    ULONG n, size;
    UBYTE *mem;
    struct DiskObject *dob;
    BOOL ok = FALSE;

    if (!rd_name(fh, name, sizeof(name)) || !name[0] || !rd(fh, &type, 1) || !rd(fh, whn, 6))
        return FALSE;
    n = whn[2];
    size = (ULONG)whn[0] * whn[1];
    if (type < WBDISK || type > WBGARBAGE || !size || whn[0] > 256 || whn[1] > 256 || n < 2 || n > 256)
        return FALSE;
    if (!(mem = AllocVec(n * 6 + size, MEMF_ANY)))
        return FALSE;
    if (rd(fh, mem, n * 6 + size)) {
        ULONG i;
        for (i = 0; i < size && mem[n * 6 + i] < n; i++)
            ;
        if (i == size && (dob = GetIconTags(NULL, ICONGETA_GetDefaultType, type, TAG_DONE))) {
            IconControl(dob,
                        ICONCTRLA_SetWidth, whn[0],
                        ICONCTRLA_SetHeight, whn[1],
                        ICONCTRLA_SetPaletteSize1, n,
                        ICONCTRLA_SetPalette1, (ULONG)mem,
                        ICONCTRLA_SetImageData1, (ULONG)(mem + n * 6),
                        ICONCTRLA_SetTransparentColor1, 0,
                        ICONCTRLA_SetPaletteSize2, n,
                        ICONCTRLA_SetPalette2, (ULONG)(mem + n * 3),
                        ICONCTRLA_SetImageData2, (ULONG)(mem + n * 6),
                        ICONCTRLA_SetTransparentColor2, 0,
                        ICONCTRLA_SetFrameless, TRUE,
                        TAG_DONE);
            dob->do_CurrentX = dob->do_CurrentY = NO_ICON_POSITION;
            snprintf(path, sizeof(path), "%s/%s", dir, name);
            ok = PutIconTags((STRPTR)path, dob, ICONPUTA_NotifyWorkbench, FALSE,
                             ICONPUTA_DropPlanarIconImage, TRUE, TAG_DONE);
            if (!ok)
                *disk = TRUE;
            FreeDiskObject(dob);
        }
    }
    FreeVec(mem);
    return ok;
}

static BOOL mkdir1(const char *path)
{
    BPTR lk = CreateDir((STRPTR)path);
    if (lk)
        UnLock(lk);
    return lk != 0;
}

static BOOL install(const char *file, char *err, ULONG errlen)
{
    char name[32], sub[16], dir[96], lic[96];
    UBYTE nl, m[4];
    ULONG len, count, made = 0;
    UBYTE *text = NULL;
    BOOL ok = TRUE, disk = FALSE;
    BPTR fh = open_theme(file, name, err, errlen);

    if (!fh)
        return FALSE;
    if (!exists("PROGDIR:Themes"))
        mkdir1("PROGDIR:Themes");
    if (exists(TNEW))
        drop(TNEW, 0);                  /* of a try that was cut short */
    if (!mkdir1(TNEW)) {
        snprintf(err, errlen, "The drawer for the theme could not be made.\nIs the disk write protected or full?");
        Close(fh);
        return FALSE;
    }
    if (!rd(fh, &len, 4) || len > 200000 || (len && (!(text = AllocVec(len, MEMF_ANY)) || !rd(fh, text, len))))
        ok = FALSE;
    while (ok && Read(fh, &nl, 1) == 1) {
        if (nl >= sizeof(sub) || (nl && !rd(fh, sub, nl))) {
            ok = FALSE;
            break;
        }
        sub[nl] = 0;
        if ((nl && strcmp(sub, "16")) || !rd(fh, m, 4) || memcmp(m, "ZTB1", 4) || !rd(fh, &count, 4) || count > 200) {
            ok = FALSE;
            break;
        }
        snprintf(dir, sizeof(dir), nl ? TNEW "/%s" : TNEW, sub);
        if (nl && !exists(dir) && !mkdir1(dir))
            ok = FALSE, disk = TRUE;
        for (; ok && count; count--, made++)
            ok = one_icon(fh, dir, &disk);
    }
    Close(fh);
    if (ok && made) {
        BOOL had;
        snprintf(dir, sizeof(dir), "PROGDIR:Themes/%s", name);
        if (exists(TOLD))
            drop(TOLD, 0);
        had = exists(dir) && Rename((STRPTR)dir, (STRPTR)TOLD);
        if (!Rename((STRPTR)TNEW, (STRPTR)dir)) {
            if (had)
                Rename((STRPTR)TOLD, (STRPTR)dir);
            ok = FALSE;
            disk = TRUE;
        } else {
            if (had)
                drop(TOLD, 0);
            snprintf(lic, sizeof(lic), "PROGDIR:Themes/%s.license", name);
            if (len && (fh = Open((STRPTR)lic, MODE_NEWFILE))) {
                Write(fh, text, len);
                Close(fh);
            }
        }
    } else
        ok = FALSE;
    if (text)
        FreeVec(text);
    if (!ok) {
        drop(TNEW, 0);
        snprintf(err, errlen, disk ? "The theme could not be written.\nIs the disk full or write protected?"
                                   : "The theme file is damaged or incomplete.");
    }
    return ok;
}

/* without the system's "Volume is full" or "write protected" requesters:
 * the install fails at once and says so itself */
BOOL theme_install(const char *file, char *err, ULONG errlen)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR old = me->pr_WindowPtr;
    BOOL ok;
    me->pr_WindowPtr = (APTR)-1;
    ok = install(file, err, errlen);
    me->pr_WindowPtr = old;
    return ok;
}

/* ---- taking a theme out ---- */

static BOOL good_name(const char *name)
{
    return name && name[0] && !strchr(name, '/') && !strchr(name, ':') &&
           Strnicmp((STRPTR)name, (STRPTR)"zorro-theme.", 12);
}

BOOL theme_exists(const char *name)
{
    char path[96];
    if (!good_name(name))
        return FALSE;
    snprintf(path, sizeof(path), "PROGDIR:Themes/%s", name);
    return exists(path);
}

/* the theme's drawer and its licence; the theme must not be in use */
BOOL theme_remove(const char *name)
{
    char path[96];
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR old = me->pr_WindowPtr;
    BOOL ok;
    if (!theme_exists(name))
        return FALSE;
    me->pr_WindowPtr = (APTR)-1;
    snprintf(path, sizeof(path), "PROGDIR:Themes/%s.license", name);
    DeleteFile((STRPTR)path);
    snprintf(path, sizeof(path), "PROGDIR:Themes/%s", name);
    drop(path, 0);
    ok = !exists(path);
    me->pr_WindowPtr = old;
    return ok;
}
