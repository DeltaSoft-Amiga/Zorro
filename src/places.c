/*
 * Zorro - the "Places" sidebar: standard places, volumes, bookmarks.
 */
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <graphics/text.h>
#include <gadgets/listbrowser.h>
#include <reaction/reaction_macros.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/listbrowser.h>
#include <utility/hooks.h>
#include <clib/alib_protos.h>
#include <string.h>
#include <stdio.h>

#include "zorro.h"
#include "icons16.h"
#include "net.h"

#define MAX_PLACES 48

struct Place {
    char  label[40];
    char  path[ZPATH_MAX / 2];
    WORD  icon;          /* -1 = section header */
};

/* each window has its own list */
struct PlState {
    struct Place places[MAX_PLACES];
    LONG nplaces;
    struct List pnodes;
};
#define PS ((struct PlState *)zcur->pl)
static struct Hook phook;

static struct ColumnInfo pcols[] = {
    { 22, (STRPTR)"", CIF_FIXED },
    { 100, (STRPTR)"", CIF_WEIGHTED },
    { -1, (STRPTR)~0, -1 }
};

static ULONG place_render(struct Hook *h, struct Node *node, struct LBDrawMsg *msg)
{
    struct Place *pl = NULL;
    struct Rectangle *b = &msg->lbdm_Bounds;
    if (msg->lbdm_MethodID != LB_DRAW)
        return LBCB_UNKNOWN;
    GetListBrowserNodeAttrs(node, LBNA_UserData, (ULONG)&pl, TAG_DONE);
    if (pl && pl->icon >= 0) {
        WORD x = b->MinX + ((b->MaxX - b->MinX + 1) - 16) / 2;
        WORD y = b->MinY + ((b->MaxY - b->MinY + 1) - 16) / 2;
        const char *key = zi_theme_key(pl->icon);
        LONG l = strlen(pl->path);
        SetDrMd(msg->lbdm_RastPort, JAM1);
        if (ztheme[0]) {
            if ((pl->icon == ZI_DRIVE || pl->icon == ZI_FLOPPY || pl->icon == ZI_RAM) &&
                l && pl->path[l - 1] == ':')
                key = theme_volume_key(pl->path);
            else if (!strcmp(pl->path, VIRT_DESKTOP_PATH))
                key = "user-desktop";
        }
        if (!theme_draw16(msg->lbdm_RastPort, key, x, y))
            icon_draw(msg->lbdm_RastPort, pl->icon, x, y);
    }
    return LBCB_OK;
}

static void add_place(const char *label, const char *path, WORD icon)
{
    struct Place *pl;
    if (PS->nplaces >= MAX_PLACES)
        return;
    pl = &PS->places[PS->nplaces++];
    xstrlcpy(pl->label, label, sizeof(pl->label));
    xstrlcpy(pl->path, path, sizeof(pl->path));
    pl->icon = icon;
}

static BOOL exists(const char *path)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR old = me->pr_WindowPtr;
    BPTR l;
    me->pr_WindowPtr = (APTR)-1;
    l = Lock((STRPTR)path, SHARED_LOCK);
    me->pr_WindowPtr = old;
    if (l) UnLock(l);
    return l != 0;
}

