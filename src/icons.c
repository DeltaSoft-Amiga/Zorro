/*
 * Zorro - built-in 16x16 icons.
 *
 * Icons are stored as horizontal colour runs (see tools/mkicons.py) and
 * drawn with pens obtained once per screen, so they look right on RTG and
 * on native chipset screens alike. Used by:
 *   - the listbrowser icon column (render hook)
 *   - toolbar buttons and the sidebar (BOOPSI image class "zicon")
 */
#include <exec/memory.h>
#include <graphics/gfx.h>
#include <graphics/view.h>
#include <intuition/imageclass.h>
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <gadgets/listbrowser.h>
#include <utility/hooks.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/utility.h>
#include <proto/listbrowser.h>
#include <clib/alib_protos.h>

#include "zorro.h"
#include "icons16.h"

static LONG ipen[ZI_PALETTE];
static BOOL igot[ZI_PALETTE];
static struct ColorMap *icm;
static BOOL ipens_ok;
static struct Hook lb_hook;
static Class *zicon_class;

#define ZIA_Icon (TAG_USER + 0x5A0001)

/* ------------------------------------------------------------------ */

int kind_icon(int kind)
{
    switch (kind) {
    case KIND_DIR:       return ZI_FOLDER;
    case KIND_LINKDIR:   return ZI_FOLDER_LINK;
    case KIND_TEXT:      return ZI_TEXT;
    case KIND_IMAGE:     return ZI_IMAGE;
    case KIND_AUDIO:     return ZI_AUDIO;
    case KIND_VIDEO:     return ZI_VIDEO;
    case KIND_ARCHIVE:   return ZI_ARCHIVE;
    case KIND_DISKIMAGE: return ZI_DISK;
    case KIND_EXEC:      return ZI_EXEC;
    case KIND_SCRIPT:    return ZI_SCRIPT;
    case KIND_LIBRARY:   return ZI_LIBRARY;
    case KIND_FONT:      return ZI_FONT;
    case KIND_DOCUMENT:  return ZI_DOCUMENT;
    case KIND_INFO:      return ZI_INFO;
    case KIND_VOLUME:    return ZI_DRIVE;
    default:             return ZI_FILE;
    }
}

void icon_draw(struct RastPort *rp, int icon, WORD x, WORD y)
{
    const struct ZIconRun *r;
    UWORD n;
    LONG last = -1;

    if (!ipens_ok || icon < 0 || icon >= ZI_COUNT)
        return;
    r = &zicon_runs[zicon_defs[icon].first];
    n = zicon_defs[icon].count;
    while (n--) {
        LONG pen = ipen[r->c];
        if (pen != last) {
            SetAPen(rp, pen);
            last = pen;
        }
        if (r->x0 == r->x1)
            WritePixel(rp, x + r->x0, y + r->y);
        else
            RectFill(rp, x + r->x0, y + r->y, x + r->x1, y + r->y);
        r++;
    }
}

/* integer scaled (big icon in the preview panel) */
void icon_draw_scaled(struct RastPort *rp, int icon, WORD x, WORD y, int s)
{
    const struct ZIconRun *r;
    UWORD n;
    if (!ipens_ok || icon < 0 || icon >= ZI_COUNT)
        return;
    r = &zicon_runs[zicon_defs[icon].first];
    n = zicon_defs[icon].count;
    while (n--) {
        SetAPen(rp, ipen[r->c]);
        RectFill(rp, x + r->x0 * s, y + r->y * s, x + (r->x1 + 1) * s - 1, y + (r->y + 1) * s - 1);
        r++;
    }
}

static void icon_draw_mono(struct RastPort *rp, int icon, WORD x, WORD y, LONG pen)
{
    const struct ZIconRun *r = &zicon_runs[zicon_defs[icon].first];
    UWORD n = zicon_defs[icon].count;
    SetAPen(rp, pen);
    while (n--) {
        RectFill(rp, x + r->x0, y + r->y, x + r->x1, y + r->y);
        r++;
    }
}

/* ------------------------------------------------------------------ */
/* listbrowser render hook: column 0 of every row                      */

