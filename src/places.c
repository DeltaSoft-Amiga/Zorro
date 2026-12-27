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
#include <proto/utility.h>
#include <utility/hooks.h>
#include <clib/alib_protos.h>
#include <string.h>
#include <stdio.h>

#include "zorro.h"
#include "utext.h"
#include "icons16.h"

#define BM_FILE "ENVARC:Zorro/Bookmarks"
#define PL_SPACE (zcompact ? 0 : 2)     /* between rows */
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
        WORD y = b->MinY + ((b->MaxY - b->MinY + 1) - ZICONH) / 2;
        const char *key = zi_theme_key(pl->icon);
        LONG l = strlen(pl->path);
        SetDrMd(msg->lbdm_RastPort, JAM1);
        if (ztheme[0]) {
            if ((pl->icon == ZI_DRIVE || pl->icon == ZI_FLOPPY || pl->icon == ZI_RAM) &&
                l && pl->path[l - 1] == ':')
                key = theme_volume_known(pl->path);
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
    if (icon == ZI_DRIVE || icon == ZI_FLOPPY || icon == ZI_RAM)
        theme_volume_key(pl->path);     /* looked up now, for place_render */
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
    if ((fh = safe_read(BM_FILE))) {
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

/* a name that the system's font cannot write */
static ULONG name_draw(struct Hook *h, struct Node *node, struct LBDrawMsg *msg)
{
    struct RastPort *rp = msg->lbdm_RastPort;
    struct Rectangle *b = &msg->lbdm_Bounds;
    struct Place *pl = NULL;
    (void)h;
    if (msg->lbdm_MethodID != LB_DRAW)
        return LBCB_UNKNOWN;
    GetListBrowserNodeAttrs(node, LBNA_UserData, (ULONG)&pl, TAG_DONE);
    if (!pl)
        return LBCB_OK;
    SetAPen(rp, zdri ? zdri->dri_Pens[msg->lbdm_State == LBR_SELECTED ? FILLTEXTPEN : TEXTPEN] : 1);
    SetDrMd(rp, JAM1);
    Move(rp, b->MinX, b->MinY + (b->MaxY - b->MinY + 1 - rp->TxHeight) / 2 + rp->TxBaseline);
    ut_text(rp, pl->label, ut_fit(rp, pl->label, strlen(pl->label), b->MaxX - b->MinX + 1));
    return LBCB_OK;
}
static struct Hook nhook = { { NULL, NULL }, (ULONG (*)())HookEntry, (ULONG (*)())name_draw, NULL };

static void build(void)
{
    struct Node *n;
    LONG i;

    while ((n = RemHead(&PS->pnodes)))
        FreeListBrowserNode(n);
    for (i = 0; i < PS->nplaces; i++) {
        struct Place *pl = &PS->places[i];
        BOOL wide = ut_wide(pl->label, strlen(pl->label));
        if (wide)
            ut_prepare(zdri && zdri->dri_Font ? zdri->dri_Font : zscr->RastPort.Font, pl->label, strlen(pl->label));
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
                                    LBNCA_HookHeight, ZICONH,
                    LBNA_Column, 1, wide ? LBNCA_RenderHook : LBNCA_Text, wide ? (ULONG)&nhook : (ULONG)pl->label,
                                    wide ? LBNCA_HookHeight : TAG_IGNORE, ZICONH,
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
        LISTBROWSER_Spacing, PL_SPACE,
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

/* ------------------------------------------------------------------ */
/* hit test, kinds, bookmarks                                          */

/* the row of window c's places list at window position x,y, -1 for none,
 * -2 for the list's empty space below the last row */
LONG places_hit(ZWinCtx *c, WORD x, WORD y)
{
    struct Gadget *g;
    struct Window *w;
    struct PlState *ps = (struct PlState *)c->pl;
    struct Node *n;
    LONG top = 0, row = 0, fh, yy;
    if (!c || !c->places || !ps || !(w = c->win))
        return -1;
    g = (struct Gadget *)c->places;
    if (x < g->LeftEdge || x >= g->LeftEdge + g->Width - 18 ||
        y < g->TopEdge + 2 || y >= g->TopEdge + g->Height - 2)
        return -1;
    fh = w->RPort->Font ? w->RPort->Font->tf_YSize : 8;
    GetAttr(LISTBROWSER_Top, (Object *)g, (ULONG *)&top);
    /* rows differ: section headers are text only, the others have a
     * 16 pixel icon (ZICONH); spacing PL_SPACE */
    yy = g->TopEdge + 2;
    for (n = ps->pnodes.lh_Head; n->ln_Succ; n = n->ln_Succ, row++) {
        struct Place *pl = NULL;
        LONG h;
        if (row < top)
            continue;
        GetListBrowserNodeAttrs(n, LBNA_UserData, (ULONG)&pl, TAG_DONE);
        h = (pl && pl->icon < 0 ? fh : (fh > ZICONH ? fh : ZICONH)) + PL_SPACE;
        if (y < yy + h)
            return row;
        yy += h;
    }
    return -2;
}

static struct Place *place_at(ZWinCtx *c, LONG index)
{
    struct Node *n;
    struct PlState *ps = (struct PlState *)c->pl;
    LONG i = 0;
    if (!ps || index < 0)
        return NULL;
    for (n = ps->pnodes.lh_Head; n->ln_Succ; n = n->ln_Succ, i++)
        if (i == index) {
            struct Place *pl = NULL;
            GetListBrowserNodeAttrs(n, LBNA_UserData, (ULONG)&pl, TAG_DONE);
            return pl;
        }
    return NULL;
}

/* what row index of window c is: PLK_xxx; path (may be "") and label */
int places_kind(ZWinCtx *c, LONG index, char *path, ULONG len, char *label, ULONG llen)
{
    struct Place *pl = place_at(c, index);
    struct PlState *ps = (struct PlState *)c->pl;
    LONG i, bm = -1, dev = -1;
    if (path) path[0] = 0;
    if (label) label[0] = 0;
    if (!pl)
        return PLK_NONE;
    if (path) xstrlcpy(path, pl->path, len);
    if (label) xstrlcpy(label, pl->label, llen);
    for (i = 0; i < ps->nplaces; i++)
        if (ps->places[i].icon < 0) {
            if (!strcmp(ps->places[i].label, "Bookmarks")) bm = i;
            else if (!strcmp(ps->places[i].label, "Devices")) dev = i;
        }
    i = pl - ps->places;
    if (pl->icon < 0)
        return i == bm ? PLK_BMHEADER : PLK_HEADER;
    if (bm >= 0 && i > bm)
        return PLK_BOOKMARK;
    if (dev >= 0 && i > dev)
        return PLK_VOLUME;
    return PLK_STANDARD;
}

#define BM_MAX  64

/* the bookmark lines, NULL-terminated, in one block (free with FreeVec) */
static char **bm_read(LONG *count)
{
    char **v;
    char *buf;
    BPTR fh;
    LONG n = 0;
    *count = 0;
    if (!(v = AllocVec(BM_MAX * sizeof(char *) + BM_MAX * (ZPATH_MAX / 2), MEMF_ANY | MEMF_CLEAR)))
        return NULL;
    buf = (char *)(v + BM_MAX);
    if ((fh = safe_read(BM_FILE))) {
        while (n < BM_MAX - 1 && FGets(fh, buf, ZPATH_MAX / 2)) {
            LONG l = strlen(buf);
            while (l && (buf[l - 1] == '\n' || buf[l - 1] == '\r')) buf[--l] = 0;
            if (!l)
                continue;
            v[n++] = buf;
            buf += ZPATH_MAX / 2;
        }
        Close(fh);
    }
    *count = n;
    return v;
}

static BOOL bm_write(char **v, LONG n)
{
    BPTR lk;
    LONG i, len = 0, k = 0;
    char *b;
    BOOL ok;
    if ((lk = CreateDir((STRPTR)"ENVARC:Zorro")))
        UnLock(lk);
    for (i = 0; i < n; i++)
        if (v[i])
            len += strlen(v[i]) + 1;
    if (!(b = AllocVec(len + 1, MEMF_ANY)))
        return FALSE;
    for (i = 0; i < n; i++)
        if (v[i])
            k += snprintf(b + k, len + 1 - k, "%s\n", v[i]);    /* (amiga.lib's sprintf returns no length) */
    ok = safe_write(BM_FILE, b, len);
    FreeVec(b);
    places_refresh();
    return ok;
}

static LONG bm_find(char **v, LONG n, const char *path)
{
    LONG i;
    for (i = 0; i < n; i++)
        if (!Stricmp((STRPTR)v[i], (STRPTR)path))
            return i;
    return -1;
}

/* 1: added, 0: was there already, -1: failed */
int places_bookmark_add(const char *path)
{
    LONG n;
    char **v = bm_read(&n);
    int r;
    if (!v)
        return -1;
    if (bm_find(v, n, path) >= 0)
        r = 0;
    else if (n >= BM_MAX - 1)
        r = -1;
    else {
        v[n] = (char *)path;
        r = bm_write(v, n + 1) ? 1 : -1;
    }
    FreeVec(v);
    return r;
}

BOOL places_bookmark_remove(const char *path)
{
    LONG n, i;
    char **v = bm_read(&n);
    BOOL ok = FALSE;
    if (!v)
        return FALSE;
    if ((i = bm_find(v, n, path)) >= 0) {
        v[i] = NULL;
        ok = bm_write(v, n);
    }
    FreeVec(v);
    return ok;
}

/* move a bookmark one place up (d < 0) or down (d > 0) */
BOOL places_bookmark_move(const char *path, int d)
{
    LONG n, i, j;
    char **v = bm_read(&n);
    BOOL ok = FALSE;
    if (!v)
        return FALSE;
    i = bm_find(v, n, path);
    j = i + (d < 0 ? -1 : 1);
    if (i >= 0 && j >= 0 && j < n) {
        char *t = v[i];
        v[i] = v[j];
        v[j] = t;
        ok = bm_write(v, n);
    }
    FreeVec(v);
    return ok;
}

/* position of a bookmark (0..) and how many there are */
LONG places_bookmark_pos(const char *path, LONG *count)
{
    LONG n, i;
    char **v = bm_read(&n);
    if (!v) {
        *count = 0;
        return -1;
    }
    i = bm_find(v, n, path);
    *count = n;
    FreeVec(v);
    return i;
}

/* select row index of the current window (-1: none), e.g. while dragging */
void places_highlight(LONG index)
{
    LONG cur = -1;
    if (!zplaces || !zwin)
        return;
    GetAttr(LISTBROWSER_Selected, zplaces, (ULONG *)&cur);
    if (cur != index)
        SetGadgetAttrs((struct Gadget *)zplaces, zwin, NULL, LISTBROWSER_Selected, index, TAG_DONE);
}
