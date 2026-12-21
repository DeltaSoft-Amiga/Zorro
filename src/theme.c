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
const char *theme_volume_key(const char *vol)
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
            return theme_icon(theme_volume_key(vol));
        if (own->do_Type == WBDRAWER)
            return theme_icon("folder");
    }
    if (kind == KIND_VOLUME && vol)
        return theme_icon(theme_volume_key(vol));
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

/* the themes in PROGDIR:Themes; returns how many fit */
int theme_list(char names[][32], int max)
{
    static struct FileInfoBlock fib __attribute__((aligned(4)));
    BPTR lk = Lock((STRPTR)"PROGDIR:Themes", SHARED_LOCK);
    int n = 0;
    if (!lk)
        return 0;
    if (Examine(lk, &fib))
        while (n < max && ExNext(lk, &fib))
            if (fib.fib_DirEntryType > 0)
                xstrlcpy(names[n++], fib.fib_FileName, 32);
    UnLock(lk);
    {
        /* in alphabetical order */
        int i, j;
        char t[32];
        for (i = 1; i < n; i++)
            for (j = i; j > 0 && Stricmp((STRPTR)names[j - 1], (STRPTR)names[j]) > 0; j--) {
                memcpy(t, names[j], 32);
                memcpy(names[j], names[j - 1], 32);
                memcpy(names[j - 1], t, 32);
            }
    }
    return n;
}
