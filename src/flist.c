/*
 * Zorro - the list of a pane, and the one of Places.
 *
 * A gadget class of our own in the place of listbrowser.gadget. That one
 * wants a node of 400 bytes for every file, and draws the whole list for
 * every change. This one draws straight from the rows of its owner, only
 * those in sight, and remembers what it has drawn of each (ZLook): a sync
 * after any change draws the rows that look different now and no others.
 * Scrolling moves the picture and draws the rows that came in.
 *
 * A row is drawn into a small bitmap first and copied from there: it does
 * not flicker, and what sticks out of the list is cut off without a clip
 * region. The bitmap is one for all lists.
 *
 * The two scrollers are scroller.gadgets that belong to the gadget: it
 * places them, draws them and hands them the mouse.
 *
 * The class runs on the input.device task too (mouse, wheel): no DOS, no
 * waiting for the main task. The rows are guarded by a semaphore. Whoever
 * draws has the layer first and the semaphore second, and who changes the
 * rows (zl_lock) has only the semaphore, so they cannot wait for each other.
 */
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/gadgetclass.h>
#include <intuition/cghooks.h>
#include <devices/inputevent.h>
#include <gadgets/scroller.h>
#include <graphics/gfx.h>
#include <graphics/layers.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/layers.h>
#include <proto/utility.h>
#include <proto/scroller.h>
#include <clib/alib_protos.h>
#include <string.h>

#include "zorro.h"

#define ZLA_List    (TAG_USER + 0x5A0201)
#define ZLA_Sync    (TAG_USER + 0x5A0202)       /* TRUE: everything again */

#define VS_W        18          /* the scrollers */
#define HS_H        (zcompact ? 11 : 14)
#define DRAG_SIDE   10          /* sideways pixels before a press drags */
#define DRAG_ANY    5           /* pixels any way: drag the selection, or sweep */
#define EDGE        3           /* this near to a line between titles moves it */
#define COL_MIN     24

#define Q_SHIFT (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)
#define Q_TOGGLE (IEQUALIFIER_CONTROL | IEQUALIFIER_LCOMMAND | IEQUALIFIER_RCOMMAND)

static Class *zlclass;
static struct SignalSemaphore rowsem;

/* the bitmap for one row: of whom, how wide, and what is in it */
static struct BitMap *buf;
static struct RastPort brp;
static WORD bufw, bufh;
static LONG users;

struct ZlInst {
    ZList  *l;
    Object *vs, *hs, *sub;      /* the scrollers; sub: the one that has the mouse */
    LONG    vtop, vtot, vvis, hleft, htot, hvis;        /* what they were told last */
    WORD    gx, gy, gw, gh;     /* where everything was laid out for */
    WORD    x0, y0;
    LONG    arow, crow;         /* the row pressed, the one reached */
    ULONG   ord;                /* the order of the rows when it was pressed */
    BYTE    mode;               /* M_xxx */
    BOOL    wassel, toggled;
    WORD    col, mark;          /* a title pressed; the line that is moved */
};
enum { M_NONE, M_ARMED, M_SWEEP, M_TITLE, M_WIDTH, M_SCROLL };

void zl_lock(void)
{
    static BOOL made;
    if (!made) {
        InitSemaphore(&rowsem);
        made = TRUE;
    }
    ObtainSemaphore(&rowsem);
}

void zl_unlock(void)
{
    ReleaseSemaphore(&rowsem);
}

static struct TextFont *lfont(void)
{
    return zdri && zdri->dri_Font ? zdri->dri_Font : zscr->RastPort.Font;
}

static UWORD pen(int i) { return zdri ? zdri->dri_Pens[i] : i == BACKGROUNDPEN ? 0 : 1; }

/* ------------------------------------------------------------------ */
/* geometry: all relative to the gadget                                */

static LONG row_h(ZList *l, LONG i)
{
    return l->op->height ? l->op->height(l, i) : l->rowh;
}

/* the first row that may be on top, so that the last one is seen whole */
static LONG top_max(ZList *l)
{
    LONG i = l->n, h = l->bh;
    if (l->rowh <= 0)
        return 0;
    if (!l->op->height)
        return l->n > h / l->rowh ? l->n - (h / l->rowh > 0 ? h / l->rowh : 1) : 0;
    while (i > 0 && (h -= row_h(l, i - 1)) >= 0)
        i--;
    return i > 0 && i == l->n ? i - 1 : i;
}

static void clamp(ZList *l)
{
    LONG m = top_max(l), lm = l->virt - l->bw;
    if (l->top > m) l->top = m;
    if (l->top < 0) l->top = 0;
    if (l->left > lm) l->left = lm;
    if (l->left < 0) l->left = 0;
}

/* sizes from the gadget's box: columns, rows, which scrollers */
static void measure(struct Gadget *g, ZList *l)
{
    LONG inner = g->Width - VS_W - 4, i, rest, sum = 0;
    WORD w[ZLCOLS];
    l->fh = lfont()->tf_YSize;
    l->th = l->op->titles ? l->fh + 7 : 0;
    l->bx = 2;
    l->by = l->th + 2;
    l->bw = inner > 0 ? inner : 0;
    /* the second column takes what the others leave, but not less than half */
    for (i = 0; i < l->ncols; i++)
        if (i != 1)
            sum += w[i] = l->ucw[i] ? l->ucw[i] : l->defw[i];
    rest = l->bw - sum;
    if (l->ncols > 2) {
        LONG half = (l->bw - w[0]) / 2;
        /* (a little less than half is better than a scroller) */
        if (rest < half * 5 / 6) rest = half;
        if (rest < 120) rest = 120;
    }
    w[1] = l->ucw[1] ? l->ucw[1] : rest;
    /* wider than needed only when the last one can grow */
    if (sum + w[1] < l->bw)
        w[l->ncols - 1] += l->bw - sum - w[1];
    for (i = 0, sum = 0; i < l->ncols; i++) {
        l->cw[i] = w[i];
        sum += w[i];
    }
    l->virt = sum;
    l->hs = sum > l->bw;
    l->bh = g->Height - l->by - (l->hs ? HS_H + 1 : 1);
    if (l->bh < 0) l->bh = 0;
}

