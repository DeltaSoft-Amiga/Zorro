/*
 * Zorro - Change Wallpaper: a window with the pictures of a folder, small,
 * to choose from by their looks.
 *
 * A big picture takes seconds to read on a slow Amiga, so a process of its
 * own reads them, one by one, those in sight first; the window can be used
 * meanwhile. When the window goes to another folder or closes, the process
 * only ends the picture it is at and then frees everything by itself.
 */
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <graphics/gfx.h>
#include <intuition/intuition.h>
#include <intuition/icclass.h>
#include <intuition/gadgetclass.h>
#include <datatypes/datatypes.h>
#include <datatypes/datatypesclass.h>
#include <datatypes/pictureclass.h>
#include <libraries/asl.h>
#include <classes/window.h>
#include <gadgets/layout.h>
#include <gadgets/button.h>
#include <gadgets/scroller.h>
#include <gadgets/space.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/utility.h>
#include <proto/datatypes.h>
#include <proto/asl.h>
#include <proto/window.h>
#include <proto/layout.h>
#include <proto/button.h>
#include <proto/scroller.h>
#include <proto/space.h>
#include <reaction/reaction_macros.h>
#include <clib/alib_protos.h>
#include <string.h>
#include <stdio.h>

#include "zorro.h"
#include "desktop.h"
#include "utext.h"

enum { G_AREA = 1, G_SCROLL, G_USE, G_PARENT, G_DRAWER, G_CANCEL };

/* a file starts as IT_UNKNOWN (what it is shows only when it is read) or
 * IT_WAIT (a picture by its name); the process moves it on */
enum { IT_DIR, IT_UNKNOWN, IT_OTHER, IT_WAIT, IT_SHOWN, IT_BAD };

typedef struct Item {
    char  *name, *path;         /* path: only for volumes */
    ULONG  size;
    volatile UBYTE state;
    volatile UBYTE fresh;       /* changed since it was drawn */
    UBYTE  kind;
    UWORD  pw, ph;              /* the small picture */
    UWORD  ow, oh;              /* the file's */
    struct BitMap *bm;
    Object *dto;                /* it belongs to this, or is our own */
} Item;

typedef struct Job {
    APTR   pool;                /* the items and their names */
    char   dir[ZPATH_MAX];      /* "" = the volumes */
    Item  *item;
    LONG   n;
    volatile LONG from, to;     /* items in sight */
    UWORD  tw, th;              /* room for a picture */
    BOOL   flat;                /* a screen with tall pixels */
    volatile BOOL quit, finished;
    struct Task *owner;
    ULONG  sig;
} Job;

static volatile LONG alive;     /* processes */

/* ------------------------------------------------------------------ */
/* the process                                                         */

static void job_free(Job *j)
{
    LONG i;
    for (i = 0; i < j->n; i++) {
        Item *it = &j->item[i];
        if (it->dto)
            DisposeDTObject(it->dto);
        else if (it->bm)
            FreeBitMap(it->bm);
    }
    DeletePool(j->pool);
    FreeVec(j);
}

