/*
 * Zorro - the window of the file operations: the one that runs, those that
 * wait, and the speed limit for the network. It is in Zorro.tools. Unlike
 * the other windows there it stays open beside everything else: the main
 * loop asks for its signals (operations_sigmask) and calls it.
 */
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <intuition/gadgetclass.h>
#include <classes/window.h>
#include <gadgets/layout.h>
#include <gadgets/button.h>
#include <gadgets/chooser.h>
#include <gadgets/fuelgauge.h>
#include <gadgets/listbrowser.h>
#include <images/label.h>
#include <proto/exec.h>
#include <clib/alib_protos.h>
#include <proto/intuition.h>
#include <proto/window.h>
#include <proto/layout.h>
#include <proto/button.h>
#include <proto/chooser.h>
#include <proto/fuelgauge.h>
#include <proto/listbrowser.h>
#include <proto/label.h>
#include <reaction/reaction_macros.h>
#include <string.h>
#include <stdio.h>

#include "zorro.h"
#include "fileops.h"
#include "net.h"

struct Library *ChooserBase, *FuelGaugeBase;    /* open only while the window is */

enum { O_PAUSE = 1, O_STOP, O_LIST, O_UP, O_DOWN, O_REMOVE, O_LIMIT, O_ALL, O_CLOSE, O_COUNT };

static const UWORD limits[] = { 0, 10, 25, 50, 100, 250, 500, 1000, 2000 };
#define NLIMITS (sizeof(limits) / sizeof(limits[0]))

static Object *wo, *gad[O_COUNT], *head, *line, *gauge, *title;
static struct Window *win;
static struct List rows, labels;
static char headt[200], linet[256], had[200], hadline[256];
static ULONG shown;             /* what the list shows: a sum over the jobs that wait */
static LONG level;
static BOOL paused, off[O_COUNT];

static void free_labels(void)
{
    struct Node *n;
    while ((n = RemHead(&labels)))
        FreeChooserNode(n);
}

static UWORD value[NLIMITS + 1];    /* what each of them means */

static ULONG limit_labels(void)
{
    static char text[NLIMITS + 1][24];      /* (the chooser of AmigaOS 3 does not copy it) */
    ULONG i, at = 0;
    struct Node *n;
    NewList(&labels);
    for (i = 0; i <= NLIMITS; i++) {
        ULONG v = i < NLIMITS ? limits[i] : zprefs.netlimit;
        char *t;
        if (i == NLIMITS && at)
            break;
        if (!v && i)
            break;
        if (v == zprefs.netlimit)
            at = i;
        value[i] = v;
        t = text[i];
        if (!v)
            strcpy(t, "no limit");
        else if (v >= 1000 && v % 1000 == 0)
            snprintf(t, sizeof(text[i]), "%lu MB/s", (unsigned long)(v / 1000));
        else
            snprintf(t, sizeof(text[i]), "%lu KB/s", (unsigned long)v);
        if ((n = AllocChooserNode(CNA_Text, (ULONG)t, TAG_DONE)))
            AddTail(&labels, n);
    }
    return at;
}

static void able(int id, BOOL on)
{
    if (off[id] == !on)
        return;
    off[id] = !on;
    SetGadgetAttrs((struct Gadget *)gad[id], win, NULL, GA_Disabled, !on, TAG_DONE);
    RefreshGList((struct Gadget *)gad[id], win, NULL, 1);
}

static ULONG sum(void)
{
    ULONG s = 1;
    ZJob *j;
    for (j = zwaiting; j; j = j->next)
        s = s * 31 + j->id;
    return s;
}

static ULONG chosen(void)
{
    struct Node *n = NULL;
    ULONG id = 0;
    GetAttr(LISTBROWSER_SelectedNode, gad[O_LIST], (ULONG *)&n);
    if (n)
        GetListBrowserNodeAttrs(n, LBNA_UserData, (ULONG)&id, TAG_DONE);
    return id;
}

static void fill_list(ULONG id)
{
    ZJob *j;
    LONG i = 0, sel = -1;
    SetGadgetAttrs((struct Gadget *)gad[O_LIST], win, NULL, LISTBROWSER_Labels, ~0UL, TAG_DONE);
    FreeListBrowserList(&rows);
    NewList(&rows);
    for (j = zwaiting; j; j = j->next, i++) {
        char t[220];
        struct Node *n;
        fileops_text(j, t, sizeof(t));
        if ((n = AllocListBrowserNode(1, LBNA_UserData, j->id, LBNA_Column, 0, LBNCA_CopyText, TRUE, LBNCA_Text, (ULONG)t, TAG_DONE)))
            AddTail(&rows, n);
        if (j->id == id)
            sel = i;
    }
    SetGadgetAttrs((struct Gadget *)gad[O_LIST], win, NULL, LISTBROWSER_Labels, (ULONG)&rows, LISTBROWSER_Selected, sel,
                   sel >= 0 ? LISTBROWSER_MakeVisible : TAG_IGNORE, sel, TAG_DONE);
    shown = sum();
}