/* the row at y (from the top of the list's rows), -1 above, n or more below */
static LONG row_at(ZList *l, LONG y)
{
    LONG i, h;
    if (y < 0)
        return -1;
    if (!l->op->height)
        return l->top + y / l->rowh;
    for (i = l->top; i < l->n; i++) {
        h = row_h(l, i);
        if (y < h)
            return i;
        y -= h;
    }
    return l->n;
}

/* how many rows are seen whole */
static LONG rows_whole(ZList *l)
{
    LONG i, h = l->bh;
    if (l->rowh <= 0)
        return 1;
    if (!l->op->height)
        return l->bh / l->rowh > 0 ? l->bh / l->rowh : 1;
    for (i = l->top; i < l->n && (h -= row_h(l, i)) >= 0; i++)
        ;
    return i > l->top ? i - l->top : 1;
}

/* ------------------------------------------------------------------ */
/* drawing                                                             */

static void line_v(struct RastPort *rp, WORD x, WORD y0, WORD y1, int p, WORD w)
{
    if (y1 < y0) return;
    SetAPen(rp, pen(p));
    RectFill(rp, x, y0, x + w - 1, y1);
}

/* as many characters as fit in w pixels */
static LONG fit(struct RastPort *rp, const char *s, LONG n, LONG w)
{
    struct TextFont *tf = rp->Font;
    struct TextExtent te;
    if (w <= 0)
        return 0;
    if (!(tf->tf_Flags & FPF_PROPORTIONAL) && !tf->tf_CharKern) {
        LONG k = w / tf->tf_XSize;
        return n < k ? n : k;
    }
    return TextFit(rp, (STRPTR)s, n, &te, NULL, 1, w, 32767);
}

/* a text in a column: x and w are the column's, two pixels of it are the line */
void zl_text(struct RastPort *rp, const char *s, WORD x, WORD y, WORD w, BOOL right)
{
    LONG n = s ? strlen(s) : 0;
    if (!n || (n = fit(rp, s, n, w - (right ? 8 : 6))) <= 0)
        return;
    x += 2;
    if (right)
        x += w - 8 - TextLength(rp, (STRPTR)s, n);
    Move(rp, x, y);
    Text(rp, (STRPTR)s, n);
}

/* the bitmap, for rows of this list */
static BOOL buf_need(ZList *l, struct RastPort *rp)
{
    WORD w = l->virt > l->bw ? l->virt : l->bw, h = l->rowh > l->th ? l->rowh : l->th;
    if (buf && w <= bufw && h <= bufh)
        return TRUE;
    if (w < bufw) w = bufw;
    if (h < bufh) h = bufh;
    if (buf) {
        WaitBlit();
        FreeBitMap(buf);
    }
    w = (w + 31) & ~15;
    bufw = bufh = 0;
    if (!(buf = AllocBitMap(w, h + 2, GetBitMapAttr(rp->BitMap, BMA_DEPTH), BMF_MINPLANES, rp->BitMap)))
        return FALSE;
    InitRastPort(&brp);
    brp.BitMap = buf;
    SetFont(&brp, lfont());
    bufw = w;
    bufh = h;
    return TRUE;
}

static void buf_free(void)
{
    if (buf) {
        WaitBlit();
        FreeBitMap(buf);
    }
    buf = NULL;
    bufw = bufh = 0;
}

/* row i at x, y of rp, all its columns; h: how high */
static void draw_cells(ZList *l, struct RastPort *rp, LONG i, WORD x, WORD y, WORD h, LONG from, LONG to)
{
    BOOL sel = l->op->selected(l, i);
    WORD c, cx = 0;
    SetDrMd(rp, JAM1);
    SetAPen(rp, pen(sel ? FILLPEN : BACKGROUNDPEN));
    if (to > l->virt) to = l->virt;
    RectFill(rp, x + from, y, x + to - 1, y + h - 1);
    for (c = 0; c < l->ncols; c++) {
        WORD w = l->cw[c];
        if (cx + w > from && cx < to) {
            if (c < l->ncols - 1) {
                line_v(rp, x + cx + w - 2, y, y + h - 1, SHADOWPEN, 1);
                line_v(rp, x + cx + w - 1, y, y + h - 1, SHINEPEN, 1);
            }
            SetAPen(rp, pen(sel ? FILLTEXTPEN : TEXTPEN));
            l->op->cell(l, rp, i, c, x + cx, y, w, h, sel);
        }
        cx += w;
    }
}

