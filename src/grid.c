/*
 * Zorro - icon view: a BOOPSI gadget that shows the pane's entries as a
 * grid of Workbench icons with labels.
 *
 * The selection model is the pane's listbrowser node list (LBNA_Selected),
 * the same one the list view uses, so every command works unchanged.
 *
 * Icons: the object's own .info when there is one (loaded lazily, a few
 * per tick, for the visible cells); otherwise the system's default icon
 * for its kind (ENV:Sys/def_picture.info, def_archive.info, ... through
 * icon.library), falling back to Zorro's own scaled icons.
 *
 * Clicks arrive in GM_GOACTIVE on the input.device task: the gadget only
 * records them and ends with GMR_VERIFY; the main task does the rest when
 * the GADGETUP arrives (grid_event()).
 */
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/gadgetclass.h>
#include <intuition/cghooks.h>
#include <intuition/imageclass.h>
#include <graphics/gfxmacros.h>
#include <graphics/scale.h>
#include <workbench/workbench.h>
#include <workbench/icon.h>
#include <devices/inputevent.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/icon.h>
#include <proto/utility.h>
#include <proto/listbrowser.h>
#include <gadgets/listbrowser.h>
#include <gadgets/scroller.h>
#include <clib/alib_protos.h>
#include <string.h>
#include <stdio.h>

#include "zorro.h"
#include "utext.h"
#include "icons16.h"

#define GRIDA_Pane   (TAG_USER + 0x5A0001)
/* the cells grow and shrink with the icons (Ctrl+wheel): at 100 % they are
 * 92 wide with 52 lines for the icon */
#define ZOOM         (zprefs.iconsize ? zprefs.iconsize : 100)
#define CELL_W       (ZOOM <= 50 ? 72 : 44 + 48 * ZOOM / 100)
#define ICON_H       (4 + 48 * ZOOM / 100)
#define DRAG_START   5           /* pixels before a press becomes a drag */

typedef ZGridState GridState;

static Class *gridclass;

/* the pane, not its index: the input.device task runs the class too,
 * and does not know which window is current */
struct GridInst { Pane *pane; };

/* ------------------------------------------------------------------ */
/* default icons                                                       */

static const char *defname[KIND_COUNT] = {
    "drawer", "project", "ascii", "picture", "sound", "video",
    "archive", "adf", "tool", "script", "library",
    "font", "pdf", "project", "drawer", "disk"
};
static struct DiskObject *defobj[KIND_COUNT];
static BOOL deftried[KIND_COUNT];

static struct DiskObject *default_icon(int kind)
{
    struct Screen *scr = zscr;
    if (kind < 0 || kind >= KIND_COUNT)
        kind = KIND_FILE;
    if (!deftried[kind] && FindTask(NULL)->tc_Node.ln_Type != NT_PROCESS)
        return NULL;                    /* drawing in input.device: no disk access */
    if (!deftried[kind]) {
        deftried[kind] = TRUE;
        defobj[kind] = GetIconTags(NULL,
                                   ICONGETA_GetDefaultName, (ULONG)defname[kind],
                                   ICONGETA_Screen, (ULONG)scr,
                                   TAG_DONE);
        if (!defobj[kind]) {
            LONG t = (kind == KIND_DIR || kind == KIND_LINKDIR) ? WBDRAWER :
                     kind == KIND_EXEC ? WBTOOL : kind == KIND_VOLUME ? WBDISK : WBPROJECT;
            defobj[kind] = GetIconTags(NULL,
                                       ICONGETA_GetDefaultType, t,
                                       ICONGETA_Screen, (ULONG)scr,
                                       TAG_DONE);
        }
    }
    return defobj[kind];
}

/* ------------------------------------------------------------------ */
/* geometry                                                            */

static WORD cell_h(struct TextFont *tf)
{
    return ICON_H + (tf ? tf->tf_YSize : 8) + 8;
}

static LONG cols_of(struct Gadget *g)
{
    LONG c = g->Width / CELL_W;
    return c > 0 ? c : 1;
}

static LONG rows_of(struct Gadget *g, struct TextFont *tf)
{
    LONG r = g->Height / cell_h(tf);
    return r > 0 ? r : 1;
}

static struct TextFont *gfont(void)
{
    return zwin ? zwin->RPort->Font : zscr ? zscr->RastPort.Font : NULL;
}

/* ------------------------------------------------------------------ */
/* drawing                                                             */

/* the icon at another size: drawn at its own into a small bitmap, then
 * scaled from there. FALSE: no memory */
