/* Zorro - right-click (context) menus
 *
 * A small borderless window at the pointer, drawn in the screen's menu
 * colours. Used by the file manager panes and the desktop icons.
 *
 * Two ways to use it, as on other systems:
 *  - hold the right button, move to an item, let go;
 *  - click and let go at once: the menu stays open, then click an item
 *    (left or right button), or use the cursor keys and Return.
 * Esc, a click elsewhere, or letting go outside closes it.
 */
#include "zorro.h"
#include "ctxmenu.h"

#include <intuition/intuition.h>
#include <graphics/gfxmacros.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/exec.h>
#include <string.h>

#define PADX   8               /* left and right of the text */
#define PADY   2               /* above and below each item's text */
#define SEPH   6               /* height of a separator */
#define KEYGAP 24              /* between label and shortcut */
#define CHECKW 14              /* room for a check mark */

typedef struct {
    struct Window *w;
    const CtxItem *it;
    int    n;
    WORD   ih;                  /* item height */
    WORD   width;
    WORD   *top;                /* each item's top (window coords) */
    int    hot;                 /* highlighted item, -1 none */
    BOOL   checks;              /* some item can be checked: indent labels */
    UWORD  bg, fg, hifill, hitext, shine, shadow;
} Menu;

static BOOL selectable(const Menu *m, int i)
{
    return i >= 0 && i < m->n && !(m->it[i].flags & (CTX_SEP | CTX_OFF));
}

static void draw_item(Menu *m, int i)
{
    struct RastPort *rp = m->w->RPort;
    const CtxItem *c = &m->it[i];
    WORD y = m->top[i], x0 = 2, x1 = m->width - 3;
    BOOL hot = (i == m->hot);
    WORD base;

    if (c->flags & CTX_SEP) {
        WORD my = y + SEPH / 2 - 1;
        SetAPen(rp, m->bg);
        RectFill(rp, x0, y, x1, y + SEPH - 1);
        SetAPen(rp, m->shadow);
        Move(rp, x0 + 2, my); Draw(rp, x1 - 2, my);
        SetAPen(rp, m->shine);
        Move(rp, x0 + 2, my + 1); Draw(rp, x1 - 2, my + 1);
        return;
    }
    SetAPen(rp, hot ? m->hifill : m->bg);
    RectFill(rp, x0, y, x1, y + m->ih - 1);
    SetAPen(rp, hot ? m->hitext : m->fg);
    SetDrMd(rp, JAM1);
    base = y + PADY + rp->TxBaseline;
    if (c->flags & CTX_CHECKED) {
        /* a small tick */
        WORD cx = x0 + PADX - 4, cy = y + m->ih / 2;
        Move(rp, cx, cy); Draw(rp, cx + 2, cy + 2); Draw(rp, cx + 7, cy - 3);
        Move(rp, cx, cy - 1); Draw(rp, cx + 2, cy + 1); Draw(rp, cx + 7, cy - 4);
    }
    Move(rp, x0 + PADX + (m->checks ? CHECKW : 0), base);
    Text(rp, (STRPTR)c->label, strlen(c->label));
    if (c->key) {
        WORD kl = TextLength(rp, (STRPTR)c->key, strlen(c->key));
        Move(rp, x1 - PADX - kl, base);
        Text(rp, (STRPTR)c->key, strlen(c->key));
    }
    if (c->flags & CTX_OFF) {
        /* ghost it, like Intuition does for disabled menu items */
        static UWORD ghost[] = { 0x8888, 0x2222 };
        SetAPen(rp, m->bg);
        SetAfPt(rp, ghost, 1);
        RectFill(rp, x0, y, x1, y + m->ih - 1);
        SetAfPt(rp, NULL, 0);
    }
}