/* row i of the list at the y-th line of its rows */
static void draw_row(struct Gadget *g, ZList *l, struct RastPort *rp, LONG i, WORD y)
{
    WORD h = row_h(l, i), H = h, X = g->LeftEdge + l->bx, Y = g->TopEdge + l->by + y;
    if (y + H > l->bh)
        H = l->bh - y;
    if (H <= 0 || l->bw <= 0)
        return;
    if (buf_need(l, rp)) {
        draw_cells(l, &brp, i, 0, 0, h, l->left, l->left + l->bw);
        BltBitMapRastPort(buf, l->left, 0, rp, X, Y, l->bw, H, 0xC0);
    } else if (H == h && !l->left && l->virt <= l->bw)
        draw_cells(l, rp, i, X, Y, h, 0, l->bw);        /* no memory: as well as it goes */
    else {
        SetAPen(rp, pen(BACKGROUNDPEN));
        RectFill(rp, X, Y, X + l->bw - 1, Y + H - 1);
    }
}

/* below the last row: only the lines between the columns */
static void draw_rest(struct Gadget *g, ZList *l, struct RastPort *rp, WORD y)
{
    WORD X = g->LeftEdge + l->bx, Y = g->TopEdge + l->by, c, x = -l->left;
    if (y >= l->bh || l->bw <= 0)
        return;
    SetAPen(rp, pen(BACKGROUNDPEN));
    RectFill(rp, X, Y + y, X + l->bw - 1, Y + l->bh - 1);
    for (c = 0; c < l->ncols - 1; c++) {
        x += l->cw[c];
        if (x - 2 >= 0 && x - 2 < l->bw) line_v(rp, X + x - 2, Y + y, Y + l->bh - 1, SHADOWPEN, 1);
        if (x - 1 >= 0 && x - 1 < l->bw) line_v(rp, X + x - 1, Y + y, Y + l->bh - 1, SHINEPEN, 1);
    }
}

static void draw_titles(struct Gadget *g, ZList *l, struct RastPort *rp)
{
    WORD X = g->LeftEdge, Y = g->TopEdge, c, cx = 0, h = l->th - 1, R = X + l->bx + l->bw;
    struct RastPort *t = &brp;
    if (!l->th || l->bw <= 0)
        return;
    /* the frame of the titles: dark above and at the left, bright at the right */
    line_v(rp, X, Y, Y + l->th - 1, SHADOWPEN, 1);
    SetAPen(rp, pen(SHADOWPEN));
    RectFill(rp, X, Y, R - 1, Y);
    line_v(rp, R, Y, Y + l->th - 1, SHINEPEN, 1);
    if (!buf_need(l, rp)) {
        SetAPen(rp, pen(FILLPEN));
        RectFill(rp, X + 1, Y + 1, R - 1, Y + h);
        return;
    }
    SetDrMd(t, JAM1);
    SetAPen(t, pen(FILLPEN));
    RectFill(t, 0, 0, l->virt - 1, h - 1);
    for (c = 0; c < l->ncols; c++) {
        WORD w = l->cw[c], room = w;
        if (c < l->ncols - 1) {
            line_v(t, cx + w - 2, 0, h - 1, SHADOWPEN, 1);
            line_v(t, cx + w - 1, 0, h - 1, SHINEPEN, 1);
        }
        SetAPen(t, pen(FILLTEXTPEN));
        if (c == l->sortcol) {
            /* the order: a small arrow */
            WORD ax = cx + (l->op->right[c] ? 4 : w - 12), ay = h / 2 - 2, k;
            if (w > 40) {
                for (k = 0; k < 4; k++)
                    RectFill(t, ax + k, ay + (l->sortrev ? 3 - k : k), ax + 6 - k, ay + (l->sortrev ? 3 - k : k));
                room -= l->op->right[c] ? 0 : 12;
            }
        }
        zl_text(t, l->op->titles[c], cx, (h - l->fh) / 2 + brp.Font->tf_Baseline, room, l->op->right[c]);
        cx += w;
    }
    BltBitMapRastPort(buf, l->left, 0, rp, X + l->bx, Y + 1, l->bw, h, 0xC0);
    SetAPen(rp, pen(FILLPEN));
    RectFill(rp, X + 1, Y + 1, X + l->bx - 1, Y + h);
}

static void draw_frame(struct Gadget *g, ZList *l, struct RastPort *rp)
{
    WORD X = g->LeftEdge, Y = g->TopEdge + l->th, R = X + l->bx + l->bw + 1, B = Y + 2 + l->bh;
    SetAPen(rp, pen(SHINEPEN));
    RectFill(rp, X, Y, R - 1, Y + 1);
    RectFill(rp, X, Y + 2, X + 1, B - 1);
    SetAPen(rp, pen(SHADOWPEN));
    RectFill(rp, R - 1, Y + 1, R, B);
    RectFill(rp, X + 1, B, R, B);
    if (l->th) {        /* beside the titles, above the scroller */
        SetAPen(rp, pen(BACKGROUNDPEN));
        RectFill(rp, R, g->TopEdge, X + g->Width - 1, Y - 1);
    }
}

