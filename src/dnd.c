/*
 * Zorro - dragging files out of a pane.
 *
 * The list view is a subclass of listbrowser.gadget: a press on a
 * selected row that moves sideways (or out of the list) ends the gadget
 * with the code ZDRAG_CODE instead of becoming a drag-select. The icon
 * view does the same in grid.c. The window then follows the drag (the
 * button is still down, so its SELECTUP comes as IDCMP_MOUSEBUTTONS) and
 * gui.c drops the files where the button is let go.
 *
 * Like the grid, the class runs on the input.device task: it only
 * records and decides, the main task does the rest.
 */
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/gadgetclass.h>
#include <intuition/cghooks.h>
#include <intuition/pointerclass.h>
#include <devices/inputevent.h>
#include <graphics/gfx.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/utility.h>
#include <proto/listbrowser.h>
#include <gadgets/listbrowser.h>
#include <clib/alib_protos.h>
#include <string.h>

#include "zorro.h"

#define ZLBA_Pane    (TAG_USER + 0x5A0101)
#define DRAG_SIDE    10          /* sideways pixels before a press drags */
#define DRAG_ANY     5           /* pixels any way: drag the selection, or sweep */

#define Q_SHIFT (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)
#define Q_MODS  (IEQUALIFIER_CONTROL | IEQUALIFIER_LALT | IEQUALIFIER_RALT)

static Class *zlbclass;
static Object *dragptr;
static struct BitMap *ptrbm;

struct ZlbInst {
    Pane *pane;
    WORD  x0, y0;
    BOOL  armed;                /* pressed on a row */
    BOOL  wassel;               /* ... that was selected before the press */
    BOOL  shift;                /* ... with Shift held: a drag that moves */
    BOOL  sweep;                /* selecting rows by dragging up or down */
    LONG  arow, crow;           /* first and current row of the sweep */
};

static ZEntry *row_entry(Pane *p, LONG row, struct Node **np)
{
    struct Node *n;
    LONG i = 0;
    for (n = p->lbnodes.lh_Head; n->ln_Succ; n = n->ln_Succ, i++)
        if (i == row) {
            ZEntry *e = NULL;
            GetListBrowserNodeAttrs(n, LBNA_UserData, (ULONG)&e, TAG_DONE);
            if (np) *np = n;
            return e;
        }
    return NULL;
}

/* rows of the pane: those selected before the press keep a mark, so a
 * drag of several rows can give back what the press took away */
static void mark_selection(Pane *p)
{
    struct Node *n;
    for (n = p->lbnodes.lh_Head; n->ln_Succ; n = n->ln_Succ) {
        ULONG s = 0;
        ZEntry *e = NULL;
        GetListBrowserNodeAttrs(n, LBNA_Selected, (ULONG)&s, LBNA_UserData, (ULONG)&e, TAG_DONE);
        if (e) {
            if (s) e->flags |= ZEF_PRESEL;
            else e->flags &= ~ZEF_PRESEL;
        }
    }
}

static WORD title_h(struct gpInput *in)
{
    struct RastPort *rp = in->gpi_GInfo && in->gpi_GInfo->gi_Window ? in->gpi_GInfo->gi_Window->RPort : NULL;
    return (rp && rp->Font ? rp->Font->tf_YSize : 8) + 6;
}

static void redraw(Object *o, struct GadgetInfo *gi)
{
    struct RastPort *rp = ObtainGIRPort(gi);
    if (rp) {
        DoMethod(o, GM_RENDER, (ULONG)gi, (ULONG)rp, GREDRAW_REDRAW);
        ReleaseGIRPort(rp);
    }
}

/* the listbrowser of 3.2 has no drag-select: the rows between the
 * pressed one and the one under the pointer get selected, and the list
 * scrolls while the pointer is above or below it */
