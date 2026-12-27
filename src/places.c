/*
 * Zorro - the "Places" sidebar: standard places, volumes, bookmarks.
 */
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <graphics/text.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/utility.h>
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
    struct Place *places;
    LONG nplaces;
    LONG sel;                   /* the row shown as selected, -1: none */
    ZList l;
};
#define PS ((struct PlState *)zcur->pl)

/* the list that is being made: the one shown is only changed at its end */
static struct Place *made;
static LONG nmade;

/* ------------------------------------------------------------------ */
/* what flist.c asks for                                               */

static struct Place *at(ZList *l, LONG i) { return &((struct PlState *)l->owner)->places[i]; }

static LONG pl_height(ZList *l, LONG i)
{
    struct Place *pl = at(l, i);
    LONG h = l->fh ? l->fh : 8;
    if (ut_wide(pl->label, strlen(pl->label)))
        h = UT_LINE(h);
    /* section headers are text only, the others have an icon */
    return (pl->icon >= 0 && h < ZICONH ? ZICONH : h) + PL_SPACE;
}

static BOOL pl_selected(ZList *l, LONG i) { return ((struct PlState *)l->owner)->sel == i; }
static void pl_select(ZList *l, LONG a, LONG b, BOOL only) { ((struct PlState *)l->owner)->sel = b; }
static void pl_deselect(ZList *l, LONG i) { ((struct PlState *)l->owner)->sel = -1; }
static BOOL pl_fixed(ZList *l, LONG i) { return !at(l, i)->path[0]; }

static void pl_look(ZList *l, LONG i, ZLook *k)
{
    struct Place *pl = at(l, i);
    const UBYTE *s;
    ULONG h = 5381;
    for (s = (const UBYTE *)pl->label; *s; s++) h = h * 33 + *s;
    k->a = h;
    k->b = ((ULONG)(UWORD)pl->icon << 8) | (pl_selected(l, i) ? 2 : 0) | 1;
}

static const char *pl_key(struct Place *pl)
{
    LONG n = strlen(pl->path);
    if ((pl->icon == ZI_DRIVE || pl->icon == ZI_FLOPPY || pl->icon == ZI_RAM) && n && pl->path[n - 1] == ':')
        return theme_volume_known(pl->path);
    if (!strcmp(pl->path, VIRT_DESKTOP_PATH))
        return "user-desktop";
    return zi_theme_key(pl->icon);
}

static void pl_cell(ZList *l, struct RastPort *rp, LONG i, WORD col, WORD x, WORD y, WORD w, WORD h, BOOL sel)
{
    struct Place *pl = at(l, i);
    if (!col) {
        WORD iy = y + (h - ZICONH) / 2;
        if (pl->icon >= 0 && (!ztheme[0] || !theme_draw16(rp, pl_key(pl), x + 2, iy)))
            icon_draw(rp, pl->icon, x + 2, iy);
        return;
    }
    if (pl->icon < 0 && !sel && zdri)
        SetAPen(rp, zdri->dri_Pens[HIGHLIGHTTEXTPEN]);
    y += (h - l->fh) / 2 + rp->Font->tf_Baseline;
    if (ut_wide(pl->label, strlen(pl->label))) {
        Move(rp, x + 2, y);
        ut_text(rp, pl->label, ut_fit(rp, pl->label, strlen(pl->label), w - 4));
    } else
        zl_text(rp, pl->label, x, y, w + 2, FALSE);
}

static const struct ZListOps pl_ops = {
    NULL, NULL, pl_height, pl_selected, pl_select, pl_deselect, pl_fixed, pl_look, pl_cell
};

/* ------------------------------------------------------------------ */

