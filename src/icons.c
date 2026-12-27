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
#include <proto/icon.h>
#include <workbench/icon.h>
#include <workbench/workbench.h>
#include <clib/alib_protos.h>
#include <string.h>

#include "zorro.h"
#include "utext.h"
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

/* 16x16; on screens with few, tall lines every second line of it (ZICONH) */
void icon_draw(struct RastPort *rp, int icon, WORD x, WORD y)
{
    const struct ZIconRun *r;
    UWORD n;
    LONG last = -1;
    BOOL half = zcompact;

    if (!ipens_ok || icon < 0 || icon >= ZI_COUNT)
        return;
    r = &zicon_runs[zicon_defs[icon].first];
    n = zicon_defs[icon].count;
    for (; n--; r++) {
        LONG pen = ipen[r->c];
        WORD ry = y + (half ? r->y >> 1 : r->y);
        if (half && !(r->y & 1) && icon < ZI_TB_BACK)   /* (the toolbar's are line drawings) */
            continue;
        if (pen != last) {
            SetAPen(rp, pen);
            last = pen;
        }
        if (r->x0 == r->x1)
            WritePixel(rp, x + r->x0, ry);
        else
            RectFill(rp, x + r->x0, ry, x + r->x1, ry);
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
    for (; n--; r++) {
        WORD ry = y + (zcompact ? r->y >> 1 : r->y);
        /* (one colour: two lines become one, none is lost) */
        RectFill(rp, x + r->x0, ry, x + r->x1, ry);
    }
}

/* ------------------------------------------------------------------ */
/* listbrowser render hook: column 0 of every row                      */

/* the theme name of one of Zorro's own small icons */
const char *zi_theme_key(int zi)
{
    switch (zi) {
    case ZI_FOLDER: case ZI_FOLDER_LINK: case ZI_BOOKMARK: return "folder";
    case ZI_TEXT:     return "text-x-generic";
    case ZI_IMAGE:    case ZI_INFO: return "image-x-generic";
    case ZI_AUDIO:    return "audio-x-generic";
    case ZI_VIDEO:    return "video-x-generic";
    case ZI_ARCHIVE:  return "package-x-generic";
    case ZI_DISK:     return "application-x-cd-image";
    case ZI_EXEC:     return "application-x-executable";
    case ZI_SCRIPT:   return "text-x-script";
    case ZI_LIBRARY:  return "application-x-sharedlib";
    case ZI_FONT:     return "font-x-generic";
    case ZI_DOCUMENT: return "x-office-document";
    case ZI_DRIVE:    return "drive-harddisk";
    case ZI_RAM:      return "media-memory";
    case ZI_FLOPPY:   return "media-floppy";
    case ZI_NETWORK:  return "folder-remote";
    case ZI_HOME:     return "user-home";
    case ZI_FILE:     return "unknown";
    default:          return NULL;
    }
}

/* draw the icon theme's 16 px image in a 16x16 box; FALSE if it has none */
BOOL theme_draw16(struct RastPort *rp, const char *key, WORD x, WORD y)
{
    struct DiskObject *dob;
    struct Rectangle r;
    WORD w, h;
    if (!ztheme[0] || zcompact || !key || !(dob = theme_icon16(key)))
        return FALSE;
    if (!GetIconRectangle(rp, dob, NULL, &r, ICONDRAWA_Borderless, TRUE, TAG_DONE))
        return FALSE;
    w = r.MaxX - r.MinX + 1;
    h = r.MaxY - r.MinY + 1;
    DrawIconState(rp, dob, NULL, x + (16 - w) / 2 - r.MinX, y + (16 - h) / 2 - r.MinY, IDS_NORMAL,
                  ICONDRAWA_Frameless, TRUE,
                  ICONDRAWA_Borderless, TRUE,
                  ICONDRAWA_EraseBackground, FALSE,
                  ICONDRAWA_DrawInfo, (ULONG)zdri,
                  TAG_DONE);
    return TRUE;
}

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
    y = b->MinY + ((b->MaxY - b->MinY + 1) - ZICONH) / 2;
    SetDrMd(msg->lbdm_RastPort, JAM1);
    if (ztheme[0] && e) {
        const char *key = e->kind == KIND_VOLUME && e->target ? theme_volume_known(e->target)
                                                              : theme_kind_key(e->kind);
        if (theme_draw16(msg->lbdm_RastPort, key, x, y))
            return LBCB_OK;
    }
    icon_draw(msg->lbdm_RastPort, e ? kind_icon(e->kind) : ZI_FILE, x, y);
    return LBCB_OK;
}

