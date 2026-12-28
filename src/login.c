/*
 * Zorro - the window that asks for a server's user name and password, and
 * the one that says which are saved (keep.c saves them).
 */
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <intuition/sghooks.h>
#include <intuition/gadgetclass.h>
#include <classes/window.h>
#include <gadgets/layout.h>
#include <gadgets/button.h>
#include <gadgets/checkbox.h>
#include <gadgets/string.h>
#include <images/label.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/window.h>
#include <proto/layout.h>
#include <proto/button.h>
#include <proto/checkbox.h>
#include <proto/string.h>
#include <proto/label.h>
#include <reaction/reaction_macros.h>
#include <string.h>
#include <stdio.h>

#include "zorro.h"
#include "net.h"
#include "strfield.h"

struct Library *CheckBoxBase;           /* open only while the window is */

#define K_ESC 0x45

enum { L_USER = 1, L_PASS, L_KEEP, L_OK, L_CANCEL };

/* u has the server and the name so far; *keep is the tick. TRUE: OK */
BOOL login_ask(ZUrl *u, BOOL *keep)
{
    Object *wo, *lay, *us, *pw, *cb = NULL;
    struct Window *w;
    char title[170];
    BOOL ok = FALSE, done = FALSE, noname = !strcmp(u->user, "anonymous");

    snprintf(title, sizeof(title), "Connect to %s", u->host);
    CheckBoxBase = OpenLibrary((STRPTR)"gadgets/checkbox.gadget", 44);
    if (CheckBoxBase)
        cb = CheckBoxObject,
            GA_ID, L_KEEP, GA_RelVerify, TRUE, GA_TabCycle, TRUE,
            GA_Selected, *keep,
            GA_Text, (ULONG)"_Save the name and password",
        End;
    wo = WindowObject,
        WA_Title, (ULONG)title,
        WA_PubScreen, (ULONG)zscr,
        WA_DragBar, TRUE,
        WA_DepthGadget, TRUE,
        WA_CloseGadget, TRUE,
        WA_Activate, TRUE,
        WA_IDCMP, IDCMP_GADGETUP | IDCMP_CLOSEWINDOW | IDCMP_RAWKEY,
        WINDOW_Position, WPOS_CENTERWINDOW,
        WINDOW_RefWindow, (ULONG)zwin,
        WINDOW_ParentGroup, lay = VLayoutObject,
            LAYOUT_SpaceOuter, TRUE,
            LAYOUT_AddChild, us = StringObject,
                GA_ID, L_USER, GA_RelVerify, TRUE, GA_TabCycle, TRUE,
                STRINGA_TextVal, (ULONG)(noname ? "" : u->user),
                STRINGA_MaxChars, sizeof(u->user) - 1,
            End,
            CHILD_Label, LabelObject, LABEL_Text, (ULONG)"User name:", End,
            CHILD_MinWidth, 240,
            CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, pw = StringObject,
                GA_ID, L_PASS, GA_RelVerify, TRUE, GA_TabCycle, TRUE,
                STRINGA_TextVal, (ULONG)"",
                STRINGA_MaxChars, sizeof(u->pass) - 1,
                STRINGA_HookType, SHK_PASSWORD,
            End,
            CHILD_Label, LabelObject, LABEL_Text, (ULONG)"Password:", End,
            CHILD_WeightedHeight, 0,
            cb ? LAYOUT_AddChild : TAG_IGNORE, (ULONG)cb,
            cb ? CHILD_WeightedHeight : TAG_IGNORE, 0,
            LAYOUT_AddChild, HLayoutObject,
                LAYOUT_EvenSize, TRUE,
                LAYOUT_AddChild, ButtonObject, GA_ID, L_OK, GA_RelVerify, TRUE, GA_TabCycle, TRUE, GA_Text, (ULONG)"_OK", End,
                LAYOUT_AddChild, ButtonObject, GA_ID, L_CANCEL, GA_RelVerify, TRUE, GA_TabCycle, TRUE, GA_Text, (ULONG)"_Cancel", End,
            End,
            CHILD_WeightedHeight, 0,
        End,
    End;
    if (wo) {
        gui_busy(TRUE);
        if ((w = RA_OpenWindow(wo))) {
            ULONG sig = 0;
            GetAttr(WINDOW_SigMask, wo, &sig);
            ActivateLayoutGadget((struct Gadget *)lay, w, NULL, (ULONG)(noname ? us : pw));
            while (!done) {
                ULONG r;
                UWORD code;
                gui_wait(sig, w);
                keep_stir();
                while (!done && (r = RA_HandleInput(wo, &code)) != WMHI_LASTMSG)
                    switch (r & WMHI_CLASSMASK) {
                    case WMHI_CLOSEWINDOW:
                        done = TRUE;
                        break;
                    case WMHI_RAWKEY:
                        if (code == K_ESC) done = TRUE;
                        break;
                    case WMHI_GADGETUP:
                        switch (r & WMHI_GADGETMASK) {
                        case L_USER:            /* Return goes on to the password (Tab does by itself) */
                            if (code != 9)
                                ActivateLayoutGadget((struct Gadget *)lay, w, NULL, (ULONG)pw);
                            break;
                        case L_PASS:
                            if (code != 9) ok = done = TRUE;
                            break;
                        case L_KEEP:            /* on with the typing: a letter would be a button's key */
                            ActivateLayoutGadget((struct Gadget *)lay, w, NULL, (ULONG)pw);
                            break;
                        case L_OK: ok = done = TRUE; break;
                        case L_CANCEL: done = TRUE; break;
                        }
                        break;
                    }
            }
            if (ok) {
                STRPTR s = NULL;
                ULONG v = 0;
                GetAttr(STRINGA_TextVal, us, (ULONG *)&s);
                xstrlcpy(u->user, s && s[0] ? (char *)s : "anonymous", sizeof(u->user));
                s = NULL;
                GetAttr(STRINGA_TextVal, pw, (ULONG *)&s);
                xstrlcpy(u->pass, s ? (char *)s : "", sizeof(u->pass));
                if (cb) {
                    GetAttr(GA_Selected, cb, &v);
                    *keep = v != 0;
                }
            }
        }
        DisposeObject(wo);
        gui_wait_done();
        gui_busy(FALSE);
    } else if (cb)
        DisposeObject(cb);
    if (CheckBoxBase)
        CloseLibrary(CheckBoxBase);
    CheckBoxBase = NULL;
    return ok;
}

