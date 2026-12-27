/*
 * Zorro - Set as Wallpaper / Change Wallpaper: writes the Workbench part of
 * WBPattern.prefs the way Prefs/WBPattern does, so Workbench and the Zorro
 * desktop both follow it. The other parts (drawers, screen) are kept.
 */
#include <exec/memory.h>
#include <dos/dos.h>
#include <libraries/asl.h>
#include <libraries/iffparse.h>
#include <prefs/prefhdr.h>
#include <prefs/wbpattern.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/asl.h>
#include <string.h>

#include "zorro.h"
#include "desktop.h"

#ifndef ID_PTRN
#define ID_PTRN MAKE_ID('P', 'T', 'R', 'N')
#endif
#define WP_FILE "Sys/WBPattern.prefs"
#define WP_MAX  65536

static UBYTE *read_prefs(LONG *len)
{
    BPTR fh = Open((STRPTR)"ENV:" WP_FILE, MODE_OLDFILE);
    UBYTE *buf = NULL;
    LONG n;
    *len = 0;
    if (!fh)
        return NULL;
    Seek(fh, 0, OFFSET_END);
    n = Seek(fh, 0, OFFSET_BEGINNING);
    if (n > 12 && n <= WP_MAX && (buf = AllocVec(n, MEMF_ANY))) {
        if (Read(fh, buf, n) != n || *(ULONG *)buf != ID_FORM || *(ULONG *)(buf + 8) != ID_PREF) {
            FreeVec(buf);
            buf = NULL;
        } else
            *len = n;
    }
    Close(fh);
    return buf;
}

/* the new file: path for the Workbench backdrop, the rest as it was */
static UBYTE *build(const char *path, LONG *outlen)
{
    LONG len, pos = 12, o = 12, plen = strlen(path);
    UBYTE *old = read_prefs(&len);
    UBYTE *b = AllocVec(len + plen + 128, MEMF_ANY | MEMF_CLEAR);
    UWORD flags = WBPF_PLACEMENT_SCALE | WBPF_DITHER_BEST | WBPF_PRECISION_EXACT;
    struct WBPatternPrefs *wp;

    if (!b) {
        if (old) FreeVec(old);
        return NULL;
    }
    if (!old) {
        *(ULONG *)(b + o) = ID_PRHD;
        *(ULONG *)(b + o + 4) = sizeof(struct PrefHeader);
        o += 8 + sizeof(struct PrefHeader);
    }
    while (old && pos + 8 <= len) {
        ULONG id = *(ULONG *)(old + pos), l = *(ULONG *)(old + pos + 4);
        LONG total;
        if (l > (ULONG)(len - pos - 8))
            break;
        total = 8 + l;
        wp = (struct WBPatternPrefs *)(old + pos + 8);
        if (id == ID_PTRN && l >= sizeof(*wp) && wp->wbp_Which == WBP_ROOT) {
            /* a picture already: keep how it is placed */
            if (!(wp->wbp_Flags & WBPF_PATTERN))
                flags = wp->wbp_Flags;
        } else {
            CopyMem(old + pos, b + o, total);
            o += (total + 1) & ~1;
        }
        pos += (total + 1) & ~1;
    }
    if (old)
        FreeVec(old);
    *(ULONG *)(b + o) = ID_PTRN;
    *(ULONG *)(b + o + 4) = sizeof(*wp) + plen;
    wp = (struct WBPatternPrefs *)(b + o + 8);
    wp->wbp_Which = WBP_ROOT;
    wp->wbp_Flags = flags;
    wp->wbp_DataLength = plen;
    CopyMem((APTR)path, wp + 1, plen);
    o += (8 + sizeof(*wp) + plen + 1) & ~1;
    *(ULONG *)b = ID_FORM;
    *(ULONG *)(b + 4) = o - 8;
    *(ULONG *)(b + 8) = ID_PREF;
    *outlen = o;
    return b;
}

static BOOL write_file(const char *name, const UBYTE *b, LONG len)
{
    BPTR fh;
    BOOL ok;
    if (!strncmp(name, "ENVARC:", 7))
        return safe_write(name, (const char *)b, len);
    /* IPrefs watches this one: written in place, as Prefs programs do */
    if (!(fh = Open((STRPTR)name, MODE_NEWFILE)))
        return FALSE;
    ok = Write(fh, (APTR)b, len) == len;
    return Close(fh) && ok;
}

