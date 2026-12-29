/*
 * ZorroShot - pictures of the screen: all of it, one window, or a part drawn with the mouse, as PNG or IFF
 *
 * ZorroShot [KEEP|QUIT]. While it runs, right Amiga+Shift+P takes a picture of the front screen, of any program. The
 * close gadget hides it when it starts with Zorro, else ends it. Settings: ENV:Zorro/Shot.
 */
#define ZT_NAME "ZorroShot"
#define ZT_PORT "ZORROSHOT"
#include "zt.h"
#include <devices/inputevent.h>
#include <graphics/displayinfo.h>
#include <graphics/layers.h>
#include <graphics/gfxbase.h>
#include <intuition/intuitionbase.h>
#include <libraries/commodities.h>
#include <utility/date.h>
#include <cybergraphx/cybergraphics.h>
#include <proto/commodities.h>
#include <proto/layers.h>
struct Library *CyberGfxBase;
#include <proto/cybergraphics.h>
#include "png.h"

struct IClass *sf_class(void);
struct IClass *nf_class(void);
void sf_cleanup(void);
void gui_pasted(void) {}
#include "../strfield.h"

static const char ver[] __attribute__((used)) = "$VER: ZorroShot 1.0 (29.12.2026)";

enum { G_WHAT = 1, G_WAIT, G_FORMAT, G_DIR, G_PICK, G_START, G_TAKE, G_SHOW, G_STATUS, G_LAST };
enum { SCREEN, WINDOW, AREA };
static struct Gadget *gad[G_LAST];
static int what, format;                /* format: 0 PNG, 1 IFF */
static LONG seconds;
static char dir[256] = "RAM:";
static char msg[340];

static struct Task *me;
static BYTE keysig = -1;
static volatile BOOL on = TRUE;

static void set(int g, ULONG tag, ULONG val)
{
    if (win)
        SetGadgetAttrs(gad[g], w, NULL, tag, val, TAG_DONE);
}

static ULONG get(int g, ULONG tag)
{
    ULONG v = 0;
    GetAttr(tag, (Object *)gad[g], &v);
    return v;
}

static void status(const char *s)
{
    set(G_STATUS, GA_Text, (ULONG)s);
}

/* ------------------------------------------------------------------ */
/* the picture                                                         */

static BOOL is_there(struct Screen *s)
{
    struct Screen *t;
    ULONG lock = LockIBase(0);
    for (t = IntuitionBase->FirstScreen; t && t != s; t = t->NextScreen) ;
    UnlockIBase(lock);
    return t != NULL;
}

/* HAM: a pixel changes one colour of the one before it */
static BOOL from_ham(Pic *c, int depth)
{
    ULONG stride = c->w * 3 + 1, x, y;
    int up = depth > 6 ? 2 : 4, base = depth > 6 ? 6 : 4;
    UBYTE *n = AllocVec(stride * c->h, MEMF_ANY);
    if (!n)
        return FALSE;
    for (y = 0; y < c->h; y++) {
        const UBYTE *s = c->p + y * c->stride + 1;
        UBYTE *d = n + y * stride, r = c->pal[0][0], g = c->pal[0][1], b = c->pal[0][2];
        *d++ = 0;
        for (x = 0; x < c->w; x++) {
            UBYTE v = *s++, k = v >> base, l = v & ((1 << base) - 1), f = l << up;
            f |= f >> base;
            if (k == 0) { r = c->pal[l][0]; g = c->pal[l][1]; b = c->pal[l][2]; }
            else if (k == 1) b = f;
            else if (k == 2) r = f;
            else g = f;
            *d++ = r; *d++ = g; *d++ = b;
        }
    }
    FreeVec(c->p);
    c->p = n;
    c->stride = stride;
    c->colours = 0;
    return TRUE;
}