static void sweep_to(Class *cl, Object *o, struct gpInput *in, struct ZlbInst *zi, BOOL tick)
{
    struct Gadget *g = (struct Gadget *)o;
    struct Window *w = in->gpi_GInfo ? in->gpi_GInfo->gi_Window : NULL;
    Pane *p = zi->pane;
    LONG fh = w && w->RPort->Font ? w->RPort->Font->tf_YSize : 8;
    LONG th = fh + 6, rowh = (fh > ZICONH ? fh : ZICONH) + 1;
    LONG top = 0, total = 0, vis, row, ntop, a, b, i;
    WORD y = in->gpi_Mouse.Y;
    struct Node *n;

    DoSuperMethod(cl, o, OM_GET, LISTBROWSER_Top, (ULONG)&top);
    DoSuperMethod(cl, o, OM_GET, LISTBROWSER_TotalNodes, (ULONG)&total);
    if (total <= 0)
        return;
    vis = (g->Height - th - 4) / rowh;
    if (vis < 1) vis = 1;
    ntop = top;
    if (y < th) {
        if (tick && ntop > 0) ntop--;
        row = ntop;
    } else if (y >= g->Height - 2) {
        if (tick && ntop + vis < total) ntop++;
        row = ntop + vis - 1;
    } else
        row = top + (y - th) / rowh;
    if (row >= total) row = total - 1;
    if (row < 0) row = 0;
    if (row == zi->crow && ntop == top)
        return;
    zi->crow = row;
    a = zi->arow < row ? zi->arow : row;
    b = zi->arow < row ? row : zi->arow;
    for (n = p->lbnodes.lh_Head, i = 0; n->ln_Succ; n = n->ln_Succ, i++)
        SetListBrowserNodeAttrs(n, LBNA_Selected, i >= a && i <= b, TAG_DONE);
    if (ntop != top) {
        struct TagItem t[2] = { { LISTBROWSER_Top, (ULONG)ntop }, { TAG_DONE, 0 } };
        DoSuperMethod(cl, o, OM_SET, (ULONG)t, 0);
    }
    if (in->gpi_GInfo)
        redraw(o, in->gpi_GInfo);
}

/* the left edge after a notch of sideways scrolling, -1 if it stays */
LONG dnd_list_left(Object *o, LONG d)
{
    struct Gadget *g = (struct Gadget *)o;
    LONG left = 0, virt = 0, max, to;
    GetAttr(LISTBROWSER_Left, o, (ULONG *)&left);
    GetAttr(LISTBROWSER_VirtualWidth, o, (ULONG *)&virt);
    max = virt - (g->Width - 24);       /* the scroller and the borders */
    to = left + d * 40;
    if (to > max) to = max;
    if (to < 0) to = 0;
    return to == left ? -1 : to;
}