static void draw_all(Menu *m)
{
    struct RastPort *rp = m->w->RPort;
    WORD w = m->w->Width - 1, h = m->w->Height - 1;
    int i;
    SetAPen(rp, m->bg);
    RectFill(rp, 0, 0, w, h);
    /* a raised frame */
    SetAPen(rp, m->shine);
    Move(rp, 0, h); Draw(rp, 0, 0); Draw(rp, w, 0);
    SetAPen(rp, m->shadow);
    Move(rp, w, 1); Draw(rp, w, h); Draw(rp, 1, h);
    Move(rp, w - 1, 1); Draw(rp, w - 1, h - 1);
    for (i = 0; i < m->n; i++)
        draw_item(m, i);
}

static void set_hot(Menu *m, int i)
{
    int old = m->hot;
    if (i == old)
        return;
    m->hot = i;
    if (old >= 0) draw_item(m, old);
    if (i >= 0) draw_item(m, i);
}

/* the item at window position x,y (any kind), -1 outside */
static int item_at(Menu *m, WORD x, WORD y)
{
    int i;
    if (x < 2 || x >= m->width - 2)
        return -1;
    for (i = 0; i < m->n; i++) {
        WORD h = (m->it[i].flags & CTX_SEP) ? SEPH : m->ih;
        if (y >= m->top[i] && y < m->top[i] + h)
            return i;
    }
    return -1;
}

static void step(Menu *m, int d)
{
    int i = m->hot, k;
    for (k = 0; k < m->n; k++) {
        i += d;
        if (i < 0) i = m->n - 1;
        if (i >= m->n) i = 0;
        if (selectable(m, i)) {
            set_hot(m, i);
            return;
        }
    }
}

