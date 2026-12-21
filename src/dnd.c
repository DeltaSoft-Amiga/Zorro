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

#define Q_MODS (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT | IEQUALIFIER_CONTROL | \
                IEQUALIFIER_LALT | IEQUALIFIER_RALT)

static Class *zlbclass;
static Object *dragptr;
static struct BitMap *ptrbm;

struct ZlbInst {
    Pane *pane;
    WORD  x0, y0;
    BOOL  armed;                /* pressed on a selected row */
};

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
            zi->armed = FALSE;
        }
        return (ULONG)n;
    }
    case GM_GOACTIVE: {
        struct gpInput *in = (struct gpInput *)msg;
        struct InputEvent *ie = in->gpi_IEvent;
        BOOL cand;
        ULONG r;
        zi = INST_DATA(cl, o);
        zi->armed = FALSE;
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
            DoSuperMethod(cl, o, OM_GET, LISTBROWSER_Selected, (ULONG)&sel);
            if (sel >= 0) {
                zi->armed = TRUE;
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
        /* any event but a button press or release can be a move (a
         * tablet or a commodity sends NEWPOINTERPOS, not RAWMOUSE) */
        if (zi->armed && ie && ie->ie_Class != IECLASS_TIMER &&
            !(ie->ie_Class == IECLASS_RAWMOUSE && ie->ie_Code != IECODE_NOBUTTON)) {
            WORD x = in->gpi_Mouse.X, y = in->gpi_Mouse.Y;
            WORD dx = x - zi->x0, dy = y - zi->y0;
            BOOL horiz = zi->pane->ctx && zi->pane->ctx->split == SPLIT_HORIZ;
            if (dx < 0) dx = -dx;
            if (dy < 0) dy = -dy;
            /* sideways, or out of the list (up/down only when the other
             * pane is there: otherwise that scrolls a drag-select) */
            if ((dx > DRAG_SIDE && dx > dy) || x < 0 || x >= g->Width ||
                (horiz && (y < 0 || y >= g->Height))) {
                zi->armed = FALSE;
                *in->gpi_Termination = ZDRAG_CODE;
                return GMR_NOREUSE | GMR_VERIFY;
            }
        }
        r = DoSuperMethodA(cl, o, msg);
        if (r & (GMR_NOREUSE | GMR_REUSE)) {
            zi->armed = FALSE;
            if (!(r & GMR_VERIFY)) {
                *in->gpi_Termination = ZACTIVE_CODE;
                r |= GMR_VERIFY;
            }
        }
        return r;
    }
    case GM_GOINACTIVE:
        zi = INST_DATA(cl, o);
        zi->armed = FALSE;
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
    rowh = (fh > 16 ? fh : 16) + 1;     /* 16 pixel icons, spacing 1 */
    y -= g->TopEdge + th;
    if (y < 0)
        return -1;
    GetAttr(LISTBROWSER_Top, (Object *)g, (ULONG *)&top);
    GetAttr(LISTBROWSER_TotalNodes, (Object *)g, (ULONG *)&total);
    row = top + y / rowh;
    return row < total ? row : -1;
}