/* all of the screen; NULL: done, else why not */
static const char *grab(struct Screen *s, Pic *c)
{
    struct RastPort rp;
    struct DisplayInfo di;
    ULONG id = GetVPModeID(&s->ViewPort), depth = GetBitMapAttr(s->RastPort.BitMap, BMA_DEPTH), y;
    memset(c, 0, sizeof(*c));
    c->w = s->Width;
    c->h = s->Height;
    if (GetDisplayInfoData(NULL, (UBYTE *)&di, sizeof(di), DTAG_DISP, id)) {
        c->ax = di.Resolution.x;
        c->ay = di.Resolution.y;
    }
    InitRastPort(&rp);
    rp.BitMap = s->RastPort.BitMap;
    if (depth > 8) {
        if (!CyberGfxBase && !(CyberGfxBase = OpenLibrary((STRPTR)"cybergraphics.library", 40)))
            return "This screen needs cybergraphics.library.";
        c->stride = c->w * 3 + 1;
        if (!(c->p = AllocVec(c->stride * c->h, MEMF_ANY | MEMF_CLEAR)))
            return "Not enough memory for a picture of this screen.";
        for (y = 0; y < c->h; y += 32) {
            if (!is_there(s))
                return "The screen was closed.";
            ReadPixelArray(c->p + y * c->stride + 1, 0, 0, c->stride, &rp, 0, y, c->w, c->h - y > 32 ? 32 : c->h - y, RECTFMT_RGB);
        }
    } else {
        struct RastPort tmp;
        ULONG wide = (c->w + 15) & ~15UL, i, n = 1UL << depth;
        UBYTE *line = AllocVec(wide, MEMF_ANY);
        static ULONG rgb[256 * 3];
        const char *why = NULL;
        c->stride = c->w + 1;
        c->depth = depth;
        c->colours = n;
        c->p = AllocVec(c->stride * c->h, MEMF_ANY | MEMF_CLEAR);
        InitRastPort(&tmp);
        tmp.BitMap = AllocBitMap(wide, 1, depth, 0, NULL);
        if (!line || !c->p || !tmp.BitMap)
            why = "Not enough memory for a picture of this screen.";
        for (y = 0; !why && y < c->h; y++) {
            if (!(y & 31) && !is_there(s))
                why = "The screen was closed.";
            else {
                ReadPixelLine8(&rp, 0, y, c->w, line, &tmp);
                memcpy(c->p + y * c->stride + 1, line, c->w);
            }
        }
        if (!why) {
            ULONG have = s->ViewPort.ColorMap->Count;
            BOOL half = (id & EXTRAHALFBRITE_KEY) && depth == 6 && !(id & HAM_KEY);
            if (have > n) have = n;
            if (have > 256) have = 256;
            GetRGB32(s->ViewPort.ColorMap, 0, have, rgb);
            for (i = 0; i < have * 3; i++)
                c->pal[i / 3][i % 3] = rgb[i] >> 24;
            if (half)
                for (i = 0; i < 32 * 3; i++)
                    c->pal[32 + i / 3][i % 3] = c->pal[i / 3][i % 3] >> 1;
            if ((id & HAM_KEY) && (depth == 6 || depth == 8) && !from_ham(c, depth))
                why = "Not enough memory for a picture of this screen.";
        }
        if (line) FreeVec(line);
        if (tmp.BitMap) {
            WaitBlit();
            FreeBitMap(tmp.BitMap);
        }
        return why;
    }
    return NULL;
}

static void crop(Pic *c, struct Rectangle *r)
{
    ULONG bpp = c->colours ? 1 : 3, wd, ht, stride, y;
    if (r->MinX < 0) r->MinX = 0;
    if (r->MinY < 0) r->MinY = 0;
    if (r->MaxX >= (LONG)c->w) r->MaxX = c->w - 1;
    if (r->MaxY >= (LONG)c->h) r->MaxY = c->h - 1;
    wd = r->MaxX - r->MinX + 1;
    ht = r->MaxY - r->MinY + 1;
    stride = wd * bpp + 1;
    for (y = 0; y < ht; y++) {          /* forwards: never over what is still to be read */
        UBYTE *d = c->p + y * stride, *s = c->p + (y + r->MinY) * c->stride + 1 + r->MinX * bpp;
        memmove(d + 1, s, wd * bpp);
        d[0] = 0;
    }
    c->w = wd;
    c->h = ht;
    c->stride = stride;
}

static void frame(struct RastPort *rp, struct Rectangle *r)
{
    WORD x = r->MinX, y = r->MinY, x2 = r->MaxX, y2 = r->MaxY;
    SetDrMd(rp, COMPLEMENT);
    RectFill(rp, x, y, x2, y);
    if (y2 > y) RectFill(rp, x, y2, x2, y2);
    if (y2 > y + 1) {
        RectFill(rp, x, y + 1, x, y2 - 1);
        if (x2 > x) RectFill(rp, x2, y + 1, x2, y2 - 1);
    }
}