static void show(BOOL all)
{
    LONG l = 0;
    BOOL any = zjob || zwaiting;
    ULONG id, s = sum();
    char *c;

    if (zjob) {
        fileops_text(zjob, headt, sizeof(headt));
        fileops_progress(linet, sizeof(linet));
        if ((c = strstr(linet, "  (Esc")))
            *c = 0;
        l = zjob->phase == PHASE_SCAN ? 0 : fileops_percent(zjob);
    } else if (zwaiting) {
        strcpy(headt, zheld == 1 ? "The last operation was stopped." :
                      zheld == 2 ? "The last operation left something out." : "Paused.");
        strcpy(linet, zheld == 2 ? "The next one takes files away: look first, then Continue." : "Those that wait go on with Continue.");
    } else {
        strcpy(headt, "No file operation is running.");
        linet[0] = 0;
    }
    if (all || strcmp(headt, had)) {
        SetGadgetAttrs((struct Gadget *)head, win, NULL, GA_Text, (ULONG)headt, TAG_DONE);
        strcpy(had, headt);
    }
    if (all || strcmp(linet, hadline)) {
        SetGadgetAttrs((struct Gadget *)line, win, NULL, GA_Text, (ULONG)linet, TAG_DONE);
        strcpy(hadline, linet);
    }
    if (all || l != level)
        SetGadgetAttrs((struct Gadget *)gauge, win, NULL, FUELGAUGE_Level, level = l, TAG_DONE);
    id = chosen();
    if (all || s != shown)
        fill_list(id);
    if (all || paused != zhold) {
        paused = zhold;
        SetGadgetAttrs((struct Gadget *)gad[O_PAUSE], win, NULL, GA_Text, (ULONG)(paused ? "_Continue" : "_Pause"), TAG_DONE);
        RefreshGList((struct Gadget *)gad[O_PAUSE], win, NULL, 1);
    }
    id = chosen();
    able(O_PAUSE, any);
    able(O_STOP, zjob && !zjob->abort);
    able(O_ALL, zwaiting != NULL);
    able(O_REMOVE, id != 0);
    able(O_UP, id && zwaiting && id != zwaiting->id);
    {
        ZJob *j = zwaiting;
        while (j && j->next)
            j = j->next;
        able(O_DOWN, id && j && id != j->id);
    }
}

void operations_close(void)
{
    if (wo)
        DisposeObject(wo);
    wo = NULL;
    win = NULL;
    if (ListBrowserBase && rows.lh_Head)
        FreeListBrowserList(&rows);
    if (ChooserBase) {
        if (labels.lh_Head)
            free_labels();
        CloseLibrary(ChooserBase);
    }
    if (FuelGaugeBase)
        CloseLibrary(FuelGaugeBase);
    ChooserBase = FuelGaugeBase = NULL;
    rows.lh_Head = labels.lh_Head = NULL;
}

static Object *button(int id, const char *text)
{
    return gad[id] = ButtonObject, GA_ID, id, GA_RelVerify, TRUE, GA_TabCycle, TRUE, GA_Text, (ULONG)text, End;
}

static Object *words(void)
{
    return ButtonObject, GA_ReadOnly, TRUE, BUTTON_BevelStyle, BVS_NONE, BUTTON_Justification, BCJ_LEFT,
        BUTTON_Transparent, TRUE, GA_Text, (ULONG)"", End;
}

