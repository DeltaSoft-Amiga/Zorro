/*
 * Zorro - a row of picture buttons, one gadget of our own.
 *
 * Ten button.gadgets with an image each took a third of a second to make,
 * to lay out and to draw on a 68020 each time a window opened. This one
 * takes next to nothing.
 *
 * The class runs on the input.device task: it only shows the button as
 * pressed and notes which one was let go; the main task asks with
 * toolbar_event() when the GADGETUP arrives.
 */
#include <intuition/intuition.h>
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/gadgetclass.h>
#include <intuition/cghooks.h>
#include <graphics/gfxmacros.h>
#include <devices/inputevent.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/utility.h>
#include <clib/alib_protos.h>
#include <string.h>

#include "zorro.h"

#define TBL_Buttons (TAG_USER + 0x5A0301)
#define BUTW 18           /* the picture and its frame, as button.gadget had it */

static Class *tlclass;

struct TlInst {
    const ZTool *but;           /* ends with id 0 */
    WORD  n;
    WORD  press;                /* the button the mouse went down on, -1 */
    BOOL  in;                   /* ... and it is still on it */
    ULONG off;                  /* bits of those that cannot be used now */
    ULONG ev;                   /* what was let go, for the main task */
};

static void draw_one(struct Gadget *g, struct RastPort *rp, UWORD *pens, struct TlInst *t, int i)
{
    static const UWORD ghost[2] = { 0x4444, 0x1111 };
    BOOL down = i == t->press && t->in;
    WORD x0 = g->LeftEdge + i * BUTW, y0 = g->TopEdge, x1 = x0 + BUTW - 1, y1 = y0 + g->Height - 1;
    WORD ix = x0 + (BUTW - 16) / 2, iy = y0 + (g->Height - ZICONH) / 2;

    SetDrMd(rp, JAM1);
    SetAPen(rp, pens[BACKGROUNDPEN]);
    RectFill(rp, x0 + 1, y0 + 1, x1 - 1, y1 - 1);
    SetAPen(rp, pens[down ? SHADOWPEN : SHINEPEN]);
    Move(rp, x0, y1);
    Draw(rp, x0, y0);
    Draw(rp, x1 - 1, y0);
    SetAPen(rp, pens[down ? SHINEPEN : SHADOWPEN]);
    Move(rp, x1, y0);
    Draw(rp, x1, y1);
    Draw(rp, x0 + 1, y1);
    if (t->off & (1UL << i)) {
        icon_draw_off(rp, t->but[i].icon, ix, iy);
        SetAPen(rp, pens[SHADOWPEN]);
        SetAfPt(rp, ghost, 1);
        RectFill(rp, x0 + 1, y0 + 1, x1 - 1, y1 - 1);
        SetAfPt(rp, NULL, 0);
    } else
        icon_draw(rp, t->but[i].icon, ix, iy);
}

static void draw_in(struct Gadget *g, struct GadgetInfo *gi, struct TlInst *t, int i)
{
    struct RastPort *rp;
    if (gi && (rp = ObtainGIRPort(gi))) {
        draw_one(g, rp, gi->gi_DrInfo->dri_Pens, t, i);
        ReleaseGIRPort(rp);
    }
}

static int but_at(struct Gadget *g, struct TlInst *t, WORD x, WORD y)
{
    return x < 0 || y < 0 || y >= g->Height || x >= t->n * BUTW ? -1 : x / BUTW;
}

