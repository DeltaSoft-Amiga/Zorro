/*
 * Zorro - View > Icon Theme > Manage...: every installed theme, also those
 * past the 16 the menu has room for. Use one, remove one, install one.
 */
#include <exec/memory.h>
#include <dos/dos.h>
#include <intuition/icclass.h>
#include <classes/window.h>
#include <gadgets/layout.h>
#include <gadgets/button.h>
#include <gadgets/listbrowser.h>
#include <images/label.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/utility.h>
#include <proto/intuition.h>
#include <proto/window.h>
#include <proto/layout.h>
#include <proto/button.h>
#include <proto/listbrowser.h>
#include <proto/label.h>
#include <reaction/reaction_macros.h>
#include <clib/alib_protos.h>
#include <string.h>
#include <stdio.h>

#include "zorro.h"

enum { G_LIST = 1, G_USE, G_REMOVE, G_INSTALL, G_CLOSE };

static char names[ZTHEMES_ALL][32];
static int nnames;

/* row 0 is the Amiga icons, row k the theme names[k - 1] */
static LONG fill(struct List *l, char *stat, ULONG slen)
{
    struct Node *n;
    LONG cur = 0;
    int k;
    static char row[ZTHEMES_ALL + 1][48];
    FreeListBrowserList(l);
    NewList(l);
    nnames = theme_list(names, ZTHEMES_ALL);
    for (k = 0; k <= nnames; k++) {
        const char *name = k ? names[k - 1] : "Amiga Icons";
        BOOL used = k ? !Stricmp((STRPTR)ztheme, (STRPTR)names[k - 1]) : !ztheme[0];
        if (used)
            cur = k;
        snprintf(row[k], sizeof(row[k]), "%s%s", name, used ? "  (in use)" : "");
        if ((n = AllocListBrowserNode(1, LBNA_Column, 0, LBNCA_Text, (ULONG)row[k], TAG_DONE)))
            AddTail(l, n);
    }
    snprintf(stat, slen, nnames == 1 ? "1 theme installed" : "%ld themes installed", (long)nnames);
    if (nnames > ZTHEMES)
        snprintf(stat + strlen(stat), slen - strlen(stat), " (the menu shows the first %d)", ZTHEMES);
    return cur;
}

static void refill(struct Window *w, Object *lb, Object *status, struct List *l, char *stat, ULONG slen)
{
    LONG cur;
    SetGadgetAttrs((struct Gadget *)lb, w, NULL, LISTBROWSER_Labels, ~0UL, TAG_DONE);
    cur = fill(l, stat, slen);
    SetGadgetAttrs((struct Gadget *)lb, w, NULL, LISTBROWSER_Labels, (ULONG)l,
                   LISTBROWSER_Selected, cur, LISTBROWSER_MakeVisible, cur, TAG_DONE);
    SetGadgetAttrs((struct Gadget *)status, w, NULL, GA_Text, (ULONG)stat, TAG_DONE);
}