#define MAXW 64
/* A window over all of the screen, that shows what was there (it is never painted), and in it a rectangle */
static BOOL choose(struct Screen *s, int kind, struct Rectangle *out)
{
    static struct Rectangle wr[MAXW];
    struct Layer *l;
    struct Window *o;
    struct Rectangle r = { 0, 0, 0, 0 };
    int n = 0, i, cur = -1;
    BOOL done = FALSE, ok = FALSE, down = FALSE, drawn = FALSE;
    WORD x0 = 0, y0 = 0;
    LockLayerInfo(&s->LayerInfo);
    for (l = s->LayerInfo.top_layer; l && n < MAXW; l = l->back) {
        struct Window *v = l->Window;
        if (v && !(v->Flags & WFLG_BACKDROP) && l == v->WLayer) {
            wr[n].MinX = v->LeftEdge; wr[n].MinY = v->TopEdge;
            wr[n].MaxX = v->LeftEdge + v->Width - 1; wr[n].MaxY = v->TopEdge + v->Height - 1;
            n++;
        }
    }
    UnlockLayerInfo(&s->LayerInfo);
    if (kind == WINDOW && !n)
        return FALSE;
    if (!(o = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)s, WA_Left, 0, WA_Top, 0, WA_Width, s->Width, WA_Height, s->Height,
                             WA_Borderless, TRUE, WA_BackFill, (ULONG)LAYERS_NOBACKFILL, WA_SimpleRefresh, TRUE, WA_NoCareRefresh, TRUE,
                             WA_RMBTrap, TRUE, WA_Activate, TRUE, WA_ReportMouse, TRUE,
                             WA_IDCMP, IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE | IDCMP_RAWKEY | IDCMP_INACTIVEWINDOW, TAG_DONE)))
        return FALSE;
    while (!done) {
        struct IntuiMessage *im;
        WORD x = 0, y = 0;
        BOOL moved = FALSE;
        WaitPort(o->UserPort);
        while (!done && (im = (struct IntuiMessage *)GetMsg(o->UserPort))) {
            ULONG cl = im->Class;
            UWORD code = im->Code;
            x = im->MouseX;
            y = im->MouseY;
            ReplyMsg((struct Message *)im);
            moved = TRUE;
            if (cl == IDCMP_INACTIVEWINDOW || (cl == IDCMP_RAWKEY && code == 0x45) || (cl == IDCMP_MOUSEBUTTONS && code == MENUDOWN))
                done = TRUE;
            else if (cl == IDCMP_MOUSEBUTTONS && code == SELECTDOWN) {
                x0 = x;
                y0 = y;
                down = TRUE;
            } else if (cl == IDCMP_MOUSEBUTTONS && code == SELECTUP && down)
                done = ok = TRUE;
        }
        if (!moved)
            continue;
        x = x < 0 ? 0 : x >= s->Width ? s->Width - 1 : x;
        y = y < 0 ? 0 : y >= s->Height ? s->Height - 1 : y;
        if (kind == WINDOW) {
            for (i = 0; i < n && !(x >= wr[i].MinX && x <= wr[i].MaxX && y >= wr[i].MinY && y <= wr[i].MaxY); i++) ;
            if (i == n) {
                i = -1;
                ok = FALSE;             /* a click on nothing */
            }
            if (i != cur || done) {
                if (drawn) frame(o->RPort, &r);
                drawn = FALSE;
                if (i >= 0) {
                    r = wr[i];
                    if (r.MinX < 0) r.MinX = 0;
                    if (r.MinY < 0) r.MinY = 0;
                    if (r.MaxX >= s->Width) r.MaxX = s->Width - 1;
                    if (r.MaxY >= s->Height) r.MaxY = s->Height - 1;
                    if (!done) {
                        frame(o->RPort, &r);
                        drawn = TRUE;
                    }
                }
                cur = i;
            }
        } else if (down) {
            if (drawn) frame(o->RPort, &r);
            r.MinX = x < x0 ? x : x0; r.MaxX = x < x0 ? x0 : x;
            r.MinY = y < y0 ? y : y0; r.MaxY = y < y0 ? y0 : y;
            if ((drawn = !done))
                frame(o->RPort, &r);
            if (done && ok && r.MaxX - r.MinX < 2 && r.MaxY - r.MinY < 2) {
                done = ok = down = FALSE;       /* only a click: once more */
            }
        }
    }
    CloseWindow(o);
    *out = r;
    return ok;
}