static BOOL read_small(Job *j, Item *it, const char *path)
{
    struct BitMapHeader *bmh = NULL;
    struct BitMap *bm = NULL, *own;
    ULONG w, h, ow, oh;
    Object *o = NewDTObject((APTR)path,
                            DTA_GroupID, GID_PICTURE,
                            PDTA_Screen, (ULONG)zscr,
                            PDTA_Remap, TRUE,
                            PDTA_DestMode, PMODE_V43,
                            PDTA_UseFriendBitMap, TRUE,
                            PDTA_FreeSourceBitMap, TRUE,
                            TAG_DONE);
    if (!o)
        return FALSE;
    if (GetDTAttrs(o, PDTA_BitMapHeader, (ULONG)&bmh, TAG_DONE) != 1 || !bmh || !bmh->bmh_Width || !bmh->bmh_Height)
        goto bad;
    ow = w = bmh->bmh_Width;
    oh = bmh->bmh_Height;
    /* tall pixels: but 640x256 is a picture made for them */
    h = j->flat && ow <= oh * 2 ? (oh + 1) / 2 : oh;
    if (w > j->tw || h > j->th) {
        if (w * j->th > h * j->tw) {
            h = h * j->tw / w;
            w = j->tw;
        } else {
            w = w * j->th / h;
            h = j->th;
        }
        if (!w) w = 1;
        if (!h) h = 1;
    }
    if (w != ow || h != oh)
        DoMethod(o, PDTM_SCALE, w, h, 0UL);
    if (!DoDTMethod(o, NULL, NULL, DTM_PROCLAYOUT, NULL, TRUE) ||
        GetDTAttrs(o, PDTA_DestBitMap, (ULONG)&bm, TAG_DONE) != 1 || !bm)
        goto bad;
    if (GetBitMapAttr(bm, BMA_WIDTH) < w) w = GetBitMapAttr(bm, BMA_WIDTH);
    if (GetBitMapAttr(bm, BMA_HEIGHT) < h) h = GetBitMapAttr(bm, BMA_HEIGHT);
    it->ow = ow;
    it->oh = oh;
    it->pw = w;
    it->ph = h;
    /* a copy takes less memory than the object; with a palette the object
     * stays, as the colours are its own */
    if (GetBitMapAttr(zscr->RastPort.BitMap, BMA_DEPTH) > 8 &&
        (own = AllocBitMap(w, h, GetBitMapAttr(bm, BMA_DEPTH), 0, bm))) {
        BltBitMap(bm, 0, 0, own, 0, 0, w, h, 0xC0, 0xFF, NULL);
        WaitBlit();
        it->bm = own;
        DisposeDTObject(o);
    } else {
        it->bm = bm;
        it->dto = o;
    }
    return TRUE;
bad:
    DisposeDTObject(o);
    return FALSE;
}

/* what to do next: pictures in sight, then files not known yet, then the rest */
static Item *next_item(Job *j)
{
    LONG i, from = j->from, to = j->to;
    Item *later = NULL;
    for (i = from; i <= to && i < j->n; i++)
        if (j->item[i].state == IT_WAIT)
            return &j->item[i];
    for (i = 0; i < j->n; i++) {
        if (j->item[i].state == IT_UNKNOWN)
            return &j->item[i];
        if (!later && j->item[i].state == IT_WAIT)
            later = &j->item[i];
    }
    return later;
}

static void job_entry(void)
{
    struct Process *me = (struct Process *)FindTask(NULL);
    Job *j;
    Item *it;
    BOOL quit;
    int found = 0;

    while (!(j = (Job *)me->pr_Task.tc_UserData))
        Delay(1);
    me->pr_WindowPtr = (APTR)-1;        /* no "insert volume" requesters */
    while (!j->quit && (it = next_item(j))) {
        if (it->state == IT_UNKNOWN) {
            ZEntry e;
            memset(&e, 0, sizeof(e));
            e.name = (STRPTR)it->name;
            e.size = it->size;
            e.dtype = -3;
            e.kind = KIND_FILE;
            sniff_kind(&e, j->dir);
            it->state = e.kind == KIND_IMAGE ? IT_WAIT : IT_OTHER;
            /* they move the others: not one by one */
            if (it->state == IT_WAIT)
                found++;
            if (found < 25 && (it = next_item(j)) && it->state == IT_UNKNOWN)
                continue;
            if (!found)
                continue;
            found = 0;
        } else {
            char path[ZPATH_MAX];
            it->state = path_join(path, sizeof(path), j->dir, it->name) && read_small(j, it, path) ? IT_SHOWN : IT_BAD;
            it->fresh = 1;
        }
        Forbid();
        if (!j->quit)
            Signal(j->owner, j->sig);
        Permit();
    }
    Forbid();
    if (!(quit = j->quit)) {
        j->finished = TRUE;             /* the window frees it */
        Signal(j->owner, j->sig);
    }
    Permit();
    if (quit)
        job_free(j);
    Forbid();                           /* until this code is left */
    alive--;
}

void wallpaper_reap(void)
{
    while (alive)
        Delay(5);
}

/* ------------------------------------------------------------------ */
/* the window                                                          */

static Job   *job;
static LONG  *show, nshow;              /* the items there is something to show of */
static LONG   top, sel;                 /* first row, chosen place in show[] (-1) */
static struct Window *win;
static Object *area, *scroll;
static struct Hook dhook, shook;
static WORD   cellh;