static BOOL draw_scaled(struct RastPort *rp, struct DrawInfo *dri, struct DiskObject *dob, BOOL sel,
                        WORD iw, WORD ih, WORD cx, WORD bottom)
{
    LONG w = iw * ZOOM / 100, h = ih * ZOOM / 100;
    ULONG depth = GetBitMapAttr(rp->BitMap, BMA_DEPTH);
    struct BitMap *a, *b;
    struct RastPort t;
    struct Rectangle r;
    BOOL ok = FALSE;
    if (h > ICON_H) {                   /* an icon taller than the usual 48 */
        w = w * ICON_H / h;
        h = ICON_H;
    }
    if (w > CELL_W - 4) {
        h = h * (CELL_W - 4) / w;
        w = CELL_W - 4;
    }
    if (w < 1 || h < 1)
        return FALSE;
    a = AllocBitMap(iw, ih, depth, BMF_MINPLANES, rp->BitMap);
    b = AllocBitMap(w + 16, h, depth, BMF_MINPLANES, rp->BitMap);
    if (a && b) {
        struct BitScaleArgs sc;
        InitRastPort(&t);
        t.BitMap = a;
        SetAPen(&t, dri->dri_Pens[BACKGROUNDPEN]);
        RectFill(&t, 0, 0, iw - 1, ih - 1);
        if (GetIconRectangle(&t, dob, NULL, &r, ICONDRAWA_Borderless, TRUE, TAG_DONE)) {
            DrawIconState(&t, dob, NULL, -r.MinX, -r.MinY, sel ? IDS_SELECTED : IDS_NORMAL,
                          ICONDRAWA_Frameless, TRUE, ICONDRAWA_Borderless, TRUE,
                          ICONDRAWA_EraseBackground, FALSE, ICONDRAWA_DrawInfo, (ULONG)dri, TAG_DONE);
            WaitBlit();
            memset(&sc, 0, sizeof(sc));
            sc.bsa_SrcWidth = sc.bsa_XSrcFactor = iw;
            sc.bsa_SrcHeight = sc.bsa_YSrcFactor = ih;
            sc.bsa_XDestFactor = w;
            sc.bsa_YDestFactor = h;
            sc.bsa_SrcBitMap = a;
            sc.bsa_DestBitMap = b;
            BitMapScale(&sc);
            BltBitMapRastPort(b, 0, 0, rp, cx - w / 2, bottom - h, w, h, 0xC0);
            WaitBlit();
            ok = TRUE;
        }
    }
    if (a) FreeBitMap(a);
    if (b) FreeBitMap(b);
    return ok;
}