/* a line at the top of the screen, for a moment */
static void tell(struct Screen *s, const char *t)
{
    struct DrawInfo *d = GetScreenDrawInfo(s);
    struct Window *note;
    struct RastPort rp;
    WORD wd, ht;
    if (!d)
        return;
    InitRastPort(&rp);
    SetFont(&rp, d->dri_Font);
    wd = TextLength(&rp, (STRPTR)t, strlen(t)) + 20;
    ht = d->dri_Font->tf_YSize + 10;
    if (wd > s->Width) wd = s->Width;
    if ((note = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)s, WA_Left, (s->Width - wd) / 2, WA_Top, s->BarHeight + 8, WA_Width, wd,
                               WA_Height, ht, WA_Borderless, TRUE, WA_SmartRefresh, TRUE, WA_NoCareRefresh, TRUE, WA_Activate, FALSE, TAG_DONE))) {
        SetAPen(note->RPort, d->dri_Pens[FILLPEN]);
        RectFill(note->RPort, 0, 0, wd - 1, ht - 1);
        SetAPen(note->RPort, d->dri_Pens[FILLTEXTPEN]);
        SetDrMd(note->RPort, JAM1);
        SetFont(note->RPort, d->dri_Font);
        Move(note->RPort, 10, 5 + d->dri_Font->tf_Baseline);
        Text(note->RPort, (STRPTR)t, strlen(t));
        Delay(90);
        CloseWindow(note);
    }
    FreeScreenDrawInfo(s, d);
}

static BOOL keep_on(ULONG at, ULONG of)
{
    (void)at; (void)of;
    return !(SetSignal(0, 0) & SIGBREAKF_CTRL_C);
}

/* <dir>/Shot-20261229-141503.png: an Amiga disk keeps 30 letters */
static BOOL new_name(char *p, ULONG len)
{
    struct DateStamp ds;
    struct ClockData cd;
    char name[40];
    int k;
    DateStamp(&ds);
    Amiga2Date((ULONG)ds.ds_Days * 86400 + (ULONG)ds.ds_Minute * 60 + ds.ds_Tick / 50, &cd);
    for (k = 0; k < 10; k++) {
        BPTR l;
        char more[4] = "";
        if (k)
            snprintf(more, sizeof(more), "-%d", k);
        snprintf(name, sizeof(name), "Shot-%04d%02d%02d-%02d%02d%02d%s.%s", cd.year, cd.month, cd.mday, cd.hour, cd.min, cd.sec,
                 more, format ? "iff" : "png");
        if (strlen(dir) >= len)
            return FALSE;
        strcpy(p, dir);
        if (!AddPart((STRPTR)p, (STRPTR)name, len))
            return FALSE;
        if (!(l = Lock((STRPTR)p, SHARED_LOCK)))
            return TRUE;
        UnLock(l);
    }
    return FALSE;
}

/* the front screen; msg says what became of it */
static BOOL take(BOOL say)
{
    static Pic c;
    static char path[300];
    struct Rectangle r;
    struct Screen *s = IntuitionBase->FirstScreen;
    const char *why;
    BOOL ok = FALSE, chosen = TRUE;
    BPTR f;
    why = grab(s, &c);
    if (!why && what != SCREEN) {
        if ((chosen = choose(s, what, &r)))
            crop(&c, &r);
        else
            why = "No picture was taken.";
    }
    if (!why && !new_name(path, sizeof(path)))
        why = "The name of the drawer is too long.";
    if (!why) {
        if (!(f = Open((STRPTR)path, MODE_NEWFILE)))
            why = "Nothing can be written into this drawer.";
        else {
            ok = format ? write_iff(&c, f, keep_on) : write_png(&c, f, keep_on);
            if (!Close(f))
                ok = FALSE;
            if (!ok) {
                DeleteFile((STRPTR)path);
                why = "The picture could not be written: is the disk full?";
            }
        }
    }
    if (c.p)
        FreeVec(c.p);
    c.p = NULL;
    if (ok)
        snprintf(msg, sizeof(msg), "Saved: %s", path);
    else
        snprintf(msg, sizeof(msg), "%s", why);
    if (say && chosen && is_there(s))
        tell(s, msg);
    return ok;
}