static void job_drop(void)
{
    Job *j = job;
    BOOL mine;
    LONG *s = show;
    Forbid();
    job = NULL;
    show = NULL;
    nshow = 0;
    Permit();
    FreeVec(s);
    if (!j)
        return;
    Forbid();
    mine = j->finished;
    j->quit = TRUE;
    Permit();
    if (mine)
        job_free(j);
}

/* show[] again: files turned out to be pictures */
static LONG refill(LONG first)              /* the place now of the one that was at "first" */
{
    LONG i, n = 0, was = sel >= 0 && sel < nshow ? show[sel] : -1, at = 0;
    first = first > 0 && first < nshow ? show[first] : -1;
    sel = -1;
    for (i = 0; i < job->n; i++) {
        UBYTE s = job->item[i].state;
        if (s == IT_UNKNOWN || s == IT_OTHER)
            continue;
        if (i == was)
            sel = n;
        if (i == first)
            at = n;
        show[n++] = i;
    }
    nshow = n;
    return at;
}

static struct IBox *box_of(void)
{
    struct IBox *b = NULL;
    GetAttr(SPACE_AreaBox, area, (ULONG *)&b);
    return b && b->Width > 8 && b->Height > 8 ? b : NULL;
}

static LONG cols_of(struct IBox *b)
{
    LONG c = b->Width / (job->tw + 16);
    return c < 1 ? 1 : c;
}

static LONG rows_of(struct IBox *b)         /* whole ones */
{
    LONG r = b->Height / cellh;
    return r < 1 ? 1 : r;
}

static void draw_cell(struct RastPort *rp, struct IBox *b, LONG k)
{
    UWORD *pens = zdri->dri_Pens;
    LONG cols = cols_of(b), cw = b->Width / cols;
    WORD x = b->Left + k % cols * cw, y = b->Top + (k / cols - top) * cellh;
    WORD x1 = x + cw - 1, y1 = y + cellh - 1, end = b->Top + b->Height - 1, h;
    BOOL on = k == sel;
    struct TextFont *tf = zdri->dri_Font;

    if (y < b->Top || y > end)
        return;
    if (y1 > end) y1 = end;
    SetAPen(rp, pens[on ? FILLPEN : BACKGROUNDPEN]);
    RectFill(rp, x, y, x1, y1);
    if (k >= nshow)
        return;
    {
        Item *it = &job->item[show[k]];
        WORD ty = y + 3 + job->th + 3 + UT_UP(tf->tf_YSize);
        if (it->state == IT_SHOWN) {
            WORD px = x + (cw - it->pw) / 2, py = y + 3 + (job->th - it->ph) / 2;
            h = py + it->ph - 1 > y1 ? y1 - py + 1 : it->ph;
            if (h > 0)
                BltBitMapRastPort(it->bm, 0, 0, rp, px, py, it->pw, h, 0xC0);
        } else {
            WORD ih = ZICONH * 2, py = y + 3 + (job->th - ih) / 2;
            if (py + ih - 1 <= y1)
                icon_draw_scaled(rp, kind_icon(it->kind), x + (cw - 32) / 2, py, 2);
        }
        if (ty + tf->tf_YSize + UT_DOWN(tf->tf_YSize) - 1 <= y1) {
            LONG len = strlen(it->name), fit, w;
            SetFont(rp, tf);
            SetDrMd(rp, JAM1);
            SetAPen(rp, pens[on ? FILLTEXTPEN : TEXTPEN]);
            fit = ut_fit(rp, it->name, len, cw - 6);
            w = ut_length(rp, it->name, fit);
            Move(rp, x + (cw - w) / 2, ty + tf->tf_Baseline);
            ut_text(rp, it->name, fit);
        }
    }
}

static void draw_all(struct RastPort *rp, struct IBox *b)
{
    LONG cols, k, end;
    WORD x;
    if (!job || !show)
        return;
    cols = cols_of(b);
    end = (top + b->Height / cellh + 1) * cols;
    for (k = top * cols; k < end; k++)
        draw_cell(rp, b, k);
    if ((x = b->Width / cols * cols) < b->Width) {
        SetAPen(rp, zdri->dri_Pens[BACKGROUNDPEN]);
        RectFill(rp, b->Left + x, b->Top, b->Left + b->Width - 1, b->Top + b->Height - 1);
    }
}