static void draw_cell(struct RastPort *rp, struct DrawInfo *dri, GridState *s,
                      LONG idx, WORD x, WORD y, WORD ch, BOOL cursor)
{
    struct Node *n = s->nodes[idx];
    ZEntry *e = NULL;
    ULONG sel = 0;
    struct DiskObject *dob;
    struct Rectangle r;
    char label[64];
    LONG fit, len;
    WORD tx, ty, tw;
    BOOL wide;
    UWORD *pens = dri->dri_Pens;
    struct TextFont *tf = rp->Font;

    GetListBrowserNodeAttrs(n, LBNA_UserData, (ULONG)&e, LBNA_Selected, (ULONG)&sel, TAG_DONE);
    if (!e)
        return;

    SetAPen(rp, pens[BACKGROUNDPEN]);
    RectFill(rp, x, y, x + CELL_W - 1, y + ch - 1);

    {
        /* a theme's image first, then the own icon, then the default */
        struct DiskObject *th = NULL;
        if (ztheme[0]) {
            char vol[40];
            vol[0] = 0;
            if (e->kind == KIND_VOLUME && e->target)
                xstrlcpy(vol, e->target, sizeof(vol));
            th = theme_for(e->kind, e->icon, vol[0] ? vol : NULL);
        }
        dob = th ? th : e->icon ? e->icon : default_icon(e->kind);
    }
    if (e->thumb) {
        ZThumb *t = e->thumb;
        WORD px = x + (CELL_W - t->w) / 2, py = y + 3 + ICON_H - 1 - t->h;
        BltBitMapRastPort(t->bm, 0, 0, rp, px, py, t->w, t->h, 0xC0);
        if (sel) {
            int k;
            SetAPen(rp, pens[FILLPEN]);
            for (k = 0; k < 2; k++) {
                Move(rp, px + k, py + k);
                Draw(rp, px + t->w - 1 - k, py + k);
                Draw(rp, px + t->w - 1 - k, py + t->h - 1 - k);
                Draw(rp, px + k, py + t->h - 1 - k);
                Draw(rp, px + k, py + k);
            }
        }
    } else if (dob && GetIconRectangle(rp, dob, NULL, &r, ICONDRAWA_Borderless, TRUE, TAG_DONE)) {
        WORD iw = r.MaxX - r.MinX + 1, ih = r.MaxY - r.MinY + 1;
        WORD ix = x + (CELL_W - iw) / 2, iy = y + 2 + (ih < ICON_H ? ICON_H - ih : 0);
        if (ZOOM == 100 || !draw_scaled(rp, dri, dob, sel != 0, iw, ih, x + CELL_W / 2, y + 2 + ICON_H))
          DrawIconState(rp, dob, NULL, ix - r.MinX, iy - r.MinY,
                      sel ? IDS_SELECTED : IDS_NORMAL,
                      ICONDRAWA_Frameless, TRUE,
                      ICONDRAWA_Borderless, TRUE,
                      ICONDRAWA_EraseBackground, FALSE,
                      ICONDRAWA_DrawInfo, (ULONG)dri,
                      TAG_DONE);
    } else {
        /* our own 16px icons, doubled */
        int k = ZOOM < 75 ? 1 : ZOOM / 50;
        icon_draw_scaled(rp, kind_icon(e->kind), x + (CELL_W - 16 * k) / 2, y + ICON_H - 16 * k, k);
    }

    /* the label, shortened to the cell */
    len = strlen(e->name);
    fit = ut_fit(rp, e->name, len, CELL_W - 6);
    if (fit < len && fit > 2) {
        fit = ut_fit(rp, e->name, len, CELL_W - 6 - TextLength(rp, (STRPTR)"..", 2));
        xstrlcpy(label, e->name, fit + 1 < (LONG)sizeof(label) - 2 ? fit + 1 : sizeof(label) - 2);
        strcat(label, "..");
        fit = strlen(label);
    } else
        xstrlcpy(label, e->name, sizeof(label));
    wide = ut_wide(label, fit);
    tw = ut_length(rp, label, fit);
    tx = x + (CELL_W - tw) / 2;
    ty = y + ICON_H + 4;
    if (sel) {
        SetAPen(rp, pens[FILLPEN]);
        WORD up = wide ? UT_UP(tf->tf_YSize) : 0, down = wide ? UT_DOWN(tf->tf_YSize) : 0;
        RectFill(rp, tx - 2, ty - 1 - up, tx + tw + 1, ty + tf->tf_YSize + down);
        SetAPen(rp, pens[FILLTEXTPEN]);
    } else
        SetAPen(rp, pens[TEXTPEN]);
    SetDrMd(rp, JAM1);
    Move(rp, tx, ty + tf->tf_Baseline);
    ut_text(rp, label, fit);
    if (cursor) {
        SetAPen(rp, pens[sel ? FILLTEXTPEN : TEXTPEN]);
        SetDrPt(rp, 0xAAAA);
        Move(rp, tx - 3, ty - 2);
        Draw(rp, tx + tw + 2, ty - 2);
        Draw(rp, tx + tw + 2, ty + tf->tf_YSize + 1);
        Draw(rp, tx - 3, ty + tf->tf_YSize + 1);
        Draw(rp, tx - 3, ty - 2);
        SetDrPt(rp, 0xFFFF);
    }
}

/* the wheel draws from input.device: not while the nodes are replaced.
 * Whoever draws has the layer first and this second, and who replaces has
 * only this, so they cannot wait for each other */
static struct SignalSemaphore nodesem;

static void nodes_lock(void)
{
    static BOOL made;
    if (!made) {
        InitSemaphore(&nodesem);
        made = TRUE;
    }
    ObtainSemaphore(&nodesem);
}

void grid_empty(Pane *p)
{
    nodes_lock();
    p->gst.count = 0;
    ReleaseSemaphore(&nodesem);
}

static void render(struct Gadget *g, struct RastPort *rp, struct DrawInfo *dri, Pane *p)
{
    GridState *s = &p->gst;
    struct TextFont *tf = rp->Font;
    WORD ch = cell_h(tf);
    LONG cols = cols_of(g), rows = rows_of(g, tf);
    LONG i, first = s->top * cols, last = (s->top + rows) * cols;
    WORD x0 = g->LeftEdge, y0 = g->TopEdge;
    WORD pad = (g->Width - cols * CELL_W) / 2;

    SetAPen(rp, dri->dri_Pens[BACKGROUNDPEN]);
    RectFill(rp, x0, y0, x0 + g->Width - 1, y0 + g->Height - 1);
    nodes_lock();
    for (i = first; i < last && i < s->count; i++) {
        LONG c = (i - first) % cols, r = (i - first) / cols;
        draw_cell(rp, dri, s, i, x0 + pad + c * CELL_W, y0 + r * ch, ch,
                  i == p->cursor && p->id == p->ctx->active);
    }
    ReleaseSemaphore(&nodesem);
}

/* ------------------------------------------------------------------ */
/* the class                                                           */