static ULONG zlb_dispatch(register Class *cl __asm("a0"), register Object *o __asm("a2"),
                          register Msg msg __asm("a1"))
{
    struct Gadget *g = (struct Gadget *)o;
    struct ZlbInst *zi;

    switch (msg->MethodID) {
    case OM_NEW: {
        Object *n = (Object *)DoSuperMethodA(cl, o, msg);
        if (n) {
            zi = INST_DATA(cl, n);
            zi->pane = (Pane *)GetTagData(ZLBA_Pane, 0, ((struct opSet *)msg)->ops_AttrList);
            zi->armed = zi->sweep = FALSE;
        }
        return (ULONG)n;
    }
    case GM_GOACTIVE: {
        struct gpInput *in = (struct gpInput *)msg;
        struct InputEvent *ie = in->gpi_IEvent;
        BOOL cand;
        ULONG r;
        zi = INST_DATA(cl, o);
        zi->armed = zi->sweep = FALSE;
        /* a plain press in the rows (not the titles or the scrollers) */
        cand = zi->pane && ie && ie->ie_Class == IECLASS_RAWMOUSE && ie->ie_Code == SELECTDOWN &&
               !(ie->ie_Qualifier & Q_MODS) &&
               in->gpi_Mouse.Y > title_h(in) && in->gpi_Mouse.X < g->Width - 20 &&
               in->gpi_Mouse.Y < g->Height - 14;
        if (cand)
            mark_selection(zi->pane);
        r = DoSuperMethodA(cl, o, msg);
        if ((r & (GMR_NOREUSE | GMR_REUSE)) && !(r & GMR_VERIFY)) {
            /* a press that ends at once and says nothing (empty space):
             * still tell the window, so the pane becomes the active one */
            *in->gpi_Termination = ZACTIVE_CODE;
            return r | GMR_VERIFY;
        }
        if (cand && !(r & (GMR_NOREUSE | GMR_REUSE))) {        /* GMR_MEACTIVE is 0 */
            LONG sel = -1;
            zi->shift = (ie->ie_Qualifier & Q_SHIFT) != 0;
            if (zi->shift) {
                /* Shift may just have deselected the row: count it */
                LONG fh = in->gpi_GInfo && in->gpi_GInfo->gi_Window ? title_h(in) - 6 : 8, top = 0;
                DoSuperMethod(cl, o, OM_GET, LISTBROWSER_Top, (ULONG)&top);
                sel = top + (in->gpi_Mouse.Y - title_h(in)) / ((fh > ZICONH ? fh : ZICONH) + 1);
                if (!row_entry(zi->pane, sel, NULL))
                    sel = -1;
            } else
                DoSuperMethod(cl, o, OM_GET, LISTBROWSER_Selected, (ULONG)&sel);
            if (sel >= 0) {
                ZEntry *e = row_entry(zi->pane, sel, NULL);
                zi->armed = TRUE;
                zi->wassel = e && (e->flags & ZEF_PRESEL);
                zi->arow = zi->crow = sel;
                zi->x0 = in->gpi_Mouse.X;
                zi->y0 = in->gpi_Mouse.Y;
                zi->pane->gst.click_idx = sel;
            }
        }
        return r;
    }
    case GM_HANDLEINPUT: {
        struct gpInput *in = (struct gpInput *)msg;
        struct InputEvent *ie = in->gpi_IEvent;
        ULONG r;
        zi = INST_DATA(cl, o);
        if (zi->sweep) {
            if (ie && ie->ie_Class == IECLASS_RAWMOUSE &&
                (ie->ie_Code == SELECTUP || ie->ie_Code == MENUDOWN)) {
                zi->sweep = FALSE;
                zi->pane->gst.sweep_a = zi->arow;
                zi->pane->gst.sweep_b = zi->crow;
                *in->gpi_Termination = ZSWEEP_CODE;
                return GMR_NOREUSE | GMR_VERIFY;
            }
            if (ie)
                sweep_to(cl, o, in, zi, ie->ie_Class == IECLASS_TIMER);
            return GMR_MEACTIVE;
        }
        /* any event but a button press or release can be a move (a
         * tablet or a commodity sends NEWPOINTERPOS, not RAWMOUSE) */
        if (zi->armed && ie && ie->ie_Class != IECLASS_TIMER &&
            !(ie->ie_Class == IECLASS_RAWMOUSE && ie->ie_Code != IECODE_NOBUTTON)) {
            WORD x = in->gpi_Mouse.X, y = in->gpi_Mouse.Y;
            WORD dx = x - zi->x0, dy = y - zi->y0;
            if (dx < 0) dx = -dx;
            if (dy < 0) dy = -dy;
            /* a press on the selection drags it any way; on another row,
             * sideways drags that row and up or down selects rows */
            if (((zi->wassel || zi->shift) && (dx > DRAG_ANY || dy > DRAG_ANY)) ||
                (dx > DRAG_SIDE && dx > dy) || x < 0 || x >= g->Width) {
                zi->armed = FALSE;
                *in->gpi_Termination = ZDRAG_CODE;
                return GMR_NOREUSE | GMR_VERIFY;
            }
            if (dy > DRAG_ANY) {
                zi->armed = FALSE;
                zi->sweep = TRUE;
                sweep_to(cl, o, in, zi, FALSE);
                return GMR_MEACTIVE;
            }
        }
        r = DoSuperMethodA(cl, o, msg);
        if (!(r & (GMR_NOREUSE | GMR_REUSE)) && ie &&
            ie->ie_Class == IECLASS_RAWMOUSE && ie->ie_Code == SELECTUP) {
            /* a click on a row that was already selected: the 3.2
             * listbrowser stays active after the release and says
             * nothing; end it here so the window hears the click */
            *in->gpi_Termination = zi->armed && !zi->shift ? ZCLICK_CODE : ZACTIVE_CODE;
            zi->armed = FALSE;
            return GMR_NOREUSE | GMR_VERIFY;
        }
        if (r & (GMR_NOREUSE | GMR_REUSE)) {
            zi->armed = FALSE;
            if (!(r & GMR_VERIFY)) {
                *in->gpi_Termination = ZACTIVE_CODE;
                r |= GMR_VERIFY;
            }
        }
        return r;
    }
    case GM_HANDLESCROLL: {
        /* the wheel (Intuition V47): Shift scrolls sideways */
        struct gpInput *in = (struct gpInput *)msg;
        struct InputEvent *ie = in->gpi_IEvent;
        if (ie && !(ie->ie_Code & IECODE_UP_PREFIX) && (ie->ie_Code == 0x7A || ie->ie_Code == 0x7B) &&
            (ie->ie_Qualifier & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT))) {
            LONG left = dnd_list_left(o, ie->ie_Code == 0x7A ? -1 : 1);
            if (left >= 0) {
                struct TagItem t[2] = { { LISTBROWSER_Left, (ULONG)left }, { TAG_DONE, 0 } };
                DoSuperMethod(cl, o, OM_SET, (ULONG)t, 0);
                if (in->gpi_GInfo)
                    redraw(o, in->gpi_GInfo);
            }
            return GMR_NOREUSE;
        }
        break;
    }
    case GM_GOINACTIVE:
        zi = INST_DATA(cl, o);
        zi->armed = zi->sweep = FALSE;
        break;
    case OM_SET:
    case OM_UPDATE: {
        /* the superclass renders a change only for its own objects
         * (OCLASS(o) == cl): a subclass must do it */
        ULONG r = DoSuperMethodA(cl, o, msg);
        struct GadgetInfo *gi = ((struct opSet *)msg)->ops_GInfo;
        if (r && gi) {
            struct RastPort *rp = ObtainGIRPort(gi);
            if (rp) {
                DoMethod(o, GM_RENDER, (ULONG)gi, (ULONG)rp, GREDRAW_UPDATE);
                ReleaseGIRPort(rp);
            }
        }
        return r;
    }
    }
    return DoSuperMethodA(cl, o, msg);
}