static void collect(void)
{
    struct DosList *dl;
    char names[24][34];
    int nv = 0, i;
    BPTR fh;

    PS->nplaces = 0;
    add_place("Places", "", -1);
    add_place("System", "SYS:", ZI_HOME);
    add_place("Desktop", VIRT_DESKTOP_PATH, ZI_FOLDER);
    add_place("RAM Disk", "RAM:", ZI_RAM);
    if (exists("Work:"))
        add_place("Work", "Work:", ZI_DRIVE);
    if (exists("SYS:Programs"))
        add_place("Programs", "SYS:Programs", ZI_FOLDER);
    if (exists("SYS:Utilities"))
        add_place("Utilities", "SYS:Utilities", ZI_FOLDER);
    if (exists("SYS:Prefs"))
        add_place("Prefs", "SYS:Prefs", ZI_FOLDER);

    /* volumes: copy names first, no DOS I/O while the list is locked */
    dl = LockDosList(LDF_VOLUMES | LDF_READ);
    while ((dl = NextDosEntry(dl, LDF_VOLUMES)) && nv < 24) {
        UBYTE *b = (UBYTE *)BADDR(dl->dol_Name);
        int l;
        if (!dl->dol_Task || !b)
            continue;
        l = b[0] > 31 ? 31 : b[0];
        memcpy(names[nv], b + 1, l);
        names[nv][l] = 0;
        nv++;
    }
    UnLockDosList(LDF_VOLUMES | LDF_READ);

    add_place("Devices", VIRT_DEVICES_PATH, -1);
    for (i = 0; i < nv; i++) {
        char path[40];
        snprintf(path, sizeof(path), "%s:", names[i]);
        add_place(names[i], path,
                  !strcmp(names[i], "Ram Disk") ? ZI_RAM :
                  (!strncmp(names[i], "DF", 2) || !strcmp(names[i], "Empty")) ? ZI_FLOPPY :
                  ZI_DRIVE);
    }

    /* bookmarks: one path per line in ENVARC:Zorro/Bookmarks */
    if ((fh = Open("ENVARC:Zorro/Bookmarks", MODE_OLDFILE))) {
        char line[ZPATH_MAX / 2];
        BOOL first = TRUE;
        while (FGets(fh, line, sizeof(line))) {
            LONG l = strlen(line);
            while (l && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = 0;
            if (!l)
                continue;
            if (first) {
                add_place("Bookmarks", "", -1);
                first = FALSE;
            }
            if (url_is_remote(line)) {
                ZUrl u;
                if (url_parse(line, &u))
                    add_place(u.host, line, ZI_NETWORK);
            } else
                add_place(path_file(line)[0] ? path_file(line) : line, line, ZI_BOOKMARK);
        }
        Close(fh);
    }
}

static void build(void)
{
    struct Node *n;
    LONG i;

    while ((n = RemHead(&PS->pnodes)))
        FreeListBrowserNode(n);
    for (i = 0; i < PS->nplaces; i++) {
        struct Place *pl = &PS->places[i];
        if (pl->icon < 0)
            n = AllocListBrowserNode(2,
                    LBNA_UserData, (ULONG)pl,
                    LBNA_Flags, pl->path[0] ? 0 : LBFLG_READONLY,
                    LBNA_Column, 0, LBNCA_Text, (ULONG)"",
                    LBNA_Column, 1, LBNCA_Text, (ULONG)pl->label,
                                    LBNCA_FGPen, zdri ? zdri->dri_Pens[HIGHLIGHTTEXTPEN] : 2,
                    TAG_DONE);
        else
            n = AllocListBrowserNode(2,
                    LBNA_UserData, (ULONG)pl,
                    LBNA_Column, 0, LBNCA_RenderHook, (ULONG)&phook,
                                    LBNCA_HookHeight, 16,
                    LBNA_Column, 1, LBNCA_Text, (ULONG)pl->label,
                    TAG_DONE);
        if (n)
            AddTail(&PS->pnodes, n);
    }
}

Object *places_create(void)
{
    if (!zcur->pl && !(zcur->pl = AllocVec(sizeof(struct PlState), MEMF_ANY | MEMF_CLEAR)))
        return NULL;
    NewList(&PS->pnodes);
    phook.h_Entry = (APTR)HookEntry;
    phook.h_SubEntry = (APTR)place_render;
    collect();
    DBG("places %d", PS->nplaces);
    build();
    return zplaces = ListBrowserObject,
        GA_ID, 100,                     /* GID_PLACES, see gui.c */
        GA_RelVerify, TRUE,
        LISTBROWSER_ColumnInfo, (ULONG)pcols,
        LISTBROWSER_Labels, (ULONG)&PS->pnodes,
        LISTBROWSER_ShowSelected, TRUE,
        LISTBROWSER_AutoWheel, TRUE,
        LISTBROWSER_Spacing, 2,
    End;
}

static void refresh_one(void)
{
    if (!zplaces || !zcur->pl)
        return;
    SetGadgetAttrs((struct Gadget *)zplaces, zwin, NULL, LISTBROWSER_Labels, ~0UL, TAG_DONE);
    collect();
    build();
    SetGadgetAttrs((struct Gadget *)zplaces, zwin, NULL,
                   LISTBROWSER_Labels, (ULONG)&PS->pnodes,
                   LISTBROWSER_Selected, -1, TAG_DONE);
}

/* all windows */
void places_refresh(void)
{
    ZWinCtx *cur = zcur, *c;
    FOR_WINDOWS(c) {
        zcur = c;
        refresh_one();
    }
    zcur = cur;
}

BOOL places_path(LONG index, char *buf, ULONG len)
{
    struct Node *n;
    LONG i = 0;
    for (n = PS->pnodes.lh_Head; n->ln_Succ; n = n->ln_Succ, i++)
        if (i == index) {
            struct Place *pl = NULL;
            GetListBrowserNodeAttrs(n, LBNA_UserData, (ULONG)&pl, TAG_DONE);
            if (!pl || !pl->path[0])
                return FALSE;
            xstrlcpy(buf, pl->path, len);
            return TRUE;
        }
    return FALSE;
}

/* the current window's list */
void places_free(void)
{
    struct Node *n;
    if (!zcur->pl)
        return;
    while ((n = RemHead(&PS->pnodes)))
        FreeListBrowserNode(n);
    FreeVec(zcur->pl);
    zcur->pl = NULL;
}

/* cheap fingerprint of the mounted volumes, to notice disk changes */
ULONG places_volhash(void)
{
    struct DosList *dl;
    ULONG h = 0;
    dl = LockDosList(LDF_VOLUMES | LDF_READ);
    while ((dl = NextDosEntry(dl, LDF_VOLUMES))) {
        UBYTE *b = (UBYTE *)BADDR(dl->dol_Name);
        int i;
        if (!dl->dol_Task || !b)
            continue;
        for (i = 1; i <= b[0]; i++)
            h = h * 31 + b[i];
        h = h * 7 + 1;
    }
    UnLockDosList(LDF_VOLUMES | LDF_READ);
    return h;
}