/* the name's column, when the system's font cannot write the name */
static ULONG name_render(struct Hook *h, struct Node *node, struct LBDrawMsg *msg)
{
    struct RastPort *rp = msg->lbdm_RastPort;
    struct Rectangle *b = &msg->lbdm_Bounds;
    ZEntry *e = NULL;
    LONG fit;
    BOOL sel = msg->lbdm_State == LBR_SELECTED;

    if (msg->lbdm_MethodID != LB_DRAW)
        return LBCB_UNKNOWN;
    GetListBrowserNodeAttrs(node, LBNA_UserData, (ULONG)&e, TAG_DONE);
    if (!e || !e->name)
        return LBCB_OK;
    SetAPen(rp, zdri ? zdri->dri_Pens[sel ? FILLTEXTPEN : TEXTPEN] : 1);
    SetDrMd(rp, JAM1);
    fit = ut_fit(rp, e->name, strlen(e->name), b->MaxX - b->MinX + 1);
    Move(rp, b->MinX, b->MinY + (b->MaxY - b->MinY + 1 - rp->TxHeight) / 2 + rp->TxBaseline);
    ut_text(rp, e->name, fit);
    return LBCB_OK;
}

struct Hook *name_hook(void)
{
    static struct Hook nh;
    nh.h_Entry = lb_hook.h_Entry;
    nh.h_SubEntry = (ULONG (*)())name_render;
    return &nh;
}

struct Hook *icon_hook(void)
{
    return &lb_hook;
}

/* ------------------------------------------------------------------ */
/* image class "zicon" for buttons                                     */

struct ZIconData { LONG icon; const char *text; LONG n; WORD pen; BOOL bold; };     /* text: a name instead */

static ULONG zicon_dispatch(Class *cl, Object *o, Msg msg)
{
    switch (msg->MethodID) {
    case OM_NEW: {
        Object *n = (Object *)DoSuperMethodA(cl, o, msg);
        if (n) {
            struct ZIconData *d = INST_DATA(cl, n);
            struct Image *im = (struct Image *)n;
            d->text = NULL;
            d->icon = GetTagData(ZIA_Icon, ZI_FILE, ((struct opSet *)msg)->ops_AttrList);
            im->Width = 16;
            im->Height = ZICONH;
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
            y += (m->imp_Dimensions.Height - ZICONH) / 2;
        }
        SetDrMd(m->imp_RPort, JAM1);
        if (d->text) {
            struct RastPort *rp = m->imp_RPort;
            LONG n = strlen(d->text);
            if (n > d->n) n = d->n;     /* what fits (name_image_set) */
            SetAPen(rp, d->pen);
            if (zdri) SetFont(rp, zdri->dri_Font);
            x = im->LeftEdge + m->imp_Offset.X;
            y = im->TopEdge + m->imp_Offset.Y + rp->TxBaseline;
            Move(rp, x, y);
            ut_text(rp, d->text, n);
            if (d->bold) {
                Move(rp, x + 1, y);
                ut_text(rp, d->text, n);
            }
            return 0;
        }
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

/* text for a button that the system's font cannot write (text stays the
 * caller's), and its look: no wider than width */
Object *name_image(void)
{
    return zicon_class ? NewObject(zicon_class, NULL, TAG_DONE) : NULL;
}

void name_image_set(Object *o, const char *text, WORD width, WORD pen, BOOL bold)
{
    struct ZIconData *d = INST_DATA(zicon_class, o);
    struct RastPort rp;
    struct TextFont *tf = zdri->dri_Font;
    InitRastPort(&rp);
    SetFont(&rp, tf);
    d->n = ut_fit(&rp, text, strlen(text), width);
    ut_prepare(tf, text, strlen(text));
    d->text = text;
    d->pen = pen;
    d->bold = bold;
    ((struct Image *)o)->Width = width;     /* on the left of it, as other headers */
    ((struct Image *)o)->Height = tf->tf_YSize;
}

Object *icon_image(int icon)
{
    if (!zicon_class)
        return NULL;
    return NewObject(zicon_class, NULL, ZIA_Icon, icon,
                     IA_Width, 16, IA_Height, ZICONH, TAG_DONE);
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
