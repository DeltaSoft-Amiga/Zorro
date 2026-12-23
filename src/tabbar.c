/*
 * Zorro - the tab bar of a pane, a gadget of our own.
 *
 * clicktab.gadget cannot tell which tab is at a position, so files could
 * not be let go on one and tabs could not be dragged; it also loses memory
 * each time it gets new labels. This one draws straight from the pane's
 * tabs (tab[i].label, curtab).
 *
 * Like the icon view, the class runs on the input.device task: it only
 * notes what happened (ev, a, b) and ends with GMR_VERIFY; the main task
 * asks with tabbar_event() when the GADGETUP arrives.
 */
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/gadgetclass.h>
#include <intuition/cghooks.h>
#include <intuition/imageclass.h>
#include <devices/inputevent.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/utility.h>
#include <clib/alib_protos.h>
#include <string.h>

#include "zorro.h"

#define TBA_Pane   (TAG_USER + 0x5A0201)
#define PAD        8            /* left and right of a label */
#define CLOSEW     14           /* room for the cross */
#define DRAG_START 6

static Class *tbclass;

struct TbInst {
    Pane *pane;
    WORD  press;                /* tab the button went down on, -1 */
    BOOL  close;                /* ... on its cross */
    BOOL  drag;                 /* it is being dragged */
    WORD  px;
    WORD  mark;                 /* place shown while dragging: before tab mark, -1 */
    WORD  target;               /* tab under dragged files, -1 */
    WORD  ev, a, b;             /* what happened, for the main task */
};

/* the tabs' left edges, inside the gadget: x[n] is the end of the last */
static void lay_out(Pane *p, struct TextFont *tf, WORD width, WORD *x)
{
    struct RastPort rp;
    WORD w[ZTABS_MAX];
    LONG total = 0, i, n = p->ntabs;
    if (n > ZTABS_MAX) n = ZTABS_MAX;
    InitRastPort(&rp);
    SetFont(&rp, tf);
    for (i = 0; i < n; i++) {
        SetSoftStyle(&rp, FSF_BOLD, FSF_BOLD);  /* as wide as when it is shown */
        w[i] = TextLength(&rp, (STRPTR)p->tab[i].label, strlen(p->tab[i].label)) + 2 * PAD + CLOSEW;
        if (w[i] < 40) w[i] = 40;
        total += w[i];
    }
    x[0] = 0;
    if (total > width - 1) {
        /* too many: the wide ones give way until all fit */
        LONG cap = width / n, left = width - 1, k = n;
        BOOL again = TRUE;
        UBYTE fixed[ZTABS_MAX];
        memset(fixed, 0, sizeof(fixed));
        while (again && k) {
            again = FALSE;
            cap = left / k;
            for (i = 0; i < n; i++)
                if (!fixed[i] && w[i] <= cap) {
                    fixed[i] = 1;
                    left -= w[i];
                    k--;
                    again = TRUE;
                    if (k) cap = left / k;
                }
        }
        for (i = 0; i < n; i++)
            if (!fixed[i])
                w[i] = cap;
    }
    for (i = 0; i < n; i++)
        x[i + 1] = x[i] + w[i];
}