/* the scrollers: places, and what they show; only what changed */
static void bars(struct Gadget *g, struct ZlInst *zi, struct GadgetInfo *gi, struct RastPort *rp, BOOL full)
{
    ZList *l = zi->l;
    LONG vis, tot;
    zl_lock();                          /* (Places looks at the labels for the heights) */
    tot = l->n;
    /* rows of different heights: so that top_max() is the end */
    vis = l->op->height ? tot - top_max(l) : rows_whole(l);
    zl_unlock();
    if (zi->vs) {
        if (full) {
            struct TagItem t[] = {
                { GA_Left, g->LeftEdge + g->Width - VS_W }, { GA_Top, g->TopEdge + l->th },
                { GA_Width, VS_W }, { GA_Height, g->Height - l->th },
                { SCROLLER_Total, tot }, { SCROLLER_Visible, vis }, { SCROLLER_Top, l->top }, { TAG_DONE, 0 } };
            DoMethod(zi->vs, OM_SET, (ULONG)t, NULL);
            DoMethod(zi->vs, GM_LAYOUT, (ULONG)gi, 0);
            DoMethod(zi->vs, GM_RENDER, (ULONG)gi, (ULONG)rp, GREDRAW_REDRAW);
        } else if (zi->vtop != l->top || zi->vtot != tot || zi->vvis != vis) {
            struct TagItem t[] = { { SCROLLER_Total, tot }, { SCROLLER_Visible, vis }, { SCROLLER_Top, l->top }, { TAG_DONE, 0 } };
            DoMethod(zi->vs, OM_SET, (ULONG)t, (ULONG)gi);
        }
        zi->vtop = l->top; zi->vtot = tot; zi->vvis = vis;
    }
    if (zi->hs && l->hs) {
        if (full) {
            struct TagItem t[] = {
                { GA_Left, g->LeftEdge }, { GA_Top, g->TopEdge + g->Height - HS_H },
                { GA_Width, g->Width - VS_W }, { GA_Height, HS_H },
                { SCROLLER_Total, l->virt }, { SCROLLER_Visible, l->bw }, { SCROLLER_Top, l->left }, { TAG_DONE, 0 } };
            DoMethod(zi->hs, OM_SET, (ULONG)t, NULL);
            DoMethod(zi->hs, GM_LAYOUT, (ULONG)gi, 0);
            DoMethod(zi->hs, GM_RENDER, (ULONG)gi, (ULONG)rp, GREDRAW_REDRAW);
        } else if (zi->hleft != l->left || zi->htot != l->virt || zi->hvis != l->bw) {
            struct TagItem t[] = { { SCROLLER_Total, l->virt }, { SCROLLER_Visible, l->bw }, { SCROLLER_Top, l->left }, { TAG_DONE, 0 } };
            DoMethod(zi->hs, OM_SET, (ULONG)t, (ULONG)gi);
        }
        zi->hleft = l->left; zi->htot = l->virt; zi->hvis = l->bw;
    }
}

/* Make the screen show the list as it is now. full: nothing on it is ours */
static void draw(struct Gadget *g, struct ZlInst *zi, struct GadgetInfo *gi, struct RastPort *rp, BOOL full)
{
    ZList *l = zi->l;
    struct Window *w = gi->gi_Window;
    struct TextFont *old = rp->Font;
    LONG i, y, k;
    /* the layout may draw before it has placed us: not inside the window's
     * borders yet means not laid out */
    if (!w || g->Width < VS_W + 20 || g->Height < 30 || g->TopEdge < w->BorderTop || g->LeftEdge < w->BorderLeft ||
        g->TopEdge + g->Height > w->Height - w->BorderBottom || !l->rowh)
        return;
    LockLayerRom(rp->Layer);
    zl_lock();
    if (zi->gx != g->LeftEdge || zi->gy != g->TopEdge || zi->gw != g->Width || zi->gh != g->Height || l->remeasure) {
        zi->gx = g->LeftEdge; zi->gy = g->TopEdge; zi->gw = g->Width; zi->gh = g->Height;
        l->remeasure = FALSE;
        full = TRUE;
        measure(g, l);
        k = l->bh / (l->minh ? l->minh : l->rowh) + 2;
        if (k > l->maxlook) {
            if (l->look) FreeVec(l->look);
            l->maxlook = (l->look = AllocVec(k * sizeof(ZLook), MEMF_ANY)) ? k : 0;
        }
    }
    clamp(l);
    SetFont(rp, lfont());
    SetDrMd(rp, JAM1);
    if (full || l->stale) {
        draw_titles(g, l, rp);
        draw_frame(g, l, rp);
        l->nlook = 0;
        l->resty = -1;
    } else if (l->left != l->dleft || l->titlechg) {
        draw_titles(g, l, rp);
        if (l->left != l->dleft) {
            l->nlook = 0;
            l->resty = -1;
        }
    }
    l->titlechg = FALSE;
    if (l->nlook && l->top != l->dtop) {
        /* move what stays in sight */
        LONG d = l->top - l->dtop, a = d < 0 ? -d : d, whole = l->bh / l->rowh;
        if (!l->op->height && a < whole && !(w->Flags & WFLG_SIMPLE_REFRESH)) {
            WORD X = g->LeftEdge + l->bx, Y = g->TopEdge + l->by;
            /* (whole rows only: the last one may be cut) */
            LONG keep = l->nlook < whole ? l->nlook : whole;
            SetBPen(rp, pen(BACKGROUNDPEN));
            ScrollRaster(rp, 0, d * l->rowh, X, Y, X + l->bw - 1, Y + whole * l->rowh - 1);
            if (d > 0) {
                keep -= d;
                if (keep < 0) keep = 0;
                memmove(l->look, l->look + d, keep * sizeof(ZLook));
                l->nlook = keep;
            } else {
                keep += a;
                if (keep > whole) keep = whole;
                memmove(l->look + a, l->look, (keep - a) * sizeof(ZLook));
                memset(l->look, 0, a * sizeof(ZLook));
                l->nlook = keep;
            }
            l->resty = -1;
        } else
            l->nlook = 0;
    }
    l->dtop = l->top;
    l->dleft = l->left;
    for (i = l->top, k = 0, y = 0; i < l->n && y < l->bh; i++, k++) {
        ZLook now;
        l->op->look(l, i, &now);
        if (k >= l->nlook || l->look[k].a != now.a || l->look[k].b != now.b)
            draw_row(g, l, rp, i, y);
        if (k < l->maxlook)
            l->look[k] = now;
        y += row_h(l, i);
    }
    l->nlook = k < l->maxlook ? k : l->maxlook;
    if (y < l->bh && y != l->resty)
        draw_rest(g, l, rp, y);
    l->resty = y;
    /* only the damaged parts take what is drawn now: once more, later */
    l->stale = (rp->Layer->Flags & LAYERUPDATING) != 0;
    zl_unlock();
    SetFont(rp, old);
    bars(g, zi, gi, rp, full);
    UnlockLayerRom(rp->Layer);
}