static ULONG render(struct Hook *h, Object *o, struct gpRender *gpr)
{
    struct IBox *b = NULL;
    GetAttr(SPACE_AreaBox, o, (ULONG *)&b);
    if (gpr && gpr->gpr_RPort && b && b->Width > 8 && b->Height > 8)
        draw_all(gpr->gpr_RPort, b);
    return 0;
}

static void redraw(void)
{
    struct IBox *b = win ? box_of() : NULL;
    if (b)
        draw_all(win->RPort, b);
}

/* the scroller, and what the process should read first */
static void sync_scroll(void)
{
    struct IBox *b = box_of();
    LONG cols, rows, total;
    if (!b || !job)
        return;
    cols = cols_of(b);
    rows = rows_of(b);
    total = (nshow + cols - 1) / cols;
    if (top > total - rows) top = total - rows;
    if (top < 0) top = 0;
    if (nshow) {
        LONG a = top * cols, z = (top + b->Height / cellh + 1) * cols - 1;
        if (a >= nshow) a = nshow - 1;
        if (z >= nshow) z = nshow - 1;
        job->from = show[a];
        job->to = show[z];
    }
    SetGadgetAttrs((struct Gadget *)scroll, win, NULL, SCROLLER_Total, total, SCROLLER_Visible, rows,
                   SCROLLER_Top, top, TAG_DONE);
}

static void scroll_to(LONG t)
{
    LONG was = top;
    top = t;
    sync_scroll();
    if (top != was)
        redraw();
}

static void choose(LONG k)
{
    struct IBox *b = box_of();
    LONG was = sel, row;
    if (!b || !job || k < -1 || k >= nshow)
        return;
    sel = k;
    if (k >= 0) {
        row = k / cols_of(b);
        if (row < top || row >= top + rows_of(b))
            scroll_to(row < top ? row : row - rows_of(b) + 1);
    }
    if (was != sel) {
        if (was >= 0) draw_cell(win->RPort, b, was);
        if (sel >= 0) draw_cell(win->RPort, b, sel);
    }
}

/* the knob is being dragged */
static ULONG scrolled(struct Hook *h, Object *o, struct IntuiMessage *im)
{
    ULONG t = 0;
    if (im->Class == IDCMP_IDCMPUPDATE && scroll && win) {
        GetAttr(SCROLLER_Top, scroll, &t);
        if ((LONG)t != top) {
            top = t;
            redraw();
        }
    }
    return 0;
}

/* a text of a gadget: the system's font has no other alphabets */
static void plain(const char *s, char *out, ULONG len)
{
    if (!ut_latin(s, out, len))
        ut_typable(s, out, len);
}

static char *pdup(APTR pool, const char *s)
{
    return (char *)pool_strdup(pool, s);
}