/* ------------------------------------------------------------------ */
/* the window                                                          */

static void load_settings(void)
{
    static char line[300];
    BPTR f = Open((STRPTR)"ENV:Zorro/Shot", MODE_OLDFILE);
    if (!f)
        return;
    while (FGets(f, (STRPTR)line, sizeof(line))) {
        const char *v;
        line[strcspn(line, "\r\n")] = 0;
        if ((v = value_of(line, "What"))) what = atoi(v) % 3;
        else if ((v = value_of(line, "Format"))) format = atoi(v) & 1;
        else if ((v = value_of(line, "Wait"))) seconds = atoi(v);
        else if ((v = value_of(line, "Drawer")) && strlen(v) < sizeof(dir)) strcpy(dir, v);
    }
    Close(f);
    if (what < 0) what = 0;
    if (seconds < 0 || seconds > 60) seconds = 0;
}

static void take_settings(void)
{
    static char t[340], was[340];
    char *s;
    if (!win)
        return;
    what = get(G_WHAT, CHOOSER_Selected);
    format = get(G_FORMAT, CHOOSER_Selected);
    seconds = get(G_WAIT, INTEGER_Number);
    s = (char *)get(G_DIR, STRINGA_TextVal);
    strncpy(dir, s && s[0] ? s : "RAM:", sizeof(dir) - 1);
    snprintf(t, sizeof(t), "What=%d\nFormat=%d\nWait=%ld\nDrawer=%s\n", what, format, (long)seconds, dir);
    if (strcmp(t, was) && save_text("Shot", t))
        strcpy(was, t);
}

static struct HintInfo hints[] = {
    { G_WHAT, -1, (STRPTR)"For a window: click it. For an area: draw it with the left button. Esc: none", 0 },
    { G_WAIT, -1, (STRPTR)"Seconds before the picture, to open a menu for example", 0 },
    { G_DIR, -1, (STRPTR)"Where the pictures go", 0 },
    { G_START, -1, (STRPTR)"Then the close gadget hides this window, and the keys work", 0 },
    { -1, -1, NULL, 0 }
};
static struct List whatl, forml;

static void labels(struct List *l, const char *const *t)
{
    NewList(l);
    for (; *t; t++) {
        struct Node *n = AllocChooserNode(CNA_Text, (ULONG)*t, TAG_DONE);
        if (n) AddTail(l, n);
    }
}

static void hide(void)
{
    take_settings();
    if (win)
        DisposeObject(win);
    win = NULL;
    w = NULL;
}