static volatile LONG zoomreq;           /* Ctrl+wheel steps not done yet */

static ULONG grid_dispatch(register Class *cl __asm("a0"), register Object *o __asm("a2"),
                           register Msg msg __asm("a1"))
{
    struct Gadget *g = (struct Gadget *)o;
    struct GridInst *gi;

    switch (msg->MethodID) {
    case OM_NEW: {
        Object *n = (Object *)DoSuperMethodA(cl, o, msg);
        if (n) {
            gi = INST_DATA(cl, n);
            gi->pane = (Pane *)GetTagData(GRIDA_Pane, 0, ((struct opSet *)msg)->ops_AttrList);
        }
        return (ULONG)n;
    }
    case GM_DOMAIN: {
        struct gpDomain *d = (struct gpDomain *)msg;
        d->gpd_Domain.Left = d->gpd_Domain.Top = 0;
        if (d->gpd_Which == GDOMAIN_MINIMUM) {
            d->gpd_Domain.Width = CELL_W + 4;
            d->gpd_Domain.Height = 80;
        } else if (d->gpd_Which == GDOMAIN_MAXIMUM) {
            d->gpd_Domain.Width = d->gpd_Domain.Height = 0x7FFF;
        } else {
            d->gpd_Domain.Width = CELL_W * 4;
            d->gpd_Domain.Height = 240;
        }
        return 1;
    }
    case GM_RENDER: {
        struct gpRender *r = (struct gpRender *)msg;
        gi = INST_DATA(cl, o);
        struct Window *w = r->gpr_GInfo ? r->gpr_GInfo->gi_Window : NULL;
        /* the layout may render before it has placed us: not inside the
         * window's borders yet means not laid out */
        if (r->gpr_RPort && w && g->Width > 0 && g->Height > 0 &&
            g->TopEdge >= w->BorderTop && g->LeftEdge >= w->BorderLeft &&
            g->TopEdge + g->Height <= w->Height - w->BorderBottom)
            render(g, r->gpr_RPort, r->gpr_GInfo->gi_DrInfo, gi->pane);
        return 0;
    }
    case GM_HITTEST:
        return GMR_GADGETHIT;
    case GM_GOACTIVE: {
        struct gpInput *in = (struct gpInput *)msg;
        struct InputEvent *ie = in->gpi_IEvent;
        GridState *s;
        LONG idx = -1, cols, rows, c, r;
        WORD ch, pad;
        gi = INST_DATA(cl, o);
        s = &gi->pane->gst;
        if (!ie || ie->ie_Class != IECLASS_RAWMOUSE)
            return GMR_NOREUSE;
        ch = cell_h(in->gpi_GInfo->gi_RastPort ? in->gpi_GInfo->gi_RastPort->Font : gfont());
        cols = cols_of(g);
        rows = rows_of(g, in->gpi_GInfo->gi_Window ? in->gpi_GInfo->gi_Window->RPort->Font : gfont());
        pad = (g->Width - cols * CELL_W) / 2;
        c = (in->gpi_Mouse.X - pad) / CELL_W;
        r = in->gpi_Mouse.Y / ch;
        if (in->gpi_Mouse.X >= pad && c < cols && r < rows) {
            idx = (s->top + r) * cols + c;
            if (idx >= s->count)
                idx = -1;
        }
        s->click_dbl = idx >= 0 && idx == s->lidx &&
                       DoubleClick(s->lsecs, s->lmics, ie->ie_TimeStamp.tv_secs, ie->ie_TimeStamp.tv_micro);
        s->lsecs = ie->ie_TimeStamp.tv_secs;
        s->lmics = ie->ie_TimeStamp.tv_micro;
        s->lidx = s->click_dbl ? -1 : idx;
        s->click_idx = idx;
        s->click_qual = ie->ie_Qualifier;
        s->click_drag = FALSE;
        *in->gpi_Termination = (UWORD)(idx & 0xFFFF);
        if (idx >= 0 && !s->click_dbl && ie->ie_Code == SELECTDOWN) {
            /* on an icon: a click, or the start of a drag */
            s->px = in->gpi_Mouse.X;
            s->py = in->gpi_Mouse.Y;
            return GMR_MEACTIVE;
        }
        return GMR_NOREUSE | GMR_VERIFY;
    }
    case GM_HANDLEINPUT: {
        struct gpInput *in = (struct gpInput *)msg;
        struct InputEvent *ie = in->gpi_IEvent;
        GridState *s;
        WORD dx, dy;
        gi = INST_DATA(cl, o);
        s = &gi->pane->gst;
        if (!ie || ie->ie_Class == IECLASS_TIMER)
            return GMR_MEACTIVE;
        if (ie->ie_Class == IECLASS_RAWMOUSE && ie->ie_Code == SELECTUP) {
            *in->gpi_Termination = (UWORD)(s->click_idx & 0xFFFF);
            return GMR_NOREUSE | GMR_VERIFY;
        }
        if (ie->ie_Class == IECLASS_RAWMOUSE && ie->ie_Code == MENUDOWN)
            return GMR_NOREUSE;
        dx = in->gpi_Mouse.X - s->px;
        dy = in->gpi_Mouse.Y - s->py;
        if (dx > DRAG_START || -dx > DRAG_START || dy > DRAG_START || -dy > DRAG_START) {
            s->click_drag = TRUE;
            s->lidx = -1;
            *in->gpi_Termination = ZDRAG_CODE;
            return GMR_NOREUSE | GMR_VERIFY;
        }
        return GMR_MEACTIVE;
    }
    case GM_GOINACTIVE:
        return 0;
    case GM_HANDLESCROLL: {
        /* the wheel over the icons (Intuition V47): scroll a row a notch */
        struct gpInput *in = (struct gpInput *)msg;
        struct InputEvent *ie = in->gpi_IEvent;
        GridState *s;
        LONG d = 0, cols, rows, total, top;
        struct TextFont *tf;
        gi = INST_DATA(cl, o);
        s = &gi->pane->gst;
        if (ie && !(ie->ie_Code & IECODE_UP_PREFIX)) {
            if (ie->ie_Code == 0x7A) d = -1;
            else if (ie->ie_Code == 0x7B) d = 1;
        }
        if (!d)
            return GMR_REUSE;
        if (ie->ie_Qualifier & IEQUALIFIER_CONTROL) {
            zoomreq -= d;               /* the main task does it */
            return GMR_NOREUSE;
        }
        tf = in->gpi_GInfo && in->gpi_GInfo->gi_Window ? in->gpi_GInfo->gi_Window->RPort->Font : gfont();
        cols = cols_of(g);
        rows = rows_of(g, tf);
        total = (s->count + cols - 1) / cols;
        top = s->top + d;
        if (top > total - rows) top = total - rows;
        if (top < 0) top = 0;
        if (top != s->top && in->gpi_GInfo) {
            struct RastPort *rp;
            s->top = top;
            s->wheeled = TRUE;
            if ((rp = ObtainGIRPort(in->gpi_GInfo))) {
                render(g, rp, in->gpi_GInfo->gi_DrInfo, gi->pane);
                ReleaseGIRPort(rp);
            }
        }
        return GMR_NOREUSE;
    }
    }
    return DoSuperMethodA(cl, o, msg);
}