/* the pictures and folders of dir ("" = the volumes); want: chosen if there */
static BOOL load(const char *dir, const char *want, UWORD tw, UWORD th)
{
    ZListing l;
    Job *j;
    LONG *s;
    ULONG i;
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR oldwin = me->pr_WindowPtr;
    LONG err;

    listing_init(&l);
    if (dir[0]) {
        me->pr_WindowPtr = (APTR)-1;
        err = listing_read(&l, dir);
        me->pr_WindowPtr = oldwin;
        if (!err)
            listing_sort(&l, SORT_NAME, FALSE);
    } else
        err = virt_list(VIRT_DEVICES, &l);
    if (err) {
        listing_free(&l);
        return FALSE;
    }
    j = AllocVec(sizeof(*j), MEMF_PUBLIC | MEMF_CLEAR);
    s = AllocVec((l.count + 1) * sizeof(LONG), MEMF_ANY);
    if (!j || !s || !(j->pool = CreatePool(MEMF_PUBLIC | MEMF_CLEAR, 8192, 4096)) ||
        !(j->item = AllocPooled(j->pool, (l.count + 1) * sizeof(Item)))) {
        if (j && j->pool) DeletePool(j->pool);
        FreeVec(j);
        FreeVec(s);
        listing_free(&l);
        return FALSE;
    }
    xstrlcpy(j->dir, dir, sizeof(j->dir));
    j->tw = tw;
    j->th = th;
    j->flat = zcompact;
    for (i = 0; i < l.count; i++) {
        ZEntry *e = l.ent[i];
        Item *it = &j->item[j->n];
        if (e->dtype > 0)
            it->state = IT_DIR;
        else if (e->kind == KIND_IMAGE)
            it->state = IT_WAIT;
        else if (e->kind == KIND_FILE && e->size)
            it->state = IT_UNKNOWN;
        else
            continue;
        it->kind = e->dtype > 0 ? e->kind : KIND_IMAGE;
        it->size = e->size;
        if (!(it->name = pdup(j->pool, (char *)e->name)) || (e->target && !(it->path = pdup(j->pool, (char *)e->target))))
            break;
        if (ut_wide(it->name, strlen(it->name)))
            ut_prepare(zdri->dri_Font, it->name, strlen(it->name));
        j->n++;
    }
    listing_free(&l);
    j->owner = FindTask(NULL);
    j->sig = job ? job->sig : 0;
    job_drop();
    Forbid();
    job = j;
    show = s;
    top = 0;
    sel = -1;
    nshow = 0;
    refill(0);
    for (i = 0; want && i < (ULONG)nshow; i++)
        if (!Stricmp((STRPTR)j->item[show[i]].name, (STRPTR)want))
            sel = i;
    Permit();
    return TRUE;
}

/* the process for the folder just loaded: after the window knows what is in sight */
static void start(ULONG sig)
{
    struct Process *child;
    job->sig = sig;
    Forbid();
    alive++;
    child = CreateNewProcTags(NP_Entry, (ULONG)job_entry,
                              NP_Name, (ULONG)"Zorro Pictures",
                              NP_StackSize, 32768,
                              NP_Priority, -1, TAG_DONE);
    if (child)
        child->pr_Task.tc_UserData = job;
    else {
        alive--;
        job->finished = TRUE;           /* names only */
    }
    Permit();
}

static void status(Object *st, char *buf, ULONG len)
{
    LONG i, pics = 0, left = 0;
    char name[ZNAME_MAX * 2];
    for (i = 0; i < job->n; i++) {
        UBYTE s = job->item[i].state;
        if (s == IT_WAIT || s == IT_SHOWN || s == IT_BAD) pics++;
        if (s == IT_WAIT || s == IT_UNKNOWN) left++;
    }
    if (sel >= 0 && job->item[show[sel]].state != IT_DIR) {
        Item *it = &job->item[show[sel]];
        plain(it->name, name, sizeof(name));
        if (it->state == IT_SHOWN)
            snprintf(buf, len, "%s, %u x %u", name, it->ow, it->oh);
        else
            snprintf(buf, len, "%s%s", name, it->state == IT_BAD ? ": no DataType can show it" : "");
    } else if (!pics && !(left && !job->finished))
        snprintf(buf, len, "No pictures here");
    else if (left && !job->finished)
        snprintf(buf, len, "%ld picture%s, reading...", (long)pics, pics == 1 ? "" : "s");
    else
        snprintf(buf, len, "%ld picture%s", (long)pics, pics == 1 ? "" : "s");
    SetGadgetAttrs((struct Gadget *)st, win, NULL, GA_Text, (ULONG)buf, TAG_DONE);
}

static BOOL ask_drawer(char *path, ULONG size)
{
    struct Library *AslBase = OpenLibrary((STRPTR)"asl.library", 39);
    struct FileRequester *fr;
    BOOL ok = FALSE;
    if (!AslBase)
        return FALSE;
    if ((fr = AllocAslRequestTags(ASL_FileRequest,
                                  ASLFR_TitleText, (ULONG)"Drawer with pictures",
                                  ASLFR_InitialDrawer, (ULONG)path,
                                  ASLFR_DrawersOnly, TRUE,
                                  TAG_DONE))) {
        if (AslRequestTags(fr, ASLFR_Window, (ULONG)win, ASLFR_SleepWindow, TRUE, TAG_DONE) && fr->fr_Drawer[0]) {
            xstrlcpy(path, (char *)fr->fr_Drawer, size);
            ok = TRUE;
        }
        FreeAslRequest(fr);
    }
    CloseLibrary(AslBase);
    return ok;
}