static ULONG tl_dispatch(register Class *cl __asm("a0"), register Object *o __asm("a2"),
                         register Msg msg __asm("a1"))
{
    struct Gadget *g = (struct Gadget *)o;
    struct TlInst *t;
    int i;

    switch (msg->MethodID) {
    case OM_NEW: {
        Object *n = (Object *)DoSuperMethodA(cl, o, msg);
        if (n) {
            t = INST_DATA(cl, n);
            memset(t, 0, sizeof(*t));
            t->but = (const ZTool *)GetTagData(TBL_Buttons, 0, ((struct opSet *)msg)->ops_AttrList);
            while (t->but[t->n].id)
                t->n++;
            t->press = -1;
        }
        return (ULONG)n;
    }
    case GM_DOMAIN: {
        struct gpDomain *d = (struct gpDomain *)msg;
        t = INST_DATA(cl, o);
        d->gpd_Domain.Left = d->gpd_Domain.Top = 0;
        d->gpd_Domain.Width = t->n * BUTW;
        d->gpd_Domain.Height = d->gpd_Which == GDOMAIN_MAXIMUM ? 0x7FFF : ZICONH + 2;
        return 1;
    }
    case GM_RENDER: {
        struct gpRender *r = (struct gpRender *)msg;
        struct Window *w = r->gpr_GInfo ? r->gpr_GInfo->gi_Window : NULL;
        t = INST_DATA(cl, o);
        /* not before the layout has placed us (see grid.c) */
        if (r->gpr_RPort && w && g->Width > 0 && g->Height > 0 &&
            g->TopEdge >= w->BorderTop && g->LeftEdge >= w->BorderLeft)
            for (i = 0; i < t->n; i++)
                draw_one(g, r->gpr_RPort, r->gpr_GInfo->gi_DrInfo->dri_Pens, t, i);
        return 0;
    }
    case GM_HITTEST:
        return GMR_GADGETHIT;
    case GM_HELPTEST: {
        struct gpHitTest *h = (struct gpHitTest *)msg;
        t = INST_DATA(cl, o);
        i = but_at(g, t, h->gpht_Mouse.X, h->gpht_Mouse.Y);
        return i < 0 ? GMR_NOHELPHIT : GMR_HELPCODE | t->but[i].id;
    }
    case GM_GOACTIVE: {
        struct gpInput *in = (struct gpInput *)msg;
        struct InputEvent *ie = in->gpi_IEvent;
        t = INST_DATA(cl, o);
        if (!ie || ie->ie_Class != IECLASS_RAWMOUSE || ie->ie_Code != SELECTDOWN ||
            (i = but_at(g, t, in->gpi_Mouse.X, in->gpi_Mouse.Y)) < 0 || (t->off & (1UL << i)))
            return GMR_NOREUSE;
        t->press = i;
        t->in = TRUE;
        draw_in(g, in->gpi_GInfo, t, i);
        return GMR_MEACTIVE;
    }
    case GM_HANDLEINPUT: {
        struct gpInput *in = (struct gpInput *)msg;
        struct InputEvent *ie = in->gpi_IEvent;
        BOOL now;
        t = INST_DATA(cl, o);
        if (!ie || ie->ie_Class == IECLASS_TIMER)
            return GMR_MEACTIVE;
        if (ie->ie_Class == IECLASS_RAWMOUSE && ie->ie_Code == MENUDOWN)
            return GMR_NOREUSE;         /* GM_GOINACTIVE draws it as it was */
        now = but_at(g, t, in->gpi_Mouse.X, in->gpi_Mouse.Y) == t->press;
        if (ie->ie_Class == IECLASS_RAWMOUSE && ie->ie_Code == SELECTUP) {
            if (!now)
                return GMR_NOREUSE;
            t->ev = t->but[t->press].id;
            *in->gpi_Termination = t->ev;
            return GMR_NOREUSE | GMR_VERIFY;
        }
        if (now != t->in) {
            t->in = now;
            draw_in(g, in->gpi_GInfo, t, t->press);
        }
        return GMR_MEACTIVE;
    }
    case GM_GOINACTIVE:
        t = INST_DATA(cl, o);
        if ((i = t->press) >= 0) {
            t->press = -1;
            if (t->in)
                draw_in(g, ((struct gpGoInactive *)msg)->gpgi_GInfo, t, i);
        }
        return 0;
    }
    return DoSuperMethodA(cl, o, msg);
}

/* ------------------------------------------------------------------ */
/* main task side                                                      */

Object *toolbar_create(const ZTool *but, ULONG gid)
{
    if (!tlclass) {
        if (!(tlclass = MakeClass(NULL, (STRPTR)"gadgetclass", NULL, sizeof(struct TlInst), 0)))
            return NULL;
        tlclass->cl_Dispatcher.h_Entry = (ULONG (*)())tl_dispatch;
    }
    return NewObject(tlclass, NULL, GA_ID, gid, GA_RelVerify, TRUE, TBL_Buttons, (ULONG)but, TAG_DONE);
}

void toolbar_cleanup(void)
{
    if (tlclass && FreeClass(tlclass))
        tlclass = NULL;
}

/* the button (its id) of the last GADGETUP, 0: none */
ULONG toolbar_event(Object *o)
{
    struct TlInst *t = o ? INST_DATA(tlclass, o) : NULL;
    ULONG ev = t ? t->ev : 0;
    if (t)
        t->ev = 0;
    return ev;
}

/* buttons that can (not) be used now: drawn only when that changes */
void toolbar_disable(Object *o, struct Window *w, ULONG id, BOOL off)
{
    struct TlInst *t = o ? INST_DATA(tlclass, o) : NULL;
    struct Gadget *g = (struct Gadget *)o;
    int i;
    if (!t)
        return;
    for (i = 0; i < t->n; i++)
        if (t->but[i].id == id && !(t->off & (1UL << i)) != !off) {
            t->off ^= 1UL << i;
            if (w && g->Width > 0)
                DoGadgetMethod(g, w, NULL, GM_RENDER, NULL, (ULONG)w->RPort, GREDRAW_REDRAW);
        }
}