/* ------------------------------------------------------------------ */
/* main task side                                                      */

BOOL grid_init(void)
{
    if (gridclass)
        return TRUE;
    if (!(gridclass = MakeClass(NULL, (STRPTR)"gadgetclass", NULL, sizeof(struct GridInst), 0)))
        return FALSE;
    gridclass->cl_Dispatcher.h_Entry = (ULONG (*)())grid_dispatch;
    return TRUE;
}

void grid_cleanup(void)
{
    int i;
    for (i = 0; i < KIND_COUNT; i++) {
        if (defobj[i])
            FreeDiskObject(defobj[i]);
        defobj[i] = NULL;
        deftried[i] = FALSE;
    }
    if (gridclass && FreeClass(gridclass))
        gridclass = NULL;
}

Object *grid_create(Pane *p, ULONG id)
{
    if (!grid_init())
        return NULL;
    p->gst.lidx = -1;
    return NewObject(gridclass, NULL,
                     GA_ID, id,
                     GA_RelVerify, TRUE,
                     GA_Immediate, TRUE,
                     GRIDA_Pane, (ULONG)p,
                     TAG_DONE);
}

static void update_scroller(Pane *p)
{
    GridState *s = &p->gst;
    struct Gadget *g = (struct Gadget *)p->grid;
    LONG cols, rows, total;
    if (!g || !p->gscroll || !p->ctx->win)
        return;
    cols = cols_of(g);
    rows = rows_of(g, gfont());
    total = (s->count + cols - 1) / cols;
    {
        struct Gadget *sg = (struct Gadget *)p->gscroll;
        /* render only once the layout has placed it */
        BOOL placed = sg->Width > 0 && sg->TopEdge >= p->ctx->win->BorderTop;
        if (placed)
            SetGadgetAttrs(sg, p->ctx->win, NULL, SCROLLER_Total, total, SCROLLER_Visible, rows,
                           SCROLLER_Top, s->top, TAG_DONE);
        else
            SetAttrs(sg, SCROLLER_Total, total, SCROLLER_Visible, rows,
                     SCROLLER_Top, s->top, TAG_DONE);
    }
}