void themes_window(void)
{
    static char stat[96];
    struct List l;
    Object *wo, *lb, *status;
    struct Window *w;
    LONG wd, ht;
    BOOL done = FALSE;
    LONG cur;

    if (!zscr || !ListBrowserBase)
        return;
    NewList(&l);
    cur = fill(&l, stat, sizeof(stat));
    wd = zscr->Width < 400 ? zscr->Width : 340;
    ht = zscr->Height < 300 ? zscr->Height - zscr->BarHeight - 1 : 300;
    wo = WindowObject,
        WA_Title, (ULONG)"Zorro - Icon Themes",
        WA_PubScreen, (ULONG)zscr,
        WA_DragBar, TRUE,
        WA_DepthGadget, TRUE,
        WA_CloseGadget, TRUE,
        WA_SizeGadget, TRUE,
        WA_Activate, TRUE,
        WA_Left, gui_mid_x(wd), WA_Top, gui_mid_y(ht), WA_Width, wd, WA_Height, ht,
        WA_IDCMP, IDCMP_GADGETUP | IDCMP_CLOSEWINDOW | IDCMP_RAWKEY,
        WINDOW_ParentGroup, VLayoutObject,
            LAYOUT_SpaceOuter, TRUE,
            LAYOUT_DeferLayout, TRUE,
            LAYOUT_AddChild, lb = ListBrowserObject,
                GA_ID, G_LIST, GA_RelVerify, TRUE,
                LISTBROWSER_Labels, (ULONG)&l,
                LISTBROWSER_ShowSelected, TRUE,
                LISTBROWSER_Selected, cur,
                LISTBROWSER_MakeVisible, cur,
            End,
            CHILD_MinHeight, zscr->Font->ta_YSize * 6,
            LAYOUT_AddChild, status = ButtonObject,
                GA_ReadOnly, TRUE, BUTTON_BevelStyle, BVS_NONE, BUTTON_Justification, BCJ_LEFT,
                BUTTON_Transparent, TRUE,
                GA_Text, (ULONG)stat,
            End,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, HLayoutObject,
                LAYOUT_EvenSize, TRUE,
                LAYOUT_AddChild, ButtonObject, GA_ID, G_USE, GA_RelVerify, TRUE,
                    GA_Text, (ULONG)"_Use", End,
                LAYOUT_AddChild, ButtonObject, GA_ID, G_REMOVE, GA_RelVerify, TRUE,
                    GA_Text, (ULONG)"_Remove...", End,
                LAYOUT_AddChild, ButtonObject, GA_ID, G_INSTALL, GA_RelVerify, TRUE,
                    GA_Text, (ULONG)"_Install...", End,
                LAYOUT_AddChild, ButtonObject, GA_ID, G_CLOSE, GA_RelVerify, TRUE,
                    GA_Text, (ULONG)"_Close", End,
            End,
            CHILD_WeightedHeight, 0,
        End,
    End;
    if (!wo) {
        FreeListBrowserList(&l);
        return;
    }
    if ((w = RA_OpenWindow(wo))) {
        ULONG sig;
        GetAttr(WINDOW_SigMask, wo, &sig);
        while (!done) {
            ULONG m;
            UWORD code;
            gui_wait(sig, w);
            while (!done && (m = RA_HandleInput(wo, &code)) != WMHI_LASTMSG) {
                ULONG act = 0, sel = 0, ev = 0;
                switch (m & WMHI_CLASSMASK) {
                case WMHI_CLOSEWINDOW:
                    done = TRUE;
                    break;
                case WMHI_RAWKEY:
                    if (code == 0x45) done = TRUE;              /* Esc */
                    else if (code == 0x44 || code == 0x43) act = G_USE;   /* Return */
                    break;
                case WMHI_GADGETUP:
                    act = m & WMHI_GADGETMASK;
                    if (act == G_LIST) {
                        GetAttr(LISTBROWSER_RelEvent, lb, &ev);
                        act = ev == LBRE_DOUBLECLICK ? G_USE : 0;
                    }
                    break;
                }
                if (act == G_CLOSE)
                    done = TRUE;
                if (act != G_USE && act != G_REMOVE && act != G_INSTALL)
                    continue;
                GetAttr(LISTBROWSER_Selected, lb, &sel);
                if (act == G_INSTALL) {
                    gui_pick_theme();
                } else if ((LONG)sel < 0 || (LONG)sel > nnames) {
                    DisplayBeep(zscr);
                    continue;
                } else if (act == G_USE) {
                    gui_use_theme(sel ? names[sel - 1] : "");
                } else if (!sel) {
                    gui_message("Zorro - Icon Themes", "The Amiga icons are part of the system\nand cannot be removed.");
                } else
                    gui_remove_theme(names[sel - 1], TRUE);
                refill(w, lb, status, &l, stat, sizeof(stat));
            }
        }
    }
    DisposeObject(wo);
    gui_wait_done();
    FreeListBrowserList(&l);
}