void operations_window(BOOL front)
{
    ULONG at;
    LONG wd = zscr->Width < 560 ? zscr->Width : 540, fh = zscr->Font->ta_YSize, ht = fh * 20 + 90;
    if (win) {
        WindowToFront(win);
        if (front)
            ActivateWindow(win);
        show(FALSE);
        return;
    }
    if (ht > zscr->Height - zscr->BarHeight - 1)
        ht = zscr->Height - zscr->BarHeight - 1;
    ChooserBase = OpenLibrary((STRPTR)"gadgets/chooser.gadget", 44);
    FuelGaugeBase = OpenLibrary((STRPTR)"gadgets/fuelgauge.gadget", 44);
    if (!ChooserBase || !FuelGaugeBase) {
        operations_close();
        if (front)
            gui_message("Zorro", "gadgets/chooser.gadget or gadgets/fuelgauge.gadget 44 is missing.");
        return;
    }
    NewList(&rows);
    at = limit_labels();
    memset(off, 0, sizeof(off));
    wo = WindowObject,
        WA_Title, (ULONG)"Zorro - File Operations",
        WA_PubScreen, (ULONG)zscr,
        WA_DragBar, TRUE,
        WA_DepthGadget, TRUE,
        WA_CloseGadget, TRUE,
        WA_SizeGadget, TRUE,
        WA_Activate, front,
        WA_Left, gui_mid_x(wd), WA_Top, gui_mid_y(ht), WA_Width, wd, WA_Height, ht,
        WA_IDCMP, IDCMP_GADGETUP | IDCMP_CLOSEWINDOW | IDCMP_RAWKEY | IDCMP_NEWSIZE,
        WINDOW_ParentGroup, VLayoutObject,
            LAYOUT_SpaceOuter, TRUE,
            LAYOUT_DeferLayout, TRUE,
            LAYOUT_AddChild, head = words(),
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, line = words(),
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, gauge = FuelGaugeObject,
                FUELGAUGE_Min, 0, FUELGAUGE_Max, 100, FUELGAUGE_Level, 0, FUELGAUGE_Percent, TRUE,
                FUELGAUGE_Ticks, 0, FUELGAUGE_Orientation, FGORIENT_HORIZ,
            End,
            CHILD_MinHeight, fh + 6,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, HLayoutObject,
                LAYOUT_EvenSize, TRUE,
                LAYOUT_AddChild, button(O_PAUSE, "_Continue"),
                LAYOUT_AddChild, button(O_STOP, "_Stop This One"),
            End,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, title = words(),
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, gad[O_LIST] = ListBrowserObject,
                GA_ID, O_LIST, GA_RelVerify, TRUE, GA_TabCycle, TRUE,
                LISTBROWSER_Labels, (ULONG)&rows,
                LISTBROWSER_ShowSelected, TRUE,
                LISTBROWSER_AutoWheel, TRUE,
            End,
            CHILD_MinHeight, fh * 3 + 8,
            LAYOUT_AddChild, HLayoutObject,
                LAYOUT_EvenSize, TRUE,
                LAYOUT_AddChild, button(O_UP, "_Earlier"),
                LAYOUT_AddChild, button(O_DOWN, "_Later"),
                LAYOUT_AddChild, button(O_REMOVE, "_Remove"),
            End,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, HLayoutObject,
                LAYOUT_AddChild, gad[O_LIMIT] = ChooserObject,
                    GA_ID, O_LIMIT, GA_RelVerify, TRUE, GA_TabCycle, TRUE,
                    CHOOSER_PopUp, TRUE,
                    CHOOSER_Labels, (ULONG)&labels,
                End,
                CHILD_Label, LabelObject, LABEL_Text, (ULONG)"_Network speed:", End,
                LAYOUT_AddChild, button(O_ALL, "Cancel _All"),
                CHILD_WeightedWidth, 0,
            End,
            CHILD_WeightedHeight, 0,
        End,
    End;
    if (!wo || !(win = RA_OpenWindow(wo))) {
        operations_close();
        if (front)
            gui_message("Zorro", "The window cannot be opened: not enough memory?");
        return;
    }
    SetGadgetAttrs((struct Gadget *)gad[O_LIMIT], win, NULL, CHOOSER_Selected, at, TAG_DONE);
    SetGadgetAttrs((struct Gadget *)title, win, NULL, GA_Text, (ULONG)"Waiting, in this order:", TAG_DONE);
    show(TRUE);
}

ULONG operations_sigmask(void)
{
    ULONG sig = 0;
    if (wo)
        GetAttr(WINDOW_SigMask, wo, &sig);
    return sig;
}

void operations_tick(void)
{
    if (win)
        show(FALSE);
}

void operations_input(void)
{
    ULONG m, id;
    UWORD code;
    BOOL done = FALSE;
    while (win && !done && (m = RA_HandleInput(wo, &code)) != WMHI_LASTMSG) {
        switch (m & WMHI_CLASSMASK) {
        case WMHI_CLOSEWINDOW:
            done = TRUE;
            break;
        case WMHI_RAWKEY:
            if (code == 0x45)                   /* Esc */
                done = TRUE;
            break;
        case WMHI_GADGETUP:
            id = chosen();
            switch (m & WMHI_GADGETMASK) {
            case O_PAUSE:
                fileops_pause(!zhold);
                break;
            case O_STOP:
                fileops_abort();
                break;
            case O_UP:
            case O_DOWN:
                if (id && fileops_shift(id, (m & WMHI_GADGETMASK) == O_UP))
                    fill_list(id);
                break;
            case O_REMOVE:
                if (id)
                    fileops_remove(id);
                break;
            case O_ALL: {
                struct EasyStruct es = { sizeof(struct EasyStruct), 0, (STRPTR)"Zorro - File Operations", (STRPTR)"%s",
                                         (STRPTR)"Cancel Them|Back" };
                if (gui_easy(win, &es, NULL, (ULONG)"Cancel all file operations,\nthe running one and those that wait?") == 1)
                    fileops_cancel_all();
                break;
            }
            case O_LIMIT: {
                ULONG k = 0;
                GetAttr(CHOOSER_Selected, gad[O_LIMIT], &k);
                if (k <= NLIMITS) {
                    zprefs.netlimit = value[k];
                    prefs_save();
                }
                break;
            }
            }
            show(FALSE);
            break;
        }
    }
    if (done)
        operations_close();
}