static void sync(struct Gadget *g, struct ZlInst *zi, struct GadgetInfo *gi, BOOL full)
{
    struct RastPort *rp;
    if (gi && (rp = ObtainGIRPort(gi))) {
        draw(g, zi, gi, rp, full);
        ReleaseGIRPort(rp);
    }
}

/* ------------------------------------------------------------------ */
/* the mouse                                                           */

/* the column whose title is at x, or, edge: whose right end is */
static WORD col_at(ZList *l, LONG x, BOOL edge)
{
    LONG at = l->bx - l->left;
    WORD c;
    for (c = 0; c < l->ncols; c++) {
        at += l->cw[c];
        if (edge && c && x >= at - 1 - EDGE && x <= at - 1 + EDGE)
            return c;
        if (!edge && x < at)
            return c;
    }
    return -1;
}

/* the line that shows how wide a column will be; the same again removes it */
static void mark(struct Gadget *g, ZList *l, struct GadgetInfo *gi, WORD x)
{
    struct RastPort *rp;
    if (x < l->bx || x >= l->bx + l->bw || !(rp = ObtainGIRPort(gi)))
        return;
    SetDrMd(rp, COMPLEMENT);
    RectFill(rp, g->LeftEdge + x, g->TopEdge + 1, g->LeftEdge + x, g->TopEdge + l->by + l->bh - 1);
    SetDrMd(rp, JAM1);
    ReleaseGIRPort(rp);
}

/* an event for one of the scrollers, then the list as it says */
static ULONG to_bar(struct Gadget *g, struct ZlInst *zi, struct gpInput *in)
{
    struct gpInput m = *in;
    struct Gadget *s = (struct Gadget *)zi->sub;
    ZList *l = zi->l;
    LONG v = 0;
    ULONG r;
    m.gpi_Mouse.X -= s->LeftEdge - g->LeftEdge;
    m.gpi_Mouse.Y -= s->TopEdge - g->TopEdge;
    r = DoMethodA((Object *)s, (Msg)&m);
    GetAttr(SCROLLER_Top, (Object *)s, (ULONG *)&v);
    if (zi->sub == zi->vs) {
        zi->vtop = v;
        l->top = v;
    } else {
        zi->hleft = v;
        l->left = v;
    }
    if (l->top != l->dtop || l->left != l->dleft)
        sync(g, zi, in->gpi_GInfo, FALSE);
    return r;
}

static ULONG done(ZList *l, struct gpInput *in, UWORD code, LONG row)
{
    zl_lock();
    l->ev_row = row;
    l->ev_ord = l->ord;
    l->ev_code = code;
    zl_unlock();
    *in->gpi_Termination = code;
    return GMR_NOREUSE | GMR_VERIFY;
}

static ULONG press(struct Gadget *g, struct ZlInst *zi, struct gpInput *in)
{
    ZList *l = zi->l;
    struct InputEvent *ie = in->gpi_IEvent;
    WORD x = in->gpi_Mouse.X, y = in->gpi_Mouse.Y;
    LONG row;
    zi->mode = M_NONE;
    if (!ie || ie->ie_Class != IECLASS_RAWMOUSE || !in->gpi_GInfo || !zi->gw)
        return GMR_NOREUSE;
    if (x >= g->Width - VS_W || (l->hs && y >= g->Height - HS_H)) {
        ULONG r;
        zi->sub = x >= g->Width - VS_W ? zi->vs : zi->hs;
        if (!zi->sub || y < l->th)
            return done(l, in, ZACTIVE_CODE, -1);
        r = to_bar(g, zi, in);
        if (r & (GMR_NOREUSE | GMR_REUSE)) {
            DoMethod(zi->sub, GM_GOINACTIVE, (ULONG)in->gpi_GInfo, 0);
            return done(l, in, ZACTIVE_CODE, -1);
        }
        zi->mode = M_SCROLL;
        return GMR_MEACTIVE;
    }
    if (y < l->by) {
        if (!l->th || y >= l->th)
            return done(l, in, ZACTIVE_CODE, -1);
        if ((zi->col = col_at(l, x, TRUE)) >= 0) {
            zi->mode = M_WIDTH;
            zi->x0 = x;
            mark(g, l, in->gpi_GInfo, zi->mark = x);
            return GMR_MEACTIVE;
        }
        zi->col = col_at(l, x, FALSE);
        zi->mode = M_TITLE;
        return GMR_MEACTIVE;
    }
    zl_lock();
    row = y < l->by + l->bh ? row_at(l, y - l->by) : -1;
    if (row >= l->n)
        row = -1;
    zi->wassel = row >= 0 && l->op->selected(l, row);
    zi->toggled = FALSE;
    zi->ord = l->ord;
    if (row < 0 || (l->op->fixed && l->op->fixed(l, row))) {
        l->lrow = -1;
        zl_unlock();
        return done(l, in, ZACTIVE_CODE, -1);
    }
    if (l->op->titles && row == l->lrow && !(ie->ie_Qualifier & (Q_SHIFT | Q_TOGGLE)) &&
        DoubleClick(l->lsecs, l->lmics, ie->ie_TimeStamp.tv_secs, ie->ie_TimeStamp.tv_micro)) {
        l->lrow = -1;
        l->op->select(l, row, row, TRUE);
        zl_unlock();
        sync(g, zi, in->gpi_GInfo, FALSE);
        return done(l, in, ZDOUBLE_CODE, row);
    }
    l->lsecs = ie->ie_TimeStamp.tv_secs;
    l->lmics = ie->ie_TimeStamp.tv_micro;
    l->lrow = row;
    if (ie->ie_Qualifier & (Q_SHIFT | Q_TOGGLE)) {
        /* one more, or (when the button is let go) one less */
        zi->toggled = TRUE;
        l->lrow = -1;           /* not the first half of a double click */
        l->op->select(l, row, row, FALSE);
    } else if (!zi->wassel)
        l->op->select(l, row, row, TRUE);
    zl_unlock();
    sync(g, zi, in->gpi_GInfo, FALSE);
    zi->arow = zi->crow = row;
    zi->x0 = x;
    zi->y0 = y;
    zi->mode = M_ARMED;
    return GMR_MEACTIVE;
}