ULONG ctxmenu_run(struct Window *parent, WORD sx, WORD sy, const CtxItem *items, int n)
{
    Menu m;
    struct RastPort trp;
    struct TextFont *font = zscr->RastPort.Font;
    WORD lw = 0, kw = 0, h, x, y, i;
    ULONG result = 0, secs0, mics0;
    BOOL held = TRUE, done = FALSE, moved = FALSE;
    WORD tops[CTX_MAX];

    if (!zscr || n <= 0 || n > CTX_MAX)
        return 0;
    memset(&m, 0, sizeof(m));
    m.it = items;
    m.n = n;
    m.top = tops;
    m.hot = -1;
    m.ih = font->tf_YSize + 2 * PADY;

    InitRastPort(&trp);
    SetFont(&trp, font);
    for (i = 0; i < n; i++) {
        if (items[i].flags & CTX_SEP)
            continue;
        if (items[i].flags & CTX_CHECKED)
            m.checks = TRUE;
        if (TextLength(&trp, (STRPTR)items[i].label, strlen(items[i].label)) > lw)
            lw = TextLength(&trp, (STRPTR)items[i].label, strlen(items[i].label));
        if (items[i].key && TextLength(&trp, (STRPTR)items[i].key, strlen(items[i].key)) > kw)
            kw = TextLength(&trp, (STRPTR)items[i].key, strlen(items[i].key));
    }
    for (i = 0; i < n; i++)
        if (items[i].flags & CTX_CHECKABLE)
            m.checks = TRUE;
    m.width = lw + 2 * PADX + 4 + (kw ? kw + KEYGAP : 0) + (m.checks ? CHECKW : 0);
    h = 2;
    for (i = 0; i < n; i++) {
        tops[i] = h;
        h += (items[i].flags & CTX_SEP) ? SEPH : m.ih;
    }
    h += 2;

    /* at the pointer, kept on the screen */
    x = sx + 2;
    y = sy + 2;
    if (x + m.width > zscr->Width)  x = sx - m.width - 2;
    if (y + h > zscr->Height)       y = zscr->Height - h;
    if (x < 0) x = 0;
    if (y < 0) y = 0;

    m.bg     = zdri->dri_Pens[BARBLOCKPEN];
    m.fg     = zdri->dri_Pens[BARDETAILPEN];
    m.hifill = zdri->dri_Pens[FILLPEN];
    m.hitext = zdri->dri_Pens[FILLTEXTPEN];
    m.shine  = zdri->dri_Pens[SHINEPEN];
    m.shadow = zdri->dri_Pens[SHADOWPEN];
    if (m.hifill == m.bg) {             /* a screen with odd pens */
        m.hifill = m.fg;
        m.hitext = m.bg;
    }

    m.w = OpenWindowTags(NULL,
        WA_PubScreen, (ULONG)zscr,
        WA_Left, x, WA_Top, y,
        WA_Width, m.width, WA_Height, h,
        WA_Borderless, TRUE,
        WA_Activate, TRUE,
        WA_RMBTrap, TRUE,
        WA_ReportMouse, TRUE,
        WA_SmartRefresh, TRUE,
        WA_NoCareRefresh, TRUE,
        WA_IDCMP, IDCMP_MOUSEMOVE | IDCMP_MOUSEBUTTONS | IDCMP_INACTIVEWINDOW | IDCMP_RAWKEY,
        TAG_DONE);
    if (!m.w)
        return 0;
    SetFont(m.w->RPort, font);
    draw_all(&m);
    CurrentTime(&secs0, &mics0);

    while (!done) {
        struct IntuiMessage *im;
        WaitPort(m.w->UserPort);
        while (!done && (im = (struct IntuiMessage *)GetMsg(m.w->UserPort))) {
            ULONG cl = im->Class, secs = im->Seconds, mics = im->Micros;
            UWORD code = im->Code;
            WORD mx = im->MouseX, my = im->MouseY;
            int at;
            ReplyMsg((struct Message *)im);
            at = item_at(&m, mx, my);
            switch (cl) {
            case IDCMP_MOUSEMOVE: {
                WORD ax = mx + m.w->LeftEdge - sx, ay = my + m.w->TopEdge - sy;
                if (ax > 4 || ax < -4 || ay > 4 || ay < -4)
                    moved = TRUE;
                set_hot(&m, selectable(&m, at) ? at : -1);
                break;
            }
            case IDCMP_MOUSEBUTTONS:
                if (code == MENUUP || code == SELECTUP) {
                    LONG ms = (LONG)(secs - secs0) * 1000 + ((LONG)mics - (LONG)mics0) / 1000;
                    if (selectable(&m, at)) {
                        /* a quick click and let go where it opened does
                         * not pick: the menu stays open */
                        if (held && code == MENUUP && !moved && ms < 300) {
                            held = FALSE;
                            break;
                        }
                        result = m.it[at].cmd;
                        done = TRUE;
                    } else if (held && code == MENUUP) {
                        if (moved || ms >= 300)
                            done = TRUE;        /* let go outside the items */
                        else
                            held = FALSE;
                    } else if (at < 0 && (mx < 0 || my < 0 || mx >= m.w->Width || my >= m.w->Height))
                        done = TRUE;
                    held = FALSE;
                } else if (code == SELECTDOWN || code == MENUDOWN) {
                    if (mx < 0 || my < 0 || mx >= m.w->Width || my >= m.w->Height)
                        done = TRUE;
                }
                break;
            case IDCMP_INACTIVEWINDOW:
                done = TRUE;
                parent = NULL;          /* another window was clicked: leave it active */
                break;
            case IDCMP_RAWKEY:
                if (code & IECODE_UP_PREFIX)
                    break;
                switch (code) {
                case 0x45: done = TRUE; break;                  /* Esc */
                case 0x4C: step(&m, -1); break;                 /* up */
                case 0x4D: step(&m, 1); break;                  /* down */
                case 0x44: case 0x43:                           /* Return, Enter */
                    if (selectable(&m, m.hot)) {
                        result = m.it[m.hot].cmd;
                        done = TRUE;
                    }
                    break;
                }
                break;
            }
        }
    }
    CloseWindow(m.w);
    if (parent)
        ActivateWindow(parent);
    return result;
}