static void draw_tab(struct RastPort *rp, UWORD *pens, struct TbInst *t, int i,
                     WORD x0, WORD y0, WORD x1, WORD y1)
{
    Pane *p = t->pane;
    struct TextFont *tf = rp->Font;
    const char *l = p->tab[i].label;
    BOOL cur = i == p->curtab, hot = i == t->target;
    struct TextExtent te;
    LONG n = strlen(l), fit;
    WORD top = cur ? y0 : y0 + 2, room = x1 - x0 - 2 * PAD - CLOSEW + 6, cx, cy;

    SetAPen(rp, pens[hot ? FILLPEN : BACKGROUNDPEN]);
    RectFill(rp, x0, top, x1 - 1, y1 - (cur ? 0 : 1));
    /* sides and top; the shown tab is open at the bottom */
    SetAPen(rp, pens[SHINEPEN]);
    Move(rp, x0, y1 - 1); Draw(rp, x0, top + 1); Draw(rp, x0 + 1, top); Draw(rp, x1 - 2, top);
    SetAPen(rp, pens[SHADOWPEN]);
    Move(rp, x1 - 1, top + 1); Draw(rp, x1 - 1, y1 - 1);
    if (!cur) {
        SetAPen(rp, pens[SHINEPEN]);
        Move(rp, x0, y1); Draw(rp, x1 - 1, y1);
    }
    SetDrMd(rp, JAM1);
    SetAPen(rp, pens[hot ? FILLTEXTPEN : TEXTPEN]);
    SetSoftStyle(rp, cur ? FSF_BOLD : 0, FSF_BOLD);
    fit = room > 0 ? TextFit(rp, (STRPTR)l, n, &te, NULL, 1, room, tf->tf_YSize + 2) : 0;
    Move(rp, x0 + PAD - 2, top + (y1 - top - tf->tf_YSize) / 2 + tf->tf_Baseline + 1);
    Text(rp, (STRPTR)l, fit);
    SetSoftStyle(rp, 0, FSF_BOLD);
    /* the cross, 7x7 (5 lines when the font is small) */
    cx = x1 - CLOSEW + 2;
    cy = top + (y1 - top) / 2;
    {
        WORD h = tf->tf_YSize < 11 ? 2 : 3;
        Move(rp, cx, cy - h); Draw(rp, cx + 6, cy + h);
        Move(rp, cx + 1, cy - h); Draw(rp, cx + 7, cy + h);
        Move(rp, cx + 6, cy - h); Draw(rp, cx, cy + h);
        Move(rp, cx + 7, cy - h); Draw(rp, cx + 1, cy + h);
    }
}

static void render(struct Gadget *g, struct RastPort *rp, struct DrawInfo *dri, struct TbInst *t)
{
    Pane *p = t->pane;
    WORD x[ZTABS_MAX + 1], i, x0 = g->LeftEdge, y0 = g->TopEdge, y1 = y0 + g->Height - 1;
    UWORD *pens = dri->dri_Pens;
    struct TextFont *old = rp->Font;

    SetFont(rp, zscr->RastPort.Font);
    lay_out(p, rp->Font, g->Width, x);
    SetAPen(rp, pens[BACKGROUNDPEN]);
    RectFill(rp, x0, y0, x0 + g->Width - 1, y1);
    for (i = 0; i < p->ntabs; i++)
        draw_tab(rp, pens, t, i, x0 + x[i], y0, x0 + x[i + 1], y1);
    if (x[p->ntabs] < g->Width) {
        SetAPen(rp, pens[SHINEPEN]);
        Move(rp, x0 + x[p->ntabs], y1);
        Draw(rp, x0 + g->Width - 1, y1);
    }
    if (t->drag && t->mark >= 0) {
        /* where the dragged tab would go */
        WORD mx = x0 + x[t->mark];
        if (mx > x0 + g->Width - 3) mx = x0 + g->Width - 3;
        SetAPen(rp, pens[FILLPEN]);
        RectFill(rp, mx > x0 ? mx - 1 : mx, y0, mx + 1, y1);
        RectFill(rp, mx > x0 + 3 ? mx - 3 : x0, y0, mx + 3, y0 + 1);
    }
    SetFont(rp, old);
}

static void redraw(struct Gadget *g, struct GadgetInfo *gi, struct TbInst *t)
{
    struct RastPort *rp;
    if (gi && (rp = ObtainGIRPort(gi))) {
        render(g, rp, gi->gi_DrInfo, t);
        ReleaseGIRPort(rp);
    }
}

