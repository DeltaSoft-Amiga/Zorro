/*
 * Zorro - All Commands (Ctrl+Shift+P): type a few letters, pick a command
 * with the cursor keys, Return runs it. The list is the menu bar itself,
 * with the user's own commands, so it needs no table of its own.
 */
#include <exec/memory.h>
#include <dos/dos.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <intuition/icclass.h>
#include <intuition/sghooks.h>
#include <libraries/gadtools.h>
#include <classes/window.h>
#include <gadgets/layout.h>
#include <gadgets/button.h>
#include <gadgets/string.h>
#include <gadgets/listbrowser.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/utility.h>
#include <proto/intuition.h>
#include <proto/window.h>
#include <proto/layout.h>
#include <proto/button.h>
#include <proto/string.h>
#include <proto/listbrowser.h>
#include <reaction/reaction_macros.h>
#include <clib/alib_protos.h>
#include <string.h>
#include <stdio.h>

#include "zorro.h"
#include "cmd.h"

#define ITEMS_MAX 160
#define RECENT    6
#define ROWS_PAGE 8

enum { G_TEXT = 1, G_LIST };

typedef struct {
    ULONG cmd;
    char  name[88];         /* "Sort by: Name" */
    char  menu[24];
    char  key[24];
} Item;

static char recent[RECENT][88];         /* the last ones run, newest first */

static struct ColumnInfo cols[] = {
    { 56, (STRPTR)"Command", CIF_WEIGHTED },
    { 18, (STRPTR)"Menu", CIF_WEIGHTED },
    { 26, (STRPTR)"Key", CIF_WEIGHTED },
    { -1, (STRPTR)~0, -1 }
};

static const char *item_text(struct MenuItem *it)
{
    if (!(it->Flags & ITEMTEXT) || !it->ItemFill)
        return NULL;                    /* a separator */
    return (const char *)((struct IntuiText *)it->ItemFill)->IText;
}

/* one menu item: "Rename...  F2" is the name and its key */
static int add_item(Item *v, int n, struct Menu *m, struct MenuItem *up, struct MenuItem *it)
{
    const char *t = item_text(it), *k;
    ULONG cmd = (ULONG)GTMENUITEM_USERDATA(it), len;
    Item *e = &v[n];
    char part[64];
    if (!t || !cmd || cmd == CMD_PALETTE || !(it->Flags & ITEMENABLED) || n >= ITEMS_MAX)
        return n;
    k = strstr(t, "  ");
    len = k ? (ULONG)(k - t) + 1 : sizeof(part);
    xstrlcpy(part, t, len < sizeof(part) ? len : sizeof(part));
    while (k && *k == ' ')
        k++;
    e->cmd = cmd;
    snprintf(e->name, sizeof(e->name), "%s%s%s%s", up ? item_text(up) : "", up ? ": " : "", part,
             (it->Flags & (CHECKIT | CHECKED)) == (CHECKIT | CHECKED) ? "  (on)" : "");
    xstrlcpy(e->menu, m->MenuName ? (const char *)m->MenuName : "", sizeof(e->menu));
    if (k)
        xstrlcpy(e->key, k, sizeof(e->key));
    else if (it->Flags & COMMSEQ)
        snprintf(e->key, sizeof(e->key), "Amiga+%c", it->Command);
    else
        e->key[0] = 0;
    return n + 1;
}

static int collect(Item *v, struct Menu *m)
{
    struct MenuItem *it, *sub;
    int n = 0;
    for (; m; m = m->NextMenu)
        for (it = m->FirstItem; it; it = it->NextItem) {
            if (!it->SubItem)
                n = add_item(v, n, m, NULL, it);
            else if (item_text(it))
                for (sub = it->SubItem; sub; sub = sub->NextItem)
                    n = add_item(v, n, m, it, sub);
        }
    return n;
}

/* where word (len letters) is in s: 0 at its start, 1 at the start of a
 * word, 2 inside one, -1 nowhere */
static int find_word(const char *s, const char *word, ULONG len)
{
    const char *p;
    int best = -1;
    for (p = s; *p; p++)
        if (!Strnicmp((STRPTR)p, (STRPTR)word, len)) {
            if (p == s)
                return 0;
            if (p[-1] == ' ' || p[-1] == '/' || p[-1] == '(')
                return 1;
            best = 2;
        }
    return best;
}

/* every word typed has to be in the name or the menu's name: how good a
 * match (0 = best), -1 = none */
static int score(Item *e, const char *text)
{
    int total = 0;
    while (*text) {
        ULONG len;
        int s;
        while (*text == ' ')
            text++;
        if (!*text)
            break;
        len = strcspn(text, " ");
        if ((s = find_word(e->name, text, len)) < 0) {
            if (find_word(e->menu, text, len) != 0)
                return -1;
            s = 3;
        }
        total += s;
        text += len;
    }
    return total;
}

/* the length of a name without the "  (on)" that comes and goes */
static ULONG bare_len(const char *name)
{
    const char *on = strstr(name, "  (on)");
    return on ? (ULONG)(on - name) : strlen(name);
}