/* ------------------------------------------------------------------ */
/* the pointer while dragging: an arrow with a sheet of paper          */

static const char *ptrart[16] = {
    "22..............",
    "212.............",
    "2112............",
    "21112...........",
    "211112..........",
    "2111112.........",
    "2112222222222...",
    "212.2333333332..",
    "22..2322222232..",
    "2...2333333332..",
    ".....2322222232.",
    ".....2333333332.",
    ".....2322222232.",
    ".....2333333332.",
    ".....2222222222.",
    "................",
};

static void make_pointer(void)
{
    int y, x;
    if (!(ptrbm = AllocBitMap(16, 16, 2, BMF_CLEAR, NULL)))
        return;
    for (y = 0; y < 16; y++) {
        UWORD p0 = 0, p1 = 0;
        for (x = 0; x < 16; x++) {
            int c = ptrart[y][x] == '.' ? 0 : ptrart[y][x] - '0';
            if (c & 1) p0 |= 0x8000 >> x;
            if (c & 2) p1 |= 0x8000 >> x;
        }
        ((UWORD *)ptrbm->Planes[0])[y * (ptrbm->BytesPerRow / 2)] = p0;
        ((UWORD *)ptrbm->Planes[1])[y * (ptrbm->BytesPerRow / 2)] = p1;
    }
    dragptr = NewObject(NULL, (STRPTR)POINTERCLASS,
                        POINTERA_BitMap, (ULONG)ptrbm,
                        POINTERA_WordWidth, 1,
                        POINTERA_XOffset, 0,
                        POINTERA_YOffset, 0,
                        TAG_DONE);
}