/* Go/Saved Passwords: which there are, and forgetting them */
void login_kept(ZUrl *here)
{
    char *t = AllocVec(1600, MEMF_ANY);
    struct EasyStruct es = { sizeof(es), 0, (STRPTR)"Zorro - Saved Passwords", (STRPTR)"%s", NULL };
    ZUrl k;
    LONG n, r;
    BOOL is = FALSE, ok = TRUE;
    if (!t)
        return;
    n = keep_list(t, 1000);
    if (here) {
        k = *here;
        is = keep_get(&k, FALSE);
        memset(k.pass, 0, sizeof(k.pass));
    }
    if (!n)
        strcpy(t, "No passwords are saved.\n\nTo save one, tick \"Save the name and password\"\nwhen Zorro asks for it.");
    else
        strcat(t, "\n\nThey are encrypted with a key that only this Amiga has.");
    es.es_GadgetFormat = (STRPTR)(!n ? "OK" : is ? "Forget This Server|Forget All|Cancel" : "Forget All|Cancel");
    r = gui_easy(zwin, &es, NULL, t);
    if (n && r) {
        if (is && r == 1)
            ok = keep_put(&k, FALSE);
        else
            ok = keep_put(NULL, FALSE);
        gui_flash(ok ? "Forgotten" : "The file with the passwords could not be changed");
    }
    FreeVec(t);
}