static int recent_pos(const char *name)
{
    ULONG len = bare_len(name);
    int i;
    for (i = 0; i < RECENT && recent[i][0]; i++)
        if (strlen(recent[i]) == len && !strncmp(recent[i], name, len))
            return i;
    return -1;
}

static void remember(const char *name)
{
    int i = recent_pos(name);
    if (i < 0)
        i = RECENT - 1;
    for (; i > 0; i--)
        strcpy(recent[i], recent[i - 1]);
    xstrlcpy(recent[0], name, bare_len(name) + 1);
}

/* show[]: the items that match, best first, the menus' order among equals;
 * those run lately come first among equals */
static int match(Item *v, int n, const char *text, UBYTE *show)
{
    static UBYTE rank[ITEMS_MAX];
    int i, j, k = 0;
    for (i = 0; i < n; i++) {
        int s = score(&v[i], text), r;
        if (s < 0)
            continue;
        if (s > 15)
            s = 15;
        r = recent_pos(v[i].name);
        s = s * (RECENT + 1) + (r < 0 ? RECENT : r);
        for (j = k++; j > 0 && rank[j - 1] > s; j--) {
            rank[j] = rank[j - 1];
            show[j] = show[j - 1];
        }
        rank[j] = s;
        show[j] = i;
    }
    return k;
}

static void fill(struct List *l, Item *v, UBYTE *show, int k)
{
    struct Node *n;
    int i;
    FreeListBrowserList(l);
    NewList(l);
    for (i = 0; i < k; i++) {
        Item *e = &v[show[i]];
        if ((n = AllocListBrowserNode(3,
                                      LBNA_Column, 0, LBNCA_Text, (ULONG)e->name,
                                      LBNA_Column, 1, LBNCA_Text, (ULONG)e->menu,
                                      LBNA_Column, 2, LBNCA_Text, (ULONG)e->key,
                                      TAG_DONE)))
            AddTail(l, n);
    }
}

/* Keys the text field must not keep: the cursor keys move in the list, Esc
 * closes. This runs in input.device: it only leaves marks for the window's
 * loop. */
static volatile LONG moved;
static volatile BOOL escaped;

static LONG key_move(UWORD code)
{
    switch (code) {
    case 0x4C: return -1;
    case 0x4D: return 1;
    case 0x48: return -ROWS_PAGE;
    case 0x49: return ROWS_PAGE;
    }
    return 0;
}

static ULONG text_hook(register struct Hook *h __asm("a0"), register struct SGWork *sgw __asm("a2"),
                       register ULONG *cmd __asm("a1"))
{
    LONG d;
    (void)h;
    if (*cmd != SGH_KEY)
        return 0;
    if (sgw->IEvent) {
        if ((d = key_move(sgw->IEvent->ie_Code)))
            moved += d;
        else if (sgw->IEvent->ie_Code == 0x45)
            escaped = TRUE;
        else
            return ~0UL;
        sgw->Actions &= ~(SGA_USE | SGA_BEEP);
    }
    return ~0UL;
}

static struct Hook texthook = { { NULL, NULL }, (ULONG (*)())text_hook, NULL, NULL };

