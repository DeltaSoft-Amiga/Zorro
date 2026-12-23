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
 *
 * An item can have a sub-menu: it opens beside the item when the pointer
 * (or the cursor keys: right opens, left closes) gets to it. Each level is
 * a window of its own; the first stays the active one, so it hears the
 * mouse and the keys for all of them, and every position is worked out
 * from the screen's.
 */
#include "zorro.h"
#include "ctxmenu.h"

#include <intuition/intuition.h>
#include <graphics/gfxmacros.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <string.h>

#define PADX   8               /* left and right of the text */
#define PADY   2               /* above and below each item's text */
#define SEPH   6               /* height of a separator */
#define KEYGAP 24              /* between label and shortcut */
#define CHECKW 14              /* room for a check mark */
#define ARROWW 12              /* room for a sub-menu's arrow */
#define LEVELS 3

typedef struct {
    struct Window *w;
    const CtxItem *it;
    int    n;
    WORD   ih;                  /* item height */
    WORD   width;
    WORD   top[CTX_MAX];        /* each item's top (window coords) */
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
    if (c->sub) {
        /* a triangle, pointing at where the sub-menu opens */
        WORD ax = x1 - PADX - 1, ay = y + m->ih / 2, k;
        for (k = 0; k < 4; k++) {
            Move(rp, ax + k, ay - 3 + k);
            Draw(rp, ax + k, ay + 3 - k);
        }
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

/* open one level: beside x (or ending at ax, when there is no room), y */
static BOOL open_level(Menu *m, const CtxItem *items, int n, WORD x, WORD ax, WORD y, BOOL first)
{
    struct RastPort trp;
    struct TextFont *font = zscr->RastPort.Font;
    WORD lw = 0, kw = 0, h, i;
    BOOL subs = FALSE;

    memset(m, 0, sizeof(*m));
    if (n <= 0 || n > CTX_MAX)
        return FALSE;
    m->it = items;
    m->n = n;
    m->hot = -1;
    m->ih = font->tf_YSize + 2 * (zcompact ? 1 : PADY);

    InitRastPort(&trp);
    SetFont(&trp, font);
    for (i = 0; i < n; i++) {
        WORD l;
        if (items[i].flags & CTX_SEP)
            continue;
        if (items[i].flags & (CTX_CHECKED | CTX_CHECKABLE))
            m->checks = TRUE;
        if (items[i].sub)
            subs = TRUE;
        l = TextLength(&trp, (STRPTR)items[i].label, strlen(items[i].label));
        if (l > lw) lw = l;
        if (items[i].key) {
            l = TextLength(&trp, (STRPTR)items[i].key, strlen(items[i].key));
            if (l > kw) kw = l;
        }
    }
    m->width = lw + 2 * PADX + 4 + (kw ? kw + KEYGAP : subs ? ARROWW : 0) + (m->checks ? CHECKW : 0);
    h = 2;
    for (i = 0; i < n; i++) {
        m->top[i] = h;
        h += (items[i].flags & CTX_SEP) ? SEPH : m->ih;
    }
    h += 2;

    /* kept on the screen */
    if (x + m->width > zscr->Width)  x = ax - m->width;
    if (y + h > zscr->Height)        y = zscr->Height - h;
    if (x < 0) x = 0;
    if (y < 0) y = 0;

    m->bg     = zdri->dri_Pens[BARBLOCKPEN];
    m->fg     = zdri->dri_Pens[BARDETAILPEN];
    m->hifill = zdri->dri_Pens[FILLPEN];
    m->hitext = zdri->dri_Pens[FILLTEXTPEN];
    m->shine  = zdri->dri_Pens[SHINEPEN];
    m->shadow = zdri->dri_Pens[SHADOWPEN];
    if (m->hifill == m->bg) {           /* a screen with odd pens */
        m->hifill = m->fg;
        m->hitext = m->bg;
    }

    m->w = OpenWindowTags(NULL,
        WA_PubScreen, (ULONG)zscr,
        WA_Left, x, WA_Top, y,
        WA_Width, m->width, WA_Height, h,
        WA_Borderless, TRUE,
        WA_Activate, first,
        WA_RMBTrap, TRUE,
        WA_ReportMouse, TRUE,
        WA_SmartRefresh, TRUE,
        WA_NoCareRefresh, TRUE,
        WA_IDCMP, IDCMP_MOUSEMOVE | IDCMP_MOUSEBUTTONS | IDCMP_INACTIVEWINDOW | IDCMP_RAWKEY,
        TAG_DONE);
    if (!m->w)
        return FALSE;
    SetFont(m->w->RPort, font);
    draw_all(m);
    return TRUE;
}

typedef struct {
    Menu m[LEVELS];
    int  depth;                 /* levels open */
} Stack;

static void close_to(Stack *s, int depth)
{
    while (s->depth > depth) {
        Menu *m = &s->m[--s->depth];
        if (m->w)
            CloseWindow(m->w);
        m->w = NULL;
    }
}

/* the sub-menu of the marked item of the last level */
static BOOL open_sub(Stack *s)
{
    Menu *m = &s->m[s->depth - 1];
    const CtxItem *c = &m->it[m->hot];
    if (m->hot < 0 || !c->sub || s->depth >= LEVELS)
        return FALSE;
    if (!open_level(&s->m[s->depth], c->sub, c->nsub, m->w->LeftEdge + m->width - 3,
                    m->w->LeftEdge + 3, m->w->TopEdge + m->top[m->hot] - 2, FALSE))
        return FALSE;
    s->depth++;
    return TRUE;
}

/* the level at screen position x,y, -1; *at: the item there */
static int level_at(Stack *s, WORD x, WORD y, int *at)
{
    int l;
    for (l = s->depth - 1; l >= 0; l--) {
        struct Window *w = s->m[l].w;
        if (x >= w->LeftEdge && y >= w->TopEdge && x < w->LeftEdge + w->Width && y < w->TopEdge + w->Height) {
            *at = item_at(&s->m[l], x - w->LeftEdge, y - w->TopEdge);
            return l;
        }
    }
    *at = -1;
    return -1;
}

/* the pointer is on item at of level l */
static void point(Stack *s, int l, int at)
{
    Menu *m;
    if (l < 0) {
        /* outside: the last level loses its mark, the way to it stays */
        set_hot(&s->m[s->depth - 1], -1);
        return;
    }
    m = &s->m[l];
    if (!selectable(m, at))
        at = -1;
    if (at < 0 && s->depth > l + 1)
        return;                         /* on a line or an edge, on the way to the sub-menu */
    if (at == m->hot && (at < 0 || !m->it[at].sub || s->depth > l + 1)) {
        if (s->depth > l + 1)
            set_hot(&s->m[l + 1], -1);
        return;
    }
    close_to(s, l + 1);
    set_hot(m, at);
    if (at >= 0 && m->it[at].sub)
        open_sub(s);
}

/* is the active window one of ours? */
static BOOL ours_active(Stack *s)
{
    struct Window *a;
    ULONG il = LockIBase(0);
    int l;
    a = IntuitionBase->ActiveWindow;
    UnlockIBase(il);
    for (l = 0; l < s->depth; l++)
        if (s->m[l].w == a)
            return TRUE;
    return FALSE;
}

ULONG ctxmenu_run(struct Window *parent, WORD sx, WORD sy, const CtxItem *items, int n)
{
    static Stack st;                    /* big, and only one menu at a time */
    ULONG result = 0, secs0, mics0;
    BOOL held = TRUE, done = FALSE, moved = FALSE;

    if (!zscr)
        return 0;
    st.depth = 0;
    if (!open_level(&st.m[0], items, n, sx + 2, sx - 2, sy + 2, TRUE))
        return 0;
    st.depth = 1;
    CurrentTime(&secs0, &mics0);

    while (!done) {
        ULONG sigs = 0;
        int l;
        for (l = 0; l < st.depth; l++)
            sigs |= 1UL << st.m[l].w->UserPort->mp_SigBit;
        Wait(sigs);
        for (l = 0; !done && l < st.depth; l++) {
            struct IntuiMessage *im;
            while (!done && l < st.depth && (im = (struct IntuiMessage *)GetMsg(st.m[l].w->UserPort))) {
                ULONG cl = im->Class, secs = im->Seconds, mics = im->Micros;
                UWORD code = im->Code;
                WORD mx = im->MouseX + st.m[l].w->LeftEdge, my = im->MouseY + st.m[l].w->TopEdge;
                int at, lev;
                Menu *last;
                ReplyMsg((struct Message *)im);
                lev = level_at(&st, mx, my, &at);
                switch (cl) {
                case IDCMP_MOUSEMOVE: {
                    WORD ax = mx - sx, ay = my - sy;
                    if (ax > 4 || ax < -4 || ay > 4 || ay < -4)
                        moved = TRUE;
                    point(&st, lev, at);
                    break;
                }
                case IDCMP_MOUSEBUTTONS:
                    if (code == MENUUP || code == SELECTUP) {
                        LONG ms = (LONG)(secs - secs0) * 1000 + ((LONG)mics - (LONG)mics0) / 1000;
                        if (lev >= 0 && selectable(&st.m[lev], at)) {
                            /* a quick click and let go where it opened does
                             * not pick: the menu stays open */
                            if (held && code == MENUUP && !moved && ms < 300) {
                                held = FALSE;
                                break;
                            }
                            point(&st, lev, at);
                            if (!st.m[lev].it[at].sub) {
                                result = st.m[lev].it[at].cmd;
                                done = TRUE;
                            }
                        } else if (held && code == MENUUP) {
                            if ((moved || ms >= 300) && lev < 0)
                                done = TRUE;    /* let go outside the items */
                        } else if (lev < 0)
                            done = TRUE;
                        held = FALSE;
                    } else if (code == SELECTDOWN || code == MENUDOWN) {
                        if (lev < 0)
                            done = TRUE;
                    }
                    break;
                case IDCMP_INACTIVEWINDOW:
                    Delay(1);               /* a click on a sub-menu makes that one active */
                    if (ours_active(&st))
                        break;
                    done = TRUE;
                    parent = NULL;          /* another window was clicked: leave it active */
                    break;
                case IDCMP_RAWKEY:
                    if (code & IECODE_UP_PREFIX)
                        break;
                    last = &st.m[st.depth - 1];
                    switch (code) {
                    case 0x45: done = TRUE; break;                  /* Esc */
                    case 0x4C: step(last, -1); break;               /* up */
                    case 0x4D: step(last, 1); break;                /* down */
                    case 0x4F:                                      /* left */
                        if (st.depth > 1)
                            close_to(&st, st.depth - 1);
                        break;
                    case 0x4E:                                      /* right */
                    case 0x44: case 0x43:                           /* Return, Enter */
                        if (!selectable(last, last->hot))
                            break;
                        if (last->it[last->hot].sub) {
                            if (open_sub(&st))
                                step(&st.m[st.depth - 1], 1);
                        } else if (code != 0x4E) {
                            result = last->it[last->hot].cmd;
                            done = TRUE;
                        }
                        break;
                    }
                    break;
                }
            }
        }
    }
    close_to(&st, 0);
    if (parent)
        ActivateWindow(parent);
    return result;
}