static void add_place(const char *label, const char *path, WORD icon)
{
    struct Place *pl;
    if (nmade >= MAX_PLACES)
        return;
    pl = &made[nmade++];
    memset(pl, 0, sizeof(*pl));
    xstrlcpy(pl->label, label, sizeof(pl->label));
    xstrlcpy(pl->path, path, sizeof(pl->path));
    pl->icon = icon;
    if (icon == ZI_DRIVE || icon == ZI_FLOPPY || icon == ZI_RAM)
        theme_volume_key(pl->path);     /* looked up now, for the drawing */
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

    nmade = 0;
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

/* what is needed before a row can be drawn: letters and icons */
static void warm(struct Place *v, LONG n)
{
    LONG i;
    for (i = 0; i < n; i++) {
        if (ut_wide(v[i].label, strlen(v[i].label)))
            ut_prepare(zdri && zdri->dri_Font ? zdri->dri_Font : zscr->RastPort.Font, v[i].label, strlen(v[i].label));
        if (v[i].icon >= 0 && ztheme[0] && !zcompact)
            theme_icon16(pl_key(&v[i]));
    }
}

/* read the places again; the list changes only if they are others */
static void build(void)
{
    struct PlState *ps = PS;
    struct Place *old = ps->places, *v;
    LONG i, fh = zdri && zdri->dri_Font ? zdri->dri_Font->tf_YSize : zscr->RastPort.TxHeight, h = UT_LINE(fh);
    if (!(made = AllocVec(MAX_PLACES * sizeof(*made), MEMF_ANY)))
        return;
    collect();
    if (nmade == ps->nplaces && !memcmp(made, old, nmade * sizeof(*made))) {
        FreeVec(made);
        made = NULL;
        return;
    }
    if ((v = AllocVec(nmade * sizeof(*v), MEMF_ANY))) {        /* only as big as it must be */
        memcpy(v, made, nmade * sizeof(*v));
        FreeVec(made);
    } else
        v = made;
    made = NULL;
    warm(v, nmade);
    for (i = 0; i < nmade && !ut_wide(v[i].label, strlen(v[i].label)); i++)
        ;
    if (i == nmade)
        h = fh;
    zl_lock();
    ps->places = v;
    ps->nplaces = nmade;
    ps->sel = -1;
    zl_rows(&ps->l, nmade, (h > ZICONH ? h : ZICONH) + PL_SPACE);
    zl_unlock();
    if (old)
        FreeVec(old);
}

Object *places_create(void)
{
    ZList *l;
    if (!zcur->pl && !(zcur->pl = AllocVec(sizeof(struct PlState), MEMF_ANY | MEMF_CLEAR)))
        return NULL;
    l = &PS->l;
    l->owner = PS;
    l->ctx = zcur;
    l->op = &pl_ops;
    l->ncols = 2;
    l->sortcol = -1;
    l->defw[0] = 22;
    l->fh = zdri && zdri->dri_Font ? zdri->dri_Font->tf_YSize : zscr->RastPort.TxHeight;
    l->minh = l->fh + PL_SPACE;
    PS->sel = -1;
    build();
    DBG("places %d", PS->nplaces);
    return zplaces = zl_create(l, 100);         /* GID_PLACES, see gui.c */
}

static void refresh_one(void)
{
    if (!zplaces || !zcur->pl)
        return;
    build();
    zl_sync(&PS->l, FALSE);
}

/* another icon theme */
void places_sync(void)
{
    if (!zplaces || !zcur->pl)
        return;
    warm(PS->places, PS->nplaces);
    zl_sync(&PS->l, TRUE);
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

static struct Place *place_at(ZWinCtx *c, LONG index)
{
    struct PlState *ps = (struct PlState *)c->pl;
    return ps && index >= 0 && index < ps->nplaces ? &ps->places[index] : NULL;
}

BOOL places_path(LONG index, char *buf, ULONG len)
{
    struct Place *pl = place_at(zcur, index);
    if (!pl || !pl->path[0])
        return FALSE;
    xstrlcpy(buf, pl->path, len);
    return TRUE;
}

/* the row that was clicked, or -1 */
LONG places_event(void)
{
    return PS && PS->l.ev_ord == PS->l.ord ? PS->l.ev_row : -1;
}

/* the current window's list */
void places_free(void)
{
    if (!zcur->pl)
        return;
    zl_free(&PS->l);
    if (PS->places)
        FreeVec(PS->places);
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
    if (!c || !c->places || !c->pl || !c->win)
        return -1;
    return zl_hit(&((struct PlState *)c->pl)->l, x, y);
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
    if (!zplaces || !zwin || PS->sel == index)
        return;
    PS->sel = index;
    zl_sync(&PS->l, FALSE);
}