/* the tab at gadget position mx, -1; *cross: on its cross */
static int tab_at(struct Gadget *g, struct TbInst *t, WORD mx, BOOL *cross)
{
    WORD x[ZTABS_MAX + 1], i;
    lay_out(t->pane, zscr->RastPort.Font, g->Width, x);
    for (i = 0; i < t->pane->ntabs; i++)
        if (mx >= x[i] && mx < x[i + 1]) {
            if (cross)
                *cross = mx >= x[i + 1] - CLOSEW;
            return i;
        }
    return -1;
}

/* a dragged tab would go before this one (ntabs: at the end) */
static WORD mark_at(struct Gadget *g, struct TbInst *t, WORD mx)
{
    WORD x[ZTABS_MAX + 1], i;
    lay_out(t->pane, zscr->RastPort.Font, g->Width, x);
    for (i = 0; i < t->pane->ntabs; i++)
        if (mx < (x[i] + x[i + 1]) / 2)
            break;
    /* next to itself is where it is */
    return i == t->press || i == t->press + 1 ? -1 : i;
}

static ULONG tb_dispatch(register Class *cl __asm("a0"), register Object *o __asm("a2"),
                         register Msg msg __asm("a1"))
{
    struct Gadget *g = (struct Gadget *)o;
    struct TbInst *t;

    switch (msg->MethodID) {
    case OM_NEW: {
        Object *n = (Object *)DoSuperMethodA(cl, o, msg);
        if (n) {
            t = INST_DATA(cl, n);
            memset(t, 0, sizeof(*t));
            t->pane = (Pane *)GetTagData(TBA_Pane, 0, ((struct opSet *)msg)->ops_AttrList);
            t->press = t->mark = t->target = -1;
        }
        return (ULONG)n;
    }
    case GM_DOMAIN: {
        struct gpDomain *d = (struct gpDomain *)msg;
        WORD h = zscr->RastPort.Font->tf_YSize + (zscr->Height < ZCOMPACT_H ? 5 : 8);
        d->gpd_Domain.Left = d->gpd_Domain.Top = 0;
        d->gpd_Domain.Width = d->gpd_Which == GDOMAIN_MAXIMUM ? 0x7FFF : 100;
        d->gpd_Domain.Height = h;
        return 1;
    }
    case GM_RENDER: {
        struct gpRender *r = (struct gpRender *)msg;
        struct Window *w = r->gpr_GInfo ? r->gpr_GInfo->gi_Window : NULL;
        t = INST_DATA(cl, o);
        /* not before the layout has placed us (see grid.c) */
        if (r->gpr_RPort && w && g->Width > 0 && g->Height > 0 &&
            g->TopEdge >= w->BorderTop && g->LeftEdge >= w->BorderLeft)
            render(g, r->gpr_RPort, r->gpr_GInfo->gi_DrInfo, t);
        return 0;
    }
    case GM_HITTEST:
        return GMR_GADGETHIT;
    case GM_GOACTIVE: {
        struct gpInput *in = (struct gpInput *)msg;
        struct InputEvent *ie = in->gpi_IEvent;
        t = INST_DATA(cl, o);
        t->ev = TBE_NONE;
        t->drag = FALSE;
        if (!ie || ie->ie_Class != IECLASS_RAWMOUSE || ie->ie_Code != SELECTDOWN ||
            (t->press = tab_at(g, t, in->gpi_Mouse.X, &t->close)) < 0)
            return GMR_NOREUSE;
        t->px = in->gpi_Mouse.X;
        t->mark = -1;
        return GMR_MEACTIVE;
    }
    case GM_HANDLEINPUT: {
        struct gpInput *in = (struct gpInput *)msg;
        struct InputEvent *ie = in->gpi_IEvent;
        WORD mx = in->gpi_Mouse.X, dx;
        t = INST_DATA(cl, o);
        if (!ie || ie->ie_Class == IECLASS_TIMER)
            return GMR_MEACTIVE;
        if (ie->ie_Class == IECLASS_RAWMOUSE && ie->ie_Code == MENUDOWN) {
            t->drag = FALSE;
            redraw(g, in->gpi_GInfo, t);
            return GMR_NOREUSE;
        }
        if (ie->ie_Class == IECLASS_RAWMOUSE && ie->ie_Code == SELECTUP) {
            BOOL cross = FALSE, was = t->drag;
            t->drag = FALSE;
            if (was) {
                if (t->mark >= 0) {
                    t->a = t->press;
                    t->b = t->mark > t->press ? t->mark - 1 : t->mark;
                    t->ev = TBE_MOVE;
                } else
                    redraw(g, in->gpi_GInfo, t);
            } else if (tab_at(g, t, mx, &cross) == t->press && in->gpi_Mouse.Y >= 0 &&
                       in->gpi_Mouse.Y < g->Height) {
                t->a = t->press;
                if (!t->close)
                    t->ev = TBE_SELECT;
                else if (cross)
                    t->ev = TBE_CLOSE;
            }
            *in->gpi_Termination = t->ev;
            return GMR_NOREUSE | GMR_VERIFY;
        }
        dx = mx - t->px;
        if (!t->drag && !t->close && t->pane->ntabs > 1 && (dx > DRAG_START || dx < -DRAG_START))
            t->drag = TRUE;
        if (t->drag) {
            WORD m = mark_at(g, t, mx);
            if (m != t->mark) {
                t->mark = m;
                redraw(g, in->gpi_GInfo, t);
            }
        }
        return GMR_MEACTIVE;
    }
    case GM_GOINACTIVE:
        t = INST_DATA(cl, o);
        if (t->drag) {
            t->drag = FALSE;
            redraw(g, ((struct gpGoInactive *)msg)->gpgi_GInfo, t);
        }
        return 0;
    }
    return DoSuperMethodA(cl, o, msg);
}