/* the picture the Workbench backdrop uses now, "" if none */
static void current(char *out, ULONG size)
{
    LONG len, pos = 12;
    UBYTE *old = read_prefs(&len);
    out[0] = 0;
    while (old && pos + 8 <= len) {
        ULONG id = *(ULONG *)(old + pos), l = *(ULONG *)(old + pos + 4);
        struct WBPatternPrefs *wp = (struct WBPatternPrefs *)(old + pos + 8);
        if (l > (ULONG)(len - pos - 8))
            break;
        if (id == ID_PTRN && l >= sizeof(*wp) && wp->wbp_Which == WBP_ROOT &&
            !(wp->wbp_Flags & WBPF_PATTERN) && wp->wbp_DataLength <= l - sizeof(*wp))
            xstrlcpy(out, (char *)(wp + 1), wp->wbp_DataLength + 1 < size ? wp->wbp_DataLength + 1 : size);
        pos += 8 + ((l + 1) & ~1);
    }
    if (old)
        FreeVec(old);
}

static BOOL ask_file(struct Window *w, char *path, ULONG size)
{
    struct Library *AslBase;
    struct FileRequester *fr;
    char file[ZNAME_MAX];
    BOOL picked = FALSE;

    xstrlcpy(file, (char *)FilePart((STRPTR)path), sizeof(file));
    if (path[0])
        *PathPart((STRPTR)path) = 0;
    else
        xstrlcpy(path, WALL_DIR, size);
    if (!(AslBase = OpenLibrary((STRPTR)"asl.library", 39)))
        return FALSE;
    if ((fr = AllocAslRequestTags(ASL_FileRequest,
                                  ASLFR_Screen, (ULONG)zscr,
                                  ASLFR_TitleText, (ULONG)"Change Wallpaper: pick a picture",
                                  ASLFR_InitialDrawer, (ULONG)path,
                                  ASLFR_InitialFile, (ULONG)file,
                                  ASLFR_PositiveText, (ULONG)"Use",
                                  ASLFR_RejectIcons, TRUE,
                                  TAG_DONE))) {
        if (AslRequestTags(fr, ASLFR_Window, (ULONG)w, TAG_DONE) && fr->fr_File[0]) {
            xstrlcpy(path, (char *)fr->fr_Drawer, size);
            picked = AddPart((STRPTR)path, fr->fr_File, size);
        }
        FreeAslRequest(fr);
    }
    CloseLibrary(AslBase);
    return picked;
}

/* use a picture file as the wallpaper, now and after a restart */
BOOL wallpaper_set(const char *path)
{
    char full[ZPATH_MAX];
    LONG len;
    UBYTE *b;
    BOOL ok;
    BPTR lock = Lock((STRPTR)path, SHARED_LOCK);

    if (!lock) {
        gui_message("Wallpaper", "The picture could not be found.");
        return FALSE;
    }
    /* with the volume's name: assigns may not be there yet at start */
    if (!NameFromLock(lock, (STRPTR)full, sizeof(full)))
        xstrlcpy(full, path, sizeof(full));
    UnLock(lock);
    if (strlen(full) > 250) {
        gui_message("Wallpaper", "The picture's path is too long.");
        return FALSE;
    }
    if (!zpicture_ok(full)) {
        gui_message("Wallpaper", "This file is not a picture that the\n"
                                 "system's DataTypes can show.");
        return FALSE;
    }
    if (!(b = build(full, &len)))
        return FALSE;
    ok = write_file("ENVARC:" WP_FILE, b, len);
    ok = write_file("ENV:" WP_FILE, b, len) && ok;      /* the change is seen here */
    FreeVec(b);
    if (!ok)
        gui_message("Wallpaper", "The setting could not be saved.");
    return ok;
}

/* pick a picture by its looks (wallwin.c), or with the file requester when that window does not open */
BOOL wallpaper_pick(struct Window *w)
{
    char path[ZPATH_MAX];
    int r;

    current(path, sizeof(path));
    if ((r = wallpaper_window(path, sizeof(path))) < 0)
        r = ask_file(w, path, sizeof(path));
    return r > 0 && wallpaper_set(path);
}