/* path: the wallpaper now, and then the one chosen */
int wallpaper_window(char *path, ULONG size)
{
    static WORD ww, wh;                 /* as big as it was the last time */
    char dir[ZPATH_MAX], next[ZPATH_MAX], want[ZNAME_MAX], stat[ZNAME_MAX * 2 + 40], where[ZPATH_MAX];
    Object *wo, *st, *pa;
    ULONG psig = 0, wsig = 0, lsecs = 0, lmics = 0;
    LONG lastk = -1, bit, ncols = 1, nrows = 1;     /* as it was drawn last */
    int r = 0;
    UWORD tw = 120, th = zcompact ? 40 : 90;
    BOOL done = FALSE;

    if (win || (bit = AllocSignal(-1)) < 0)
        return -1;
    psig = 1UL << bit;
    SetSignal(0, psig);
    cellh = 3 + th + 3 + UT_LINE(zdri->dri_Font->tf_YSize) + 3;
    xstrlcpy(want, (char *)FilePart((STRPTR)path), sizeof(want));
    xstrlcpy(dir, path, sizeof(dir));
    *PathPart((STRPTR)dir) = 0;
    if (!dir[0] || !load(dir, want, tw, th)) {
        xstrlcpy(dir, WALL_DIR, sizeof(dir));
        if (!load(dir, NULL, tw, th)) {
            dir[0] = 0;
            if (!load(dir, NULL, tw, th)) {
                FreeSignal(bit);
                return -1;
            }
        }
    }
    plain(dir[0] ? dir : "Volumes", where, sizeof(where));
    stat[0] = 0;
    if (!ww) {
        ww = 5 * (tw + 16) + 50;
        wh = 3 * cellh + zscr->Font->ta_YSize * 8 + 30;
    }
    if (ww > zscr->Width) ww = zscr->Width;
    if (wh > zscr->Height - zscr->BarHeight - 1) wh = zscr->Height - zscr->BarHeight - 1;
    dhook.h_Entry = shook.h_Entry = (APTR)HookEntry;
    dhook.h_SubEntry = (APTR)render;
    shook.h_SubEntry = (APTR)scrolled;
    wo = WindowObject,
        WA_Title, (ULONG)"Zorro - Change Wallpaper",
        WA_PubScreen, (ULONG)zscr,
        WA_DragBar, TRUE,
        WA_DepthGadget, TRUE,
        WA_CloseGadget, TRUE,
        WA_SizeGadget, TRUE,
        WA_Activate, TRUE,
        WA_Left, gui_mid_x(ww), WA_Top, gui_mid_y(wh), WA_Width, ww, WA_Height, wh,
        WA_IDCMP, IDCMP_GADGETUP | IDCMP_CLOSEWINDOW | IDCMP_RAWKEY | IDCMP_MOUSEBUTTONS | IDCMP_NEWSIZE | IDCMP_IDCMPUPDATE,
        WINDOW_IDCMPHook, (ULONG)&shook,
        WINDOW_IDCMPHookBits, IDCMP_IDCMPUPDATE,
        WINDOW_ParentGroup, VLayoutObject,
            LAYOUT_SpaceOuter, TRUE,
            LAYOUT_DeferLayout, TRUE,
            LAYOUT_AddChild, pa = ButtonObject,
                GA_ReadOnly, TRUE, BUTTON_BevelStyle, BVS_NONE, BUTTON_Justification, BCJ_LEFT,
                BUTTON_Transparent, TRUE,
                GA_Text, (ULONG)where,
            End,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, HLayoutObject,
                LAYOUT_InnerSpacing, 0,
                LAYOUT_AddChild, area = SpaceObject,
                    GA_ID, G_AREA,
                    SPACE_MinWidth, tw + 16,
                    SPACE_MinHeight, cellh,
                    SPACE_BevelStyle, BVS_FIELD,
                    SPACE_Transparent, TRUE,
                    SPACE_RenderHook, (ULONG)&dhook,
                End,
                LAYOUT_AddChild, scroll = ScrollerObject,
                    GA_ID, G_SCROLL, GA_RelVerify, TRUE,
                    ICA_TARGET, ICTARGET_IDCMP,
                    SCROLLER_Orientation, SORIENT_VERT,
                    SCROLLER_Arrows, TRUE,
                    SCROLLER_Total, 1, SCROLLER_Visible, 1,
                End,
                CHILD_WeightedWidth, 0,
            End,
            LAYOUT_AddChild, st = ButtonObject,
                GA_ReadOnly, TRUE, BUTTON_BevelStyle, BVS_NONE, BUTTON_Justification, BCJ_LEFT,
                BUTTON_Transparent, TRUE,
                GA_Text, (ULONG)stat,
            End,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, HLayoutObject,
                LAYOUT_EvenSize, TRUE,
                LAYOUT_AddChild, ButtonObject, GA_ID, G_USE, GA_RelVerify, TRUE,
                    GA_Text, (ULONG)"_Use", End,
                LAYOUT_AddChild, ButtonObject, GA_ID, G_PARENT, GA_RelVerify, TRUE,
                    GA_Text, (ULONG)"_Parent", End,
                LAYOUT_AddChild, ButtonObject, GA_ID, G_DRAWER, GA_RelVerify, TRUE,
                    GA_Text, (ULONG)"_Drawer...", End,
                LAYOUT_AddChild, ButtonObject, GA_ID, G_CANCEL, GA_RelVerify, TRUE,
                    GA_Text, (ULONG)"_Cancel", End,
            End,
            CHILD_WeightedHeight, 0,
        End,
    End;
    if (!wo || !(win = RA_OpenWindow(wo))) {
        r = -1;
        goto out;
    }
    if (sel >= 0) {
        LONG k = sel;
        struct IBox *b = box_of();
        if (b && k / cols_of(b) >= rows_of(b))
            top = k / cols_of(b) - rows_of(b) + 1;
    }
    sync_scroll();
    if (top)
        redraw();
    if (box_of()) {
        ncols = cols_of(box_of());
        nrows = rows_of(box_of());
    }
    start(psig);
    status(st, stat, sizeof(stat));
    GetAttr(WINDOW_SigMask, wo, &wsig);
    while (!done) {
        ULONG m, got = gui_wait(wsig | psig, win);
        UWORD code;
        if (got & psig) {
            LONG was = nshow;
            struct IBox *b = box_of();
            LONG at, i, cols = b ? cols_of(b) : 1;
            BOOL seen = sel >= 0 && sel / cols >= top && sel / cols < top + (b ? rows_of(b) : 1);
            Forbid();
            at = refill(top * cols);
            Permit();
            if (was != nshow && b) {    /* what is in sight stays there */
                top = at / cols;
                if (seen && sel / cols >= top + rows_of(b))
                    top = sel / cols - rows_of(b) + 1;
                sync_scroll();
                draw_all(win->RPort, b);
            } else if (b)
                for (i = top * cols; i < nshow && i < (top + b->Height / cellh + 1) * cols; i++)
                    if (job->item[show[i]].fresh) {
                        job->item[show[i]].fresh = 0;
                        draw_cell(win->RPort, b, i);
                    }
            status(st, stat, sizeof(stat));
        }
        while (!done && (m = RA_HandleInput(wo, &code)) != WMHI_LASTMSG) {
            struct IBox *b = box_of();
            LONG act = 0, k = sel, cols = b ? cols_of(b) : 1;
            BOOL go = FALSE;
            switch (m & WMHI_CLASSMASK) {
            case WMHI_CLOSEWINDOW:
                act = G_CANCEL;
                break;
            case WMHI_GADGETUP:
                act = m & WMHI_GADGETMASK;
                if (act == G_SCROLL) {
                    ULONG t = 0;
                    GetAttr(SCROLLER_Top, scroll, &t);
                    top = t;
                    sync_scroll();
                    redraw();
                }
                break;
            case WMHI_RAWKEY:
                switch (code) {
                case 0x45: act = G_CANCEL; break;               /* Esc */
                case 0x44: case 0x43: act = G_USE; break;       /* Return */
                case 0x41: act = G_PARENT; break;               /* Backspace */
                case 0x4C: k = k < 0 ? 0 : k >= cols ? k - cols : k; break;
                case 0x4D: k = k < 0 ? 0 : k + cols < nshow ? k + cols : nshow - 1; break;
                case 0x4E: k = k + 1 < nshow ? k + 1 : k; break;
                case 0x4F: k = k > 0 ? k - 1 : 0; break;
                case 0x7A: scroll_to(top - 1); break;           /* the wheel */
                case 0x7B: scroll_to(top + 1); break;
                }
                break;
            case WMHI_MOUSEBUTTONS:
                if (code == SELECTDOWN && b) {
                    WORD x = win->MouseX - b->Left, y = win->MouseY - b->Top;
                    ULONG s, u;
                    if (x < 0 || y < 0 || x >= b->Width || y >= b->Height)
                        break;
                    k = x / (b->Width / cols);
                    k = k >= cols ? -1 : (top + y / cellh) * cols + k;
                    if (k >= nshow)
                        k = -1;
                    CurrentTime(&s, &u);
                    if (k >= 0 && k == lastk && DoubleClick(lsecs, lmics, s, u)) {
                        act = G_USE;
                        lastk = -1;
                    } else
                        lastk = k;
                    lsecs = s;
                    lmics = u;
                }
                break;
            }
            if (k != sel) {
                choose(k);
                status(st, stat, sizeof(stat));
            }
            if (act == G_CANCEL)
                done = TRUE;
            else if (act == G_USE) {
                Item *it = sel >= 0 ? &job->item[show[sel]] : NULL;
                want[0] = 0;
                if (!it)
                    DisplayBeep(zscr);
                else if (it->state == IT_DIR) {
                    if (it->path) {
                        xstrlcpy(next, it->path, sizeof(next));
                        go = TRUE;
                    } else
                        go = path_join(next, sizeof(next), dir, it->name);
                } else if (it->state == IT_BAD)
                    DisplayBeep(zscr);
                else if (path_join(path, size, dir, it->name)) {
                    r = 1;
                    done = TRUE;
                }
            } else if (act == G_PARENT) {
                if (!dir[0])
                    DisplayBeep(zscr);
                else {
                    xstrlcpy(next, dir, sizeof(next));
                    xstrlcpy(want, path_file(dir), sizeof(want));
                    if (!path_parent(next))
                        next[0] = 0;
                    go = TRUE;
                }
            } else if (act == G_DRAWER) {
                xstrlcpy(next, dir, sizeof(next));
                want[0] = 0;
                go = ask_drawer(next, sizeof(next));
            }
            if (go) {
                lastk = -1;
                if (!load(next, want[0] ? want : NULL, tw, th))
                    DisplayBeep(zscr);
                else {
                    LONG s = sel;
                    xstrlcpy(dir, next, sizeof(dir));
                    plain(dir[0] ? dir : "Volumes", where, sizeof(where));
                    SetGadgetAttrs((struct Gadget *)pa, win, NULL, GA_Text, (ULONG)where, TAG_DONE);
                    sync_scroll();
                    if (s >= 0 && b && s / cols_of(b) >= rows_of(b))
                        scroll_to(s / cols_of(b) - rows_of(b) + 1);
                    redraw();
                    start(psig);
                    status(st, stat, sizeof(stat));
                }
            }
        }
        /* another size: the gadgets are laid out some time after the message about it */
        if (!done) {
            struct IBox *b = box_of();
            if (b && (cols_of(b) != ncols || rows_of(b) != nrows)) {
                BOOL seen = sel >= 0 && sel / ncols >= top && sel / ncols < top + nrows;
                top = top * ncols / cols_of(b);
                ncols = cols_of(b);
                nrows = rows_of(b);
                if (seen && sel / ncols >= top + nrows)
                    top = sel / ncols - nrows + 1;
                if (seen && sel / ncols < top)
                    top = sel / ncols;
                sync_scroll();
                redraw();
            }
        }
    }
    ww = win->Width;
    wh = win->Height;
out:
    win = NULL;
    if (wo)
        DisposeObject(wo);
    area = scroll = NULL;
    if (r < 0 && job)
        job->finished = TRUE;           /* no process has it */
    job_drop();
    gui_wait_done();
    FreeSignal(bit);
    return r;
}