/* ------------------------------------------------------------------ */
/* main task side                                                      */

Object *tabbar_create(Pane *p, ULONG id)
{
    if (!tbclass) {
        if (!(tbclass = MakeClass(NULL, (STRPTR)"gadgetclass", NULL, sizeof(struct TbInst), 0)))
            return NULL;
        tbclass->cl_Dispatcher.h_Entry = (ULONG (*)())tb_dispatch;
    }
    tabs_labels(p);
    return NewObject(tbclass, NULL, GA_ID, id, GA_RelVerify, TRUE, TBA_Pane, (ULONG)p, TAG_DONE);
}

void tabbar_cleanup(void)
{
    if (tbclass && FreeClass(tbclass))
        tbclass = NULL;
}

void tabbar_redraw(Pane *p)
{
    struct Gadget *g = (struct Gadget *)p->tabbar;
    if (g && p->ctx->win && g->Width > 0)
        DoGadgetMethod(g, p->ctx->win, NULL, GM_RENDER, NULL, (ULONG)p->ctx->win->RPort, GREDRAW_REDRAW);
}

/* what the last GADGETUP was: TBE_xxx, and the tabs concerned */
int tabbar_event(Pane *p, int *a, int *b)
{
    struct TbInst *t = p->tabbar ? INST_DATA(tbclass, p->tabbar) : NULL;
    int ev;
    if (!t)
        return TBE_NONE;
    ev = t->ev;
    t->ev = TBE_NONE;
    *a = t->a;
    *b = t->b;
    return ev;
}

/* the tab at window position x,y, or -1 */
int tabbar_hit(Pane *p, WORD x, WORD y)
{
    struct Gadget *g = (struct Gadget *)p->tabbar;
    if (!g || x < g->LeftEdge || x >= g->LeftEdge + g->Width ||
        y < g->TopEdge || y >= g->TopEdge + g->Height)
        return -1;
    return tab_at(g, INST_DATA(tbclass, p->tabbar), x - g->LeftEdge, NULL);
}

/* show tab k as the place where dragged files would go, -1: none */
void tabbar_target(Pane *p, int k)
{
    struct TbInst *t = p->tabbar ? INST_DATA(tbclass, p->tabbar) : NULL;
    if (!t || t->target == k)
        return;
    t->target = k;
    tabbar_redraw(p);
}