/* the rows between the pressed one and the one under the pointer are
 * selected; above or below the list it scrolls */
static void sweep_to(struct Gadget *g, struct ZlInst *zi, struct gpInput *in, BOOL tick)
{
    ZList *l = zi->l;
    LONG y = in->gpi_Mouse.Y - l->by, row;
    zl_lock();
    if (y < 0) {
        if (tick) l->top -= 1 - y / (2 * l->rowh);      /* farther out: faster */
        clamp(l);
        row = l->top;
    } else if (y >= l->bh) {
        if (tick) l->top += 1 + (y - l->bh) / (2 * l->rowh);
        clamp(l);
        row = l->top + rows_whole(l) - 1;
    } else
        row = row_at(l, y);
    if (row >= l->n) row = l->n - 1;
    if (row < 0) row = 0;
    if (l->n && zi->arow < l->n && (row != zi->crow || l->top != l->dtop)) {
        zi->crow = row;
        l->op->select(l, zi->arow, row, TRUE);
    }
    zl_unlock();
    sync(g, zi, in->gpi_GInfo, FALSE);
}

static ULONG moved(struct Gadget *g, struct ZlInst *zi, struct gpInput *in)
{
    ZList *l = zi->l;
    struct InputEvent *ie = in->gpi_IEvent;
    WORD x = in->gpi_Mouse.X, y = in->gpi_Mouse.Y;
    BOOL mouse = ie && ie->ie_Class == IECLASS_RAWMOUSE;
    BOOL up = mouse && ie->ie_Code == SELECTUP, menu = mouse && ie->ie_Code == MENUDOWN;
    ULONG r;

    if (!ie)
        return GMR_MEACTIVE;
    /* the folder changed while the button is down: the row pressed may be
     * another file now, so nothing is done with it */
    if ((zi->mode == M_ARMED || zi->mode == M_SWEEP) && zi->ord != l->ord) {
        zi->mode = M_NONE;
        l->lrow = -1;
        return done(l, in, ZACTIVE_CODE, -1);
    }
    switch (zi->mode) {
    case M_SCROLL:
        r = to_bar(g, zi, in);
        if (r & (GMR_NOREUSE | GMR_REUSE)) {
            DoMethod(zi->sub, GM_GOINACTIVE, (ULONG)in->gpi_GInfo, 0);
            zi->mode = M_NONE;
            return done(l, in, ZACTIVE_CODE, -1) | (r & GMR_REUSE);
        }
        return GMR_MEACTIVE;
    case M_WIDTH:
        if (up || menu) {
            zi->mode = M_NONE;
            if (up && zi->mark != zi->x0) {
                LONG w = l->cw[zi->col] + zi->mark - zi->x0;
                l->ucw[zi->col] = w < COL_MIN ? COL_MIN : w > 2000 ? 2000 : w;
                l->remeasure = TRUE;
            }
            sync(g, zi, in->gpi_GInfo, TRUE);   /* always: rows may have been drawn under the line */
            return done(l, in, ZACTIVE_CODE, -1);
        }
        if (x < l->bx) x = l->bx;
        if (x >= l->bx + l->bw) x = l->bx + l->bw - 1;
        if (x != zi->mark) {
            mark(g, l, in->gpi_GInfo, zi->mark);
            mark(g, l, in->gpi_GInfo, zi->mark = x);
        }
        return GMR_MEACTIVE;
    case M_TITLE:
        if (menu)
            return done(l, in, ZACTIVE_CODE, -1);
        if (up)
            return y >= 0 && y < l->th && zi->col > 0 && col_at(l, x, FALSE) == zi->col ?
                   done(l, in, ZTITLE_CODE, zi->col) : done(l, in, ZACTIVE_CODE, -1);
        return GMR_MEACTIVE;
    case M_SWEEP:
        if (up || menu) {
            zi->mode = M_NONE;
            l->ev_from = zi->arow;
            return done(l, in, ZSWEEP_CODE, zi->crow);
        }
        sweep_to(g, zi, in, ie->ie_Class == IECLASS_TIMER);
        return GMR_MEACTIVE;
    case M_ARMED:
        if (up) {
            zi->mode = M_NONE;
            if (zi->wassel) {
                /* the click on a selected row: it alone, or with Shift not it */
                zl_lock();
                if (zi->arow < l->n && !zi->toggled)
                    l->op->select(l, zi->arow, zi->arow, TRUE);
                else if (zi->arow < l->n)
                    l->op->deselect(l, zi->arow);
                zl_unlock();
                sync(g, zi, in->gpi_GInfo, FALSE);
            }
            return done(l, in, zi->toggled ? ZTOGGLE_CODE : ZCLICK_CODE, zi->arow);
        }
        if (menu) {
            zi->mode = M_NONE;
            return done(l, in, zi->toggled ? ZTOGGLE_CODE : ZCLICK_CODE, zi->arow);
        }
        /* any event but a button press or release can be a move (a tablet
         * or a commodity sends NEWPOINTERPOS, not RAWMOUSE) */
        if (l->op->titles && ie->ie_Class != IECLASS_TIMER &&
            !(mouse && ie->ie_Code != IECODE_NOBUTTON)) {
            WORD dx = x - zi->x0, dy = y - zi->y0;
            if (dx < 0) dx = -dx;
            if (dy < 0) dy = -dy;
            /* a press on the selection drags it any way; on another row,
             * sideways drags that row and up or down selects rows */
            if (((zi->wassel || zi->toggled) && (dx > DRAG_ANY || dy > DRAG_ANY)) ||
                (dx > DRAG_SIDE && dx > dy) || x < 0 || x >= g->Width) {
                zi->mode = M_NONE;
                l->lrow = -1;
                return done(l, in, ZDRAG_CODE, zi->arow);
            }
            if (dy > DRAG_ANY) {
                zi->mode = M_SWEEP;
                l->lrow = -1;
                sweep_to(g, zi, in, FALSE);
            }
        }
        return GMR_MEACTIVE;
    }
    return GMR_NOREUSE;
}