static ULONG lb_render(struct Hook *h, struct Node *node, struct LBDrawMsg *msg)
{
    ZEntry *e = NULL;
    struct Rectangle *b;
    WORD x, y;

    if (msg->lbdm_MethodID != LB_DRAW)
        return LBCB_UNKNOWN;
    b = &msg->lbdm_Bounds;
    GetListBrowserNodeAttrs(node, LBNA_UserData, (ULONG)&e, TAG_DONE);
    x = b->MinX + ((b->MaxX - b->MinX + 1) - 16) / 2;
    y = b->MinY + ((b->MaxY - b->MinY + 1) - 16) / 2;
    SetDrMd(msg->lbdm_RastPort, JAM1);
    icon_draw(msg->lbdm_RastPort, e ? kind_icon(e->kind) : ZI_FILE, x, y);
    return LBCB_OK;
}

struct Hook *icon_hook(void)
{
    return &lb_hook;
}

/* ------------------------------------------------------------------ */
/* image class "zicon" for buttons                                     */

struct ZIconData { LONG icon; };

static ULONG zicon_dispatch(Class *cl, Object *o, Msg msg)
{
    switch (msg->MethodID) {
    case OM_NEW: {
        Object *n = (Object *)DoSuperMethodA(cl, o, msg);
        if (n) {
            struct ZIconData *d = INST_DATA(cl, n);
            struct Image *im = (struct Image *)n;
            d->icon = GetTagData(ZIA_Icon, ZI_FILE, ((struct opSet *)msg)->ops_AttrList);
            im->Width = 16;
            im->Height = 16;
        }
        return (ULONG)n;
    }
    case IM_DRAW:
    case IM_DRAWFRAME: {
        struct impDraw *m = (struct impDraw *)msg;
        struct ZIconData *d = INST_DATA(cl, o);
        struct Image *im = (struct Image *)o;
        WORD x = im->LeftEdge + m->imp_Offset.X;
        WORD y = im->TopEdge + m->imp_Offset.Y;
        if (msg->MethodID == IM_DRAWFRAME) {
            x += (m->imp_Dimensions.Width - 16) / 2;
            y += (m->imp_Dimensions.Height - 16) / 2;
        }
        SetDrMd(m->imp_RPort, JAM1);
        if (m->imp_State == IDS_DISABLED || m->imp_State == IDS_SELECTEDDISABLED ||
            m->imp_State == IDS_INACTIVEDISABLED)
            icon_draw_mono(m->imp_RPort, d->icon, x, y, ipen[15]);
        else
            icon_draw(m->imp_RPort, d->icon, x, y);
        return 0;
    }
    }
    return DoSuperMethodA(cl, o, msg);
}

Object *icon_image(int icon)
{
    if (!zicon_class)
        return NULL;
    return NewObject(zicon_class, NULL, ZIA_Icon, icon,
                     IA_Width, 16, IA_Height, 16, TAG_DONE);
}

/* ------------------------------------------------------------------ */

BOOL icons_init(struct Screen *s)
{
    int i;

    icm = s->ViewPort.ColorMap;
    for (i = 0; i < ZI_PALETTE; i++) {
        ULONG c = zicon_palette[i];
        ipen[i] = ObtainBestPen(icm,
                                ((c >> 16) & 0xFF) * 0x01010101UL,
                                ((c >> 8) & 0xFF) * 0x01010101UL,
                                (c & 0xFF) * 0x01010101UL,
                                OBP_Precision, PRECISION_IMAGE,
                                TAG_DONE);
        igot[i] = ipen[i] >= 0;
        if (!igot[i])
            ipen[i] = 1;
    }
    ipens_ok = TRUE;

    lb_hook.h_Entry = (APTR)HookEntry;
    lb_hook.h_SubEntry = (APTR)lb_render;

    if ((zicon_class = MakeClass(NULL, IMAGECLASS, NULL, sizeof(struct ZIconData), 0))) {
        zicon_class->cl_Dispatcher.h_Entry = (APTR)HookEntry;
        zicon_class->cl_Dispatcher.h_SubEntry = (APTR)zicon_dispatch;
    }
    return TRUE;
}

void icons_free(void)
{
    int i;
    if (zicon_class) {
        FreeClass(zicon_class);
        zicon_class = NULL;
    }
    if (ipens_ok) {
        for (i = 0; i < ZI_PALETTE; i++)
            if (igot[i])
                ReleasePen(icm, ipen[i]);
        ipens_ok = FALSE;
    }
}