static void show(void)
{
    struct Screen *s;
    if (win) {
        ScreenToFront(w->WScreen);
        WindowToFront(w);
        ActivateWindow(w);
        return;
    }
    if (!(s = LockPubScreen(NULL)))
        return;
    win = WindowObject,
        WA_Title, (ULONG)"ZorroShot - Pictures of the Screen", WA_PubScreen, (ULONG)s,
        WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_CloseGadget, TRUE, WA_SizeGadget, TRUE, WA_Activate, TRUE,
        WA_Width, s->Width < 480 ? s->Width : 460, WA_IDCMP, IDCMP_GADGETUP | IDCMP_CLOSEWINDOW | IDCMP_RAWKEY,
        WINDOW_Position, WPOS_CENTERSCREEN, WINDOW_GadgetHelp, TRUE, WINDOW_HintInfo, (ULONG)hints, WINDOW_LockHeight, TRUE,
        WINDOW_ParentGroup, VLayoutObject, LAYOUT_SpaceOuter, TRUE, LAYOUT_DeferLayout, TRUE,
            LAYOUT_AddChild, gad[G_WHAT] = ChooserObject, GA_ID, G_WHAT, GA_RelVerify, TRUE, CHOOSER_PopUp, TRUE,
                CHOOSER_Labels, (ULONG)&whatl, CHOOSER_Selected, what, ChooserEnd,
            CHILD_Label, LabelObject, LABEL_Text, (ULONG)"Picture of", LabelEnd,
            LAYOUT_AddChild, gad[G_FORMAT] = ChooserObject, GA_ID, G_FORMAT, GA_RelVerify, TRUE, CHOOSER_PopUp, TRUE,
                CHOOSER_Labels, (ULONG)&forml, CHOOSER_Selected, format, ChooserEnd,
            CHILD_Label, LabelObject, LABEL_Text, (ULONG)"File", LabelEnd,
            LAYOUT_AddChild, gad[G_WAIT] = IntegerObject, GA_ID, G_WAIT, GA_RelVerify, TRUE, GA_TabCycle, TRUE,
                INTEGER_Number, seconds, INTEGER_Minimum, 0, INTEGER_Maximum, 60, INTEGER_MaxChars, 3, IntegerEnd,
            CHILD_Label, LabelObject, LABEL_Text, (ULONG)"Wait (seconds)", LabelEnd,
            LAYOUT_AddChild, HLayoutObject,
                LAYOUT_AddChild, gad[G_DIR] = StringObject, GA_ID, G_DIR, GA_RelVerify, TRUE, GA_TabCycle, TRUE,
                    STRINGA_MaxChars, sizeof(dir), STRINGA_TextVal, (ULONG)dir, End,
                LAYOUT_AddChild, gad[G_PICK] = ButtonObject, GA_ID, G_PICK, GA_RelVerify, TRUE, GA_Text, (ULONG)"...", End, CHILD_WeightedWidth, 0,
            LayoutEnd, CHILD_Label, LabelObject, LABEL_Text, (ULONG)"Drawer", LabelEnd,
            LAYOUT_AddChild, gad[G_START] = CheckBoxObject, GA_ID, G_START, GA_RelVerify, TRUE, GA_Selected, autostart(),
                GA_Text, (ULONG)"Start with _Zorro (right Amiga+Shift+P takes one)", End,
            LAYOUT_AddChild, HLayoutObject, LAYOUT_EvenSize, TRUE,
                LAYOUT_AddChild, gad[G_TAKE] = ButtonObject, GA_ID, G_TAKE, GA_RelVerify, TRUE, GA_Text, (ULONG)"_Take Picture", End,
                LAYOUT_AddChild, gad[G_SHOW] = ButtonObject, GA_ID, G_SHOW, GA_RelVerify, TRUE, GA_Text, (ULONG)"_Open Drawer", End,
            LayoutEnd,
            LAYOUT_AddChild, gad[G_STATUS] = ButtonObject, GA_ID, G_STATUS, GA_ReadOnly, TRUE, BUTTON_BevelStyle, BVS_NONE,
                BUTTON_Justification, BCJ_LEFT, GA_Text, (ULONG)msg, End,
        LayoutEnd,
    WindowEnd;
    if (win && !(w = RA_OpenWindow(win))) {
        DisposeObject(win);
        win = NULL;
    }
    UnlockPubScreen(NULL, s);
}

static void see_key(CxMsg *m, CxObj *o)
{
    struct InputEvent *ie = (struct InputEvent *)CxMsgData(m);
    static BOOL eat;
    (void)o;
    if (!ie || !on || ie->ie_Class != IECLASS_RAWKEY || (ie->ie_Code & 0x7F) != 0x19)
        return;
    if (ie->ie_Code & IECODE_UP_PREFIX) {
        if (eat) ie->ie_Class = IECLASS_NULL;
        eat = FALSE;
        return;
    }
    if (!(ie->ie_Qualifier & IEQUALIFIER_RCOMMAND) || !(ie->ie_Qualifier & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)) ||
        (ie->ie_Qualifier & (IEQUALIFIER_CONTROL | IEQUALIFIER_LCOMMAND | IEQUALIFIER_LALT | IEQUALIFIER_RALT)))
        return;
    if (!(ie->ie_Qualifier & IEQUALIFIER_REPEAT))
        Signal(me, 1L << keysig);
    eat = TRUE;
    ie->ie_Class = IECLASS_NULL;
}