/* ------------------------------------------------------------------ */
/* the class                                                           */

static ULONG zl_dispatch(register Class *cl __asm("a0"), register Object *o __asm("a2"),
                         register Msg msg __asm("a1"))
{
    struct Gadget *g = (struct Gadget *)o;
    struct ZlInst *zi;

    switch (msg->MethodID) {
    case OM_NEW: {
        Object *n = (Object *)DoSuperMethodA(cl, o, msg);
        if (n) {
            zi = INST_DATA(cl, n);
            memset(zi, 0, sizeof(*zi));
            zi->l = (ZList *)GetTagData(ZLA_List, 0, ((struct opSet *)msg)->ops_AttrList);
            zi->vs = NewObject(SCROLLER_GetClass(), NULL, SCROLLER_Orientation, SORIENT_VERT, SCROLLER_Arrows, TRUE, TAG_DONE);
            if (zi->l->ncols > 2)
                zi->hs = NewObject(SCROLLER_GetClass(), NULL, SCROLLER_Orientation, SORIENT_HORIZ, SCROLLER_Arrows, TRUE,
                                   SCROLLER_ArrowDelta, 16, TAG_DONE);
            users++;
        }
        return (ULONG)n;
    }
    case OM_DISPOSE:
        zi = INST_DATA(cl, o);
        if (zi->vs) DisposeObject(zi->vs);
        if (zi->hs) DisposeObject(zi->hs);
        zl_lock();
        if (zi->l->o == o)
            zi->l->o = NULL;
        if (!--users)
            buf_free();
        zl_unlock();
        break;
    case OM_SET:
    case OM_UPDATE: {
        struct opSet *s = (struct opSet *)msg;
        ULONG full = GetTagData(ZLA_Sync, ~0UL, s->ops_AttrList);
        if (full != ~0UL) {
            zi = INST_DATA(cl, o);
            sync(g, zi, s->ops_GInfo, full != 0);
            return 0;
        }
        break;
    }
    case GM_DOMAIN: {
        struct gpDomain *d = (struct gpDomain *)msg;
        LONG fh = lfont()->tf_YSize;
        zi = INST_DATA(cl, o);
        d->gpd_Domain.Left = d->gpd_Domain.Top = 0;
        if (d->gpd_Which == GDOMAIN_MAXIMUM)
            d->gpd_Domain.Width = d->gpd_Domain.Height = 0x7FFF;
        else {
            d->gpd_Domain.Width = VS_W + (d->gpd_Which == GDOMAIN_MINIMUM ? 60 : 160);
            d->gpd_Domain.Height = 40 + fh * (d->gpd_Which == GDOMAIN_MINIMUM ? 2 : 10);
        }
        return 1;
    }
    case GM_LAYOUT:
        return 0;
    case GM_RENDER: {
        struct gpRender *r = (struct gpRender *)msg;
        zi = INST_DATA(cl, o);
        if (r->gpr_RPort && r->gpr_GInfo)
            draw(g, zi, r->gpr_GInfo, r->gpr_RPort, r->gpr_Redraw == GREDRAW_REDRAW);
        return 0;
    }
    case GM_HITTEST:
        return GMR_GADGETHIT;
    case GM_GOACTIVE:
        return press(g, INST_DATA(cl, o), (struct gpInput *)msg);
    case GM_HANDLEINPUT:
        return moved(g, INST_DATA(cl, o), (struct gpInput *)msg);
    case GM_GOINACTIVE:
        zi = INST_DATA(cl, o);
        if (zi->mode == M_SCROLL)
            DoMethodA(zi->sub, msg);
        else if (zi->mode == M_WIDTH)
            sync(g, zi, ((struct gpGoInactive *)msg)->gpgi_GInfo, TRUE);
        zi->mode = M_NONE;
        return 0;
    case GM_HANDLESCROLL: {
        /* the wheel (Intuition V47): Shift scrolls sideways */
        struct gpInput *in = (struct gpInput *)msg;
        struct InputEvent *ie = in->gpi_IEvent;
        LONG v = 0, h = 0;
        zi = INST_DATA(cl, o);
        if (!ie)
            return GMR_REUSE;
        switch (ie->ie_Code) {
        case 0x7A: v = -1; break;
        case 0x7B: v = 1; break;
        case 0x7C: h = -1; break;
        case 0x7D: h = 1; break;
        default: return GMR_REUSE;
        }
        if (ie->ie_Qualifier & Q_SHIFT) {
            h = v;
            v = 0;
        }
        if (zi->gw) {
            zl_lock();
            zi->l->top += v * 3;
            zi->l->left += h * 40;
            clamp(zi->l);
            zl_unlock();
            sync(g, zi, in->gpi_GInfo, FALSE);
        }
        return GMR_NOREUSE;
    }
    }
    return DoSuperMethodA(cl, o, msg);
}