/* the command picked, 0 = none */
ULONG palette_pick(struct Menu *menus)
{
    static char text[64], stat[48];
    static UBYTE show[ITEMS_MAX];
    struct List l;
    Object *wo, *str, *lb, *status;
    struct Window *w;
    Item *v;
    ULONG cmd = 0;
    int n, k, sel = 0;
    LONG x, y, wd, ht;

    if (!zscr || !menus || !ListBrowserBase)
        return 0;
    if (!(v = AllocVec(sizeof(Item) * ITEMS_MAX, MEMF_ANY)))
        return 0;
    n = collect(v, menus);
    text[0] = 0;
    k = match(v, n, text, show);
    NewList(&l);
    fill(&l, v, show, k);
    snprintf(stat, sizeof(stat), "%d commands", k);
    /* the middle of Zorro's window (window.class centres a window by its
     * smallest size, not by the one it opens with) */
    wd = zscr->Width < 700 ? zscr->Width * 4 / 5 : 520;
    ht = zscr->Height < 340 ? zscr->Height - zscr->BarHeight - 1 : 320;
    x = zwin ? zwin->LeftEdge + (zwin->Width - wd) / 2 : (zscr->Width - wd) / 2;
    y = zwin ? zwin->TopEdge + (zwin->Height - ht) / 2 : (zscr->Height - ht) / 2;
    x = x > zscr->Width - wd ? zscr->Width - wd : x;
    y = y > zscr->Height - ht ? zscr->Height - ht : y;
    x = x < 0 ? 0 : x;
    y = y < zscr->BarHeight + 1 ? zscr->BarHeight + 1 : y;
    wo = WindowObject,
        WA_Title, (ULONG)"Zorro - All Commands",
        WA_PubScreen, (ULONG)zscr,
        WA_DragBar, TRUE,
        WA_DepthGadget, TRUE,
        WA_CloseGadget, TRUE,
        WA_SizeGadget, TRUE,
        WA_Activate, TRUE,
        WA_Left, x, WA_Top, y, WA_Width, wd, WA_Height, ht,
        WA_IDCMP, IDCMP_GADGETUP | IDCMP_CLOSEWINDOW | IDCMP_RAWKEY | IDCMP_NEWSIZE,
        WINDOW_ParentGroup, VLayoutObject,
            LAYOUT_SpaceOuter, TRUE,
            LAYOUT_DeferLayout, TRUE,
            LAYOUT_AddChild, str = StringObject,
                GA_ID, G_TEXT, GA_RelVerify, TRUE,
                STRINGA_TextVal, (ULONG)"", STRINGA_MaxChars, sizeof(text) - 1,
                STRINGA_EditHook, (ULONG)&texthook,
            End,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, lb = ListBrowserObject,
                GA_ID, G_LIST, GA_RelVerify, TRUE,
                LISTBROWSER_ColumnInfo, (ULONG)cols,
                LISTBROWSER_ColumnTitles, TRUE,
                LISTBROWSER_Labels, (ULONG)&l,
                LISTBROWSER_ShowSelected, TRUE,
                LISTBROWSER_Spacing, 2,
                LISTBROWSER_Selected, 0,
            End,
            CHILD_MinHeight, zscr->Font->ta_YSize * 6,
            LAYOUT_AddChild, status = ButtonObject,
                GA_ReadOnly, TRUE, BUTTON_BevelStyle, BVS_NONE, BUTTON_Justification, BCJ_LEFT,
                BUTTON_Transparent, TRUE,
                GA_Text, (ULONG)stat,
            End,
            CHILD_WeightedHeight, 0,
        End,
    End;
    if (!wo) {
        FreeListBrowserList(&l);
        FreeVec(v);
        return 0;
    }
    gui_busy(TRUE);
    if ((w = RA_OpenWindow(wo))) {
        BOOL done = FALSE;
        moved = 0;
        escaped = FALSE;
        ActivateGadget((struct Gadget *)str, w, NULL);
        while (!done) {
            ULONG m, ev;
            UWORD code;
            LONG d = 0;
            BOOL run = FALSE;
            STRPTR now = NULL;
            while (!done && (m = RA_HandleInput(wo, &code)) != WMHI_LASTMSG) {
                switch (m & WMHI_CLASSMASK) {
                case WMHI_CLOSEWINDOW:
                    done = TRUE;
                    break;
                case WMHI_RAWKEY:       /* after a click in the list */
                    if (code == 0x45) done = TRUE;
                    else if (code == 0x44 || code == 0x43) run = TRUE;
                    else d += key_move(code);
                    break;
                case WMHI_GADGETUP:
                    if ((m & WMHI_GADGETMASK) == G_TEXT)
                        run = TRUE;     /* Return */
                    else if ((m & WMHI_GADGETMASK) == G_LIST) {
                        ULONG s = ~0UL;
                        GetAttr(LISTBROWSER_Selected, lb, &s);
                        if ((LONG)s >= 0 && (LONG)s < k)
                            sel = s;
                        ev = 0;
                        GetAttr(LISTBROWSER_RelEvent, lb, &ev);
                        if (ev == LBRE_DOUBLECLICK)
                            run = TRUE;
                    }
                    break;
                }
            }
            if (done || escaped)
                break;
            GetAttr(STRINGA_TextVal, str, (ULONG *)&now);
            if (now && strcmp((char *)now, text)) {
                xstrlcpy(text, (char *)now, sizeof(text));
                k = match(v, n, text, show);
                sel = 0;
                SetGadgetAttrs((struct Gadget *)lb, w, NULL, LISTBROWSER_Labels, ~0UL, TAG_DONE);
                fill(&l, v, show, k);
                SetGadgetAttrs((struct Gadget *)lb, w, NULL, LISTBROWSER_Labels, (ULONG)&l,
                               LISTBROWSER_Selected, k ? 0 : -1, LISTBROWSER_MakeVisible, 0, TAG_DONE);
                snprintf(stat, sizeof(stat), k == 1 ? "1 command" : k ? "%d commands" : "No command has this name", k);
                SetGadgetAttrs((struct Gadget *)status, w, NULL, GA_Text, (ULONG)stat, TAG_DONE);
            }
            Forbid();
            d += moved;
            moved = 0;
            Permit();
            if (d && k) {
                sel += d;
                sel = sel < 0 ? 0 : sel >= k ? k - 1 : sel;
                SetGadgetAttrs((struct Gadget *)lb, w, NULL, LISTBROWSER_Selected, sel,
                               LISTBROWSER_MakeVisible, sel, TAG_DONE);
            }
            if (run && k) {
                cmd = v[show[sel]].cmd;
                remember(v[show[sel]].name);
                done = TRUE;
            } else if (run) {
                DisplayBeep(zscr);
                ActivateGadget((struct Gadget *)str, w, NULL);
            } else
                Delay(3);
        }
    }
    DisposeObject(wo);
    gui_busy(FALSE);
    FreeListBrowserList(&l);
    FreeVec(v);
    return cmd;
}