int main(int argc, char **argv)
{
    static const char *const whats[] = { "The whole screen", "A window", "An area", NULL }, *const forms[] = { "PNG", "IFF ILBM", NULL };
    struct NewBroker nb = { NB_VERSION, (STRPTR)"ZorroShot", (STRPTR)"ZorroShot 1.0 (DeltaSoft-Amiga)",
                            (STRPTR)"Pictures of the screen", NBU_UNIQUE, COF_SHOW_HIDE, 5, NULL, 0 };
    struct MsgPort *port = NULL;
    CxObj *broker = NULL, *see;
    BOOL done = FALSE, hidden;
    int rc = RETURN_FAIL;

    if (!resident_start(argc, argv, &hidden))
        return RETURN_OK;
    me = FindTask(NULL);
    labels(&whatl, whats);
    labels(&forml, forms);
    load_settings();
    port = CreateMsgPort();
    keysig = AllocSignal(-1);
    if (!port || keysig < 0)
        goto out;
    nb.nb_Port = port;
    if (!(broker = CxBroker(&nb, NULL)))
        goto out;
    if ((see = CxCustom(see_key, 0)))
        AttachCxObj(broker, see);
    ActivateCxObj(broker, TRUE);
    rc = RETURN_OK;
    if (!hidden) {
        show();
        done = !win;
    }

    while (!done) {
        CxMsg *m;
        ULONG wm = 0, got, r;
        UWORD code;
        if (win)
            GetAttr(WINDOW_SigMask, win, &wm);
        got = Wait(SIGBREAKF_CTRL_C | SIGBREAKF_CTRL_F | 1L << port->mp_SigBit | 1L << keysig | wm);
        if (got & SIGBREAKF_CTRL_C)
            done = TRUE;
        if (got & (1L << keysig)) {
            take_settings();
            take(TRUE);
            status(msg);
            SetSignal(0, 1L << keysig);
        }
        if (got & SIGBREAKF_CTRL_F)
            show();
        while ((m = (CxMsg *)GetMsg(port))) {
            ULONG t = CxMsgType(m), id = CxMsgID(m);
            ReplyMsg((struct Message *)m);
            if (t == CXM_COMMAND)
                switch (id) {
                case CXCMD_DISABLE: on = FALSE; ActivateCxObj(broker, FALSE); break;
                case CXCMD_ENABLE:  on = TRUE;  ActivateCxObj(broker, TRUE); break;
                case CXCMD_APPEAR:  show(); break;
                case CXCMD_DISAPPEAR: hide(); break;
                case CXCMD_KILL:    done = TRUE; break;
                }
        }
        while (win && (r = RA_HandleInput(win, &code)) != WMHI_LASTMSG) {
            BOOL shut = FALSE;
            switch (r & WMHI_CLASSMASK) {
            case WMHI_CLOSEWINDOW: shut = TRUE; break;
            case WMHI_RAWKEY: shut = code == 0x45; break;
            case WMHI_GADGETUP:
                switch (r & WMHI_GADGETMASK) {
                case G_PICK: {
                    static char p[ZC_PATH];
                    strcpy(p, dir);
                    if (pick_path(p, sizeof(dir), "Drawer for the pictures", TRUE, FALSE))
                        set(G_DIR, STRINGA_TextVal, (ULONG)p);
                    take_settings();
                    break; }
                case G_START: set_autostart(get(G_START, GA_Selected) != 0); break;
                case G_SHOW: take_settings(); show_drawer(dir); break;
                case G_TAKE: {
                    LONG i;
                    hide();             /* it is not in the picture */
                    for (i = 0; i < seconds * 50 && !(SetSignal(0, 0) & SIGBREAKF_CTRL_C); i += 10)
                        Delay(10);
                    Delay(15);          /* the windows behind it are painted again */
                    take(FALSE);
                    show();
                    break; }
                }
            }
            if (shut) {
                hide();
                done = !autostart();
            }
        }
    }
out:
    if (broker) {
        struct Message *m;
        DeleteCxObjAll(broker);
        while ((m = GetMsg(port)))
            ReplyMsg(m);
    }
    hide();
    sf_cleanup();
    if (CyberGfxBase) CloseLibrary(CyberGfxBase);
    if (keysig >= 0) FreeSignal(keysig);
    if (port) DeleteMsgPort(port);
    drop_port();
    return rc;
}