/* ------------------------------------------------------------------ */
/* main task side                                                      */

BOOL zl_init(void)
{
    if (zlclass)
        return TRUE;
    if (!(zlclass = MakeClass(NULL, (STRPTR)"gadgetclass", NULL, sizeof(struct ZlInst), 0)))
        return FALSE;
    zlclass->cl_Dispatcher.h_Entry = (ULONG (*)())zl_dispatch;
    return TRUE;
}

void zl_cleanup(void)
{
    if (zlclass && FreeClass(zlclass))
        zlclass = NULL;
}

/* the gadget of l, whose op, ncols, defw and rows are set */
Object *zl_create(ZList *l, ULONG id)
{
    if (!zl_init())
        return NULL;
    l->nlook = 0;
    l->stale = TRUE;
    l->lrow = -1;
    return l->o = NewObject(zlclass, NULL, GA_ID, id, GA_RelVerify, TRUE, GA_Immediate, TRUE,
                            ZLA_List, (ULONG)l, TAG_DONE);
}

/* what it remembers of the screen; its owner goes */
void zl_free(ZList *l)
{
    if (l->look)
        FreeVec(l->look);
    l->look = NULL;
    l->maxlook = l->nlook = 0;
}

/* the screen as the list is now; all: draw everything again */
void zl_sync(ZList *l, BOOL all)
{
    if (l->o && l->ctx->win)
        SetGadgetAttrs((struct Gadget *)l->o, l->ctx->win, NULL, ZLA_Sync, all, TAG_DONE);
}

/* The message with this code has come: which row it was (and where a sweep
 * began). There is room for one event only: when the user was faster than
 * we are, the row belongs to a later message, and this one gets none. A
 * title counts whatever the rows are by now */
BOOL zl_event(ZList *l, UWORD code, LONG *row, LONG *from)
{
    BOOL ok;
    zl_lock();
    *row = l->ev_row;
    *from = l->ev_from;
    ok = l->ev_code == code && *row >= 0 && (code == ZTITLE_CODE || (l->ev_ord == l->ord && *row < l->n));
    if (l->ev_code == code && code != ZTITLE_CODE)
        l->ev_code = 0;
    zl_unlock();
    return ok;
}

/* the rows change: how many, how high. The caller has zl_lock() */
void zl_rows(ZList *l, LONG n, WORD rowh)
{
    l->n = n;
    l->ord++;
    l->lrow = -1;               /* no double click on what is a different file now */
    if (l->rowh != rowh) {
        l->rowh = rowh;
        l->remeasure = TRUE;
    }
}

/* only new rows below the others: a press or a click that is going on stays
 * good. The caller has zl_lock() */
void zl_more(ZList *l, LONG n, WORD rowh)
{
    LONG last = l->lrow;
    ULONG ord = l->ord;
    zl_rows(l, n, rowh);
    l->lrow = last;
    l->ord = ord;
}

/* row i into sight */
void zl_show(ZList *l, LONG i)
{
    LONG v;
    if (i >= 0 && l->bh) {
        zl_lock();
        if (i < l->top)
            l->top = i;
        else {
            while (l->top < i && (v = rows_whole(l)) <= i - l->top)
                l->top += l->op->height ? 1 : i - l->top - v + 1;
        }
        zl_unlock();
    }
    zl_sync(l, FALSE);
}

/* by so many rows, or pixels sideways */
void zl_scroll(ZList *l, LONG rows, LONG side)
{
    zl_lock();
    l->top += rows;
    l->left += side;
    clamp(l);
    zl_unlock();
    zl_sync(l, FALSE);
}

LONG zl_page(ZList *l)
{
    LONG v = l->bh ? rows_whole(l) : 10;
    return v > 2 ? v - 1 : 1;
}

/* the row at window position x, y; -1: none, -2: the empty space below */
LONG zl_hit(ZList *l, WORD x, WORD y)
{
    struct Gadget *g = (struct Gadget *)l->o;
    LONG r;
    if (!g || !l->bh)
        return -1;
    x -= g->LeftEdge + l->bx;
    y -= g->TopEdge + l->by;
    if (x < 0 || y < 0 || x >= l->bw || y >= l->bh)
        return -1;
    r = row_at(l, y);
    return r < l->n ? r : -2;
}