/* ------------------------------------------------------------------ */

BOOL dnd_init(void)
{
    if (zlbclass)
        return TRUE;
    if (!ListBrowserBase)
        return FALSE;
    if (!(zlbclass = MakeClass(NULL, NULL, LISTBROWSER_GetClass(), sizeof(struct ZlbInst), 0)))
        return FALSE;
    zlbclass->cl_Dispatcher.h_Entry = (ULONG (*)())zlb_dispatch;
    make_pointer();
    return TRUE;
}

void dnd_cleanup(void)
{
    if (dragptr)
        DisposeObject(dragptr);
    dragptr = NULL;
    if (ptrbm) {
        WaitBlit();
        FreeBitMap(ptrbm);
    }
    ptrbm = NULL;
    if (zlbclass && FreeClass(zlbclass))
        zlbclass = NULL;
}

/* a listbrowser for pane p that knows about dragging */
Object *dnd_listbrowser(Pane *p, ULONG tag1, ...)
{
    if (!dnd_init())
        return NewObjectA(LISTBROWSER_GetClass(), NULL, (struct TagItem *)&tag1);
    {
        struct TagItem tags[2];
        tags[0].ti_Tag = ZLBA_Pane;
        tags[0].ti_Data = (ULONG)p;
        tags[1].ti_Tag = TAG_MORE;
        tags[1].ti_Data = (ULONG)&tag1;
        return NewObjectA(zlbclass, NULL, tags);
    }
}

Object *dnd_pointer(void)
{
    return dragptr;
}

/* a list-view drag began: give back the rows the press deselected, if
 * it was on one of several that were selected */
void dnd_list_restore(Pane *p)
{
    struct Node *n;
    LONG i = 0, at = p->gst.click_idx;
    BOOL was = FALSE;
    for (n = p->lbnodes.lh_Head; n->ln_Succ; n = n->ln_Succ, i++)
        if (i == at) {
            ZEntry *e = NULL;
            GetListBrowserNodeAttrs(n, LBNA_UserData, (ULONG)&e, TAG_DONE);
            was = e && (e->flags & ZEF_PRESEL);
        }
    if (!was)
        return;
    pane_detach(p);
    for (n = p->lbnodes.lh_Head; n->ln_Succ; n = n->ln_Succ) {
        ZEntry *e = NULL;
        GetListBrowserNodeAttrs(n, LBNA_UserData, (ULONG)&e, TAG_DONE);
        if (e)
            SetListBrowserNodeAttrs(n, LBNA_Selected, (e->flags & ZEF_PRESEL) != 0, TAG_DONE);
    }
    pane_attach(p);
}

/* the row of a pane's list view at window position x,y, or -1 */
LONG dnd_list_hit(Pane *p, WORD x, WORD y)
{
    struct Gadget *g = (struct Gadget *)p->lb;
    struct Window *w = p->ctx->win;
    LONG top = 0, total = 0, row, rowh, th, fh;
    if (!g || !w || x < g->LeftEdge || x >= g->LeftEdge + g->Width - 20 ||
        y < g->TopEdge || y >= g->TopEdge + g->Height)
        return -1;
    fh = w->RPort->Font ? w->RPort->Font->tf_YSize : 8;
    th = fh + 6;                        /* see title_h() */
    rowh = (fh > ZICONH ? fh : ZICONH) + 1;     /* the icons, spacing 1 */
    y -= g->TopEdge + th;
    if (y < 0)
        return -1;
    GetAttr(LISTBROWSER_Top, (Object *)g, (ULONG *)&top);
    GetAttr(LISTBROWSER_TotalNodes, (Object *)g, (ULONG *)&total);
    row = top + y / rowh;
    return row < total ? row : -1;
}