void grid_redraw(Pane *p)
{
    if (p->grid && p->ctx->win && ((struct Gadget *)p->grid)->Width > 0) {
        /* not RefreshGList(): layout children are not in the window's
         * gadget list */
        DoGadgetMethod((struct Gadget *)p->grid, p->ctx->win, NULL, GM_RENDER, NULL,
                       (ULONG)p->ctx->win->RPort, GREDRAW_REDRAW);
        update_scroller(p);
    }
}

static void clamp_top(Pane *p)
{
    GridState *s = &p->gst;
    struct Gadget *g = (struct Gadget *)p->grid;
    LONG cols = cols_of(g), rows = rows_of(g, gfont());
    LONG total = (s->count + cols - 1) / cols;
    if (s->top > total - rows) s->top = total - rows;
    if (s->top < 0) s->top = 0;
}

/* take the pane's (new) node list */
void grid_reload(Pane *p, BOOL totop)
{
    GridState *s = &p->gst;
    struct Node *n;
    LONG c = 0;
    for (n = p->lbnodes.lh_Head; n->ln_Succ; n = n->ln_Succ)
        c++;
    nodes_lock();
    if (c > s->cap) {
        LONG ncap = c + 64;
        struct Node **v = AllocVec(ncap * sizeof(*v), MEMF_ANY);
        if (!v)
            c = s->cap;             /* show what fits */
        else {
            if (s->nodes) FreeVec(s->nodes);
            s->nodes = v;
            s->cap = ncap;
        }
    }
    s->count = 0;
    for (n = p->lbnodes.lh_Head; n->ln_Succ && s->count < c; n = n->ln_Succ)
        s->nodes[s->count++] = n;
    ReleaseSemaphore(&nodesem);
    if (totop)
        s->top = 0;
    if (p->grid) {
        clamp_top(p);
        grid_redraw(p);
    }
}

/* make the cell of entry idx visible */
void grid_show(Pane *p, LONG idx)
{
    GridState *s = &p->gst;
    struct Gadget *g = (struct Gadget *)p->grid;
    LONG cols, rows, row;
    if (!g)
        return;
    cols = cols_of(g);
    rows = rows_of(g, gfont());
    if (idx >= 0) {
        row = idx / cols;
        if (row < s->top)
            s->top = row;
        else if (row >= s->top + rows)
            s->top = row - rows + 1;
    }
    clamp_top(p);
    grid_redraw(p);
}

void grid_scroll_to(Pane *p, LONG top)
{
    p->gst.top = top;
    if (p->grid) {
        clamp_top(p);
        grid_redraw(p);
    }
}

void grid_scroll(Pane *p, LONG rows)
{
    grid_scroll_to(p, p->gst.top + rows);
}

int grid_zoom_wanted(void)
{
    LONG z = zoomreq;
    zoomreq = 0;
    return z > 0 ? 1 : z < 0 ? -1 : 0;
}

/* the size of the icons, for all windows. The caller draws them again */
BOOL grid_zoom(int dir)
{
    static const int sizes[] = { 50, 75, 100, 150, 200 };
    int i, now = ZOOM, to = 100;
    if (dir) {
        for (i = 0; i < 4 && sizes[i] < now; i++)
            ;
        i += dir > 0 ? 1 : -1;
        to = sizes[i < 0 ? 0 : i > 4 ? 4 : i];
    }
    if (to == now)
        return FALSE;
    zprefs.iconsize = to;
    return TRUE;
}

LONG grid_cols(Pane *p)
{
    return p->grid ? cols_of((struct Gadget *)p->grid) : 1;
}

LONG grid_page(Pane *p)
{
    struct Gadget *g = (struct Gadget *)p->grid;
    return g ? cols_of(g) * rows_of(g, gfont()) : 10;
}

/* the click recorded by the gadget: index, qualifier, double */
LONG grid_last_click(Pane *p, UWORD *qual, BOOL *dbl)
{
    GridState *s = &p->gst;
    *qual = s->click_qual;
    *dbl = s->click_dbl;
    return s->click_idx;
}

BOOL grid_dragging(Pane *p)
{
    return p->gst.click_drag;
}

/* the entry under window position x,y, or -1 */
LONG grid_hit(Pane *p, WORD x, WORD y)
{
    GridState *s = &p->gst;
    struct Gadget *g = (struct Gadget *)p->grid;
    LONG cols, rows, c, r, idx;
    WORD pad;
    if (!g || x < g->LeftEdge || y < g->TopEdge ||
        x >= g->LeftEdge + g->Width || y >= g->TopEdge + g->Height)
        return -1;
    x -= g->LeftEdge;
    y -= g->TopEdge;
    cols = cols_of(g);
    rows = rows_of(g, gfont());
    pad = (g->Width - cols * CELL_W) / 2;
    c = (x - pad) / CELL_W;
    r = y / cell_h(gfont());
    if (x < pad || c >= cols || r >= rows)
        return -1;
    idx = (s->top + r) * cols + c;
    return idx < s->count ? idx : -1;
}

/* draw one cell straight into the window, if it is visible: an icon
 * that came in or a type that was found need not redraw them all */
static void draw_index(Pane *p, LONG idx)
{
    GridState *s = &p->gst;
    struct Gadget *g = (struct Gadget *)p->grid;
    struct Window *w = p->ctx->win;
    struct TextFont *tf = gfont();
    struct RastPort *rp;
    struct DrawInfo *dri;
    struct TextFont *old;
    LONG cols, rows, first, c, r;
    WORD ch, pad;

    if (!g || !w || g->Width <= 0)
        return;
    cols = cols_of(g);
    rows = rows_of(g, tf);
    first = s->top * cols;
    if (idx < first || idx >= first + cols * rows || idx >= s->count)
        return;
    if (!(dri = GetScreenDrawInfo(w->WScreen)))
        return;
    rp = w->RPort;
    old = rp->Font;
    SetFont(rp, tf);
    ch = cell_h(tf);
    pad = (g->Width - cols * CELL_W) / 2;
    c = (idx - first) % cols;
    r = (idx - first) / cols;
    draw_cell(rp, dri, s, idx, g->LeftEdge + pad + c * CELL_W, g->TopEdge + r * ch, ch,
              idx == p->cursor && p->id == p->ctx->active);
    SetFont(rp, old);
    FreeScreenDrawInfo(w->WScreen, dri);
}

void grid_redraw_entry(Pane *p, ZEntry *e)
{
    GridState *s = &p->gst;
    struct Gadget *g = (struct Gadget *)p->grid;
    LONG i, first, last;

    if (!g || !p->ctx->win)
        return;
    first = s->top * cols_of(g);
    last = first + cols_of(g) * rows_of(g, gfont());
    for (i = first; i < last && i < s->count; i++) {
        ZEntry *x = NULL;
        GetListBrowserNodeAttrs(s->nodes[i], LBNA_UserData, (ULONG)&x, TAG_DONE);
        if (x == e) {
            draw_index(p, i);
            return;
        }
    }
}

/* TRUE while visible cells still wait for their icons */
BOOL grid_pending(Pane *p)
{
    GridState *s = &p->gst;
    struct Gadget *g = (struct Gadget *)p->grid;
    LONG i, first, last;

    if (!g || p->arc || p->rem || !p->ctx->win)
        return FALSE;
    first = s->top * cols_of(g);
    last = first + cols_of(g) * rows_of(g, gfont());
    for (i = first; i < last && i < s->count; i++) {
        ZEntry *e = NULL;
        GetListBrowserNodeAttrs(s->nodes[i], LBNA_UserData, (ULONG)&e, TAG_DONE);
        if (e && (e->flags & ZEF_HASINFO) && !(e->flags & ZEF_ICONTRIED))
            return TRUE;
    }
    return FALSE;
}

/* ---- small pictures of images (thumbs.c makes them) ----------------- */

/* the first image in sight without one, or NULL */
static ZEntry *thumb_missing(Pane *p)
{
    ULONG max;
    GridState *s = &p->gst;
    struct Gadget *g = (struct Gadget *)p->grid;
    LONG i, first, last;
    if (!g || p->arc || p->rem || !p->ctx->win || zprefs.nothumbs || p->virt == VIRT_DEVICES || !thumbs_room(&max))
        return NULL;
    first = s->top * cols_of(g);
    last = first + cols_of(g) * rows_of(g, gfont());
    for (i = first; i < last && i < s->count; i++) {
        ZEntry *e = NULL;
        GetListBrowserNodeAttrs(s->nodes[i], LBNA_UserData, (ULONG)&e, TAG_DONE);
        if (e && e->kind == KIND_IMAGE && e->dtype < 0 && e->size && !(e->flags & ZEF_THUMBTRIED))
            return e;
    }
    return NULL;
}

static UWORD thumb_w(void) { return CELL_W - 6; }

static void thumb_next(Pane *p)
{
    ZEntry *e = thumb_missing(p);
    if (e && thumbs_want(p, e, thumb_w(), ICON_H - 2, zcompact))
        e->flags |= ZEF_THUMBTRIED;
}

/* also while the one asked for is being made */
BOOL grid_thumbs_pending(Pane *p)
{
    return thumb_missing(p) != NULL || (p->grid && !zprefs.nothumbs && !thumbs_idle());
}

void grid_thumbs_drop(Pane *p)
{
    ULONG i;
    nodes_lock();
    for (i = 0; i < p->lst.count; i++) {
        ZEntry *e = p->lst.ent[i];
        thumb_free(e->thumb);
        e->thumb = NULL;
        e->flags &= ~ZEF_THUMBTRIED;
    }
    ReleaseSemaphore(&nodesem);
}

/* all the pictures of all panes: how much they are */
static ULONG thumbs_sum(void)
{
    ZWinCtx *c;
    ULONG sum = 0, k;
    int i;
    FOR_WINDOWS(c)
        for (i = 0; i < ZPANES; i++)
            for (k = 0; k < c->pane[i].lst.count; k++)
                if (c->pane[i].lst.ent[k]->thumb)
                    sum += c->pane[i].lst.ent[k]->thumb->bytes;
    return sum;
}

/* Too many: those out of sight go, the ones of other panes first, until a
 * quarter is free. They come from the disk again when they are looked at. */
static void thumbs_trim(Pane *p, ULONG max)
{
    ZWinCtx *c;
    ULONG sum = thumbs_sum();
    int i, round;
    if (sum <= max)
        return;
    max -= max / 4;
    for (round = 0; round < 2; round++)
        FOR_WINDOWS(c)
            for (i = 0; i < ZPANES && sum > max; i++) {
                Pane *q = &c->pane[i];
                ULONG k;
                LONG first = 0, last = 0;
                if ((q == p) != round)
                    continue;
                if (q->grid) {
                    struct Gadget *g = (struct Gadget *)q->grid;
                    first = q->gst.top * cols_of(g);
                    last = first + cols_of(g) * rows_of(g, gfont());
                    if (last > q->gst.count)
                        last = q->gst.count;
                    for (; first < last; first++) {     /* a mark for those in sight */
                        ZEntry *e = NULL;
                        GetListBrowserNodeAttrs(q->gst.nodes[first], LBNA_UserData, (ULONG)&e, TAG_DONE);
                        if (e && e->thumb)
                            e->thumb->seen = TRUE;
                    }
                }
                for (k = 0; k < q->lst.count; k++) {
                    ZEntry *e = q->lst.ent[k];
                    if (!e->thumb)
                        continue;
                    if (!e->thumb->seen && sum > max) {
                        sum -= e->thumb->bytes;
                        thumb_free(e->thumb);
                        e->thumb = NULL;
                        e->flags &= ~ZEF_THUMBTRIED;
                    } else
                        e->thumb->seen = FALSE;
                }
            }
}

void grid_thumb(Pane *p, ZEntry *e, ZThumb *t, UWORD tw)
{
    ULONG max;
    if (!t)
        return;
    if (tw != thumb_w() || zprefs.nothumbs || !p->grid) {       /* changed meanwhile */
        thumb_free(t);
        e->flags &= ~ZEF_THUMBTRIED;
        return;
    }
    thumbs_room(&max);
    nodes_lock();
    thumb_free(e->thumb);
    e->thumb = t;
    thumbs_trim(p, max);
    ReleaseSemaphore(&nodesem);
    grid_redraw_entry(p, e);
}

/* load the icons of the visible cells for up to IDLE_MS, and draw each
 * cell as its icon comes; TRUE if any came */
BOOL grid_idle(Pane *p)
{
    GridState *s = &p->gst;
    struct Gadget *g = (struct Gadget *)p->grid;
    LONG i, first, last;
    ULONG t0 = zmillis();
    BOOL got = FALSE;
    if (s->wheeled && g) {
        s->wheeled = FALSE;
        update_scroller(p);             /* the wheel moved the icons */
    }
    char path[ZPATH_MAX];

    if (!g || p->arc || p->rem || !p->ctx->win)
        return FALSE;
    first = s->top * cols_of(g);
    last = first + cols_of(g) * rows_of(g, gfont());
    for (i = first; i < last && i < s->count && zmillis() - t0 < IDLE_MS; i++) {
        ZEntry *e = NULL;
        GetListBrowserNodeAttrs(s->nodes[i], LBNA_UserData, (ULONG)&e, TAG_DONE);
        if (!e || !(e->flags & ZEF_HASINFO) || (e->flags & ZEF_ICONTRIED))
            continue;
        e->flags |= ZEF_ICONTRIED;
        entry_icon_path(p, e, path, sizeof(path));
        e->icon = GetIconTags((STRPTR)path,
                              ICONGETA_FailIfUnavailable, TRUE,
                              ICONGETA_Screen, (ULONG)p->ctx->win->WScreen,
                              TAG_DONE);
        if (e->icon) {
            got = TRUE;
            draw_index(p, i);
        }
    }
    if (thumbs_idle())
        thumb_next(p);
    return got;
}
