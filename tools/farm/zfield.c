/* zfield - test helper: text fields of every kind in one program, for ZorroClip. "zfield" opens them; then
 * "zfield A 3" makes the third active, "zfield D" prints what is in each, "zfield Q" ends it */
#include <exec/memory.h>
#include <dos/dos.h>
#include <intuition/intuition.h>
#include <intuition/sghooks.h>
#include <intuition/gadgetclass.h>
#include <libraries/gadtools.h>
#include <classes/window.h>
#include <gadgets/layout.h>
#include <gadgets/string.h>
#include <gadgets/integer.h>
#include <gadgets/texteditor.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/gadtools.h>
#include <proto/window.h>
#include <proto/layout.h>
#include <proto/string.h>
#include <proto/integer.h>
#include <proto/texteditor.h>
#include <reaction/reaction_macros.h>
#include <clib/alib_protos.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
struct Library *TextFieldBase;
struct Cmd { struct Message m; char what; int n; char out[1200]; };
/* only letters, and all of them large: a field that looks at every key */
static ULONG caps(register struct Hook *h __asm("a0"), register struct SGWork *w __asm("a2"), register ULONG *c __asm("a1"))
{
    if (*c != SGH_KEY) return 0;
    if (w->EditOp == EO_INSERTCHAR) {
        UBYTE k = w->WorkBuffer[w->BufferPos - 1];
        if (k >= 'a' && k <= 'z') w->WorkBuffer[w->BufferPos - 1] = k - 32;
        else if (k < 'A' || k > 'Z') w->Actions = SGA_BEEP;
    }
    return ~0UL;
}
static struct Hook ch = { { NULL, NULL }, (ULONG (*)())caps, NULL, NULL };
static struct TextAttr topaz = { (STRPTR)"topaz.font", 8, 0, 0 };
int main(int argc, char **argv)
{
    struct MsgPort *p, *r = CreateMsgPort();
    static struct Cmd cmd;
    if (argc > 1) {
        cmd.m.mn_ReplyPort = r; cmd.m.mn_Length = sizeof(cmd); cmd.what = argv[1][0]; cmd.n = argc > 2 ? atoi(argv[2]) : 0;
        Forbid(); if ((p = FindPort((STRPTR)"ZFIELD"))) PutMsg(p, &cmd.m); Permit();
        if (!p) { printf("no zfield\n"); return 10; }
        WaitPort(r); printf("%s", cmd.out); return 0;
    }
    p = CreatePort((STRPTR)"ZFIELD", 0);
    TextFieldBase = OpenLibrary((STRPTR)"gadgets/texteditor.gadget", 44);
    {
        struct Screen *s = LockPubScreen(NULL);
        APTR vi = GetVisualInfo(s, TAG_DONE);
        struct Gadget *gl = NULL, *g = CreateContext(&gl), *f[4];
        struct NewGadget ng;
        struct Window *w, *rw = NULL;
        Object *wo, *lay, *o[6];
        BOOL done = FALSE, on = FALSE;
        static int picks[3];
        static struct NewMenu nm[] = { { NM_TITLE, "Edit" }, { NM_ITEM, "Copy", "C" }, { NM_ITEM, "Cut", "X" }, { NM_ITEM, "Paste", "V" }, { NM_END } };
        struct Menu *menu = CreateMenus(nm, TAG_DONE);
        LayoutMenus(menu, vi, TAG_DONE);
        memset(&ng, 0, sizeof(ng)); ng.ng_VisualInfo = vi; ng.ng_TextAttr = &topaz; ng.ng_LeftEdge = 20; ng.ng_Width = 260; ng.ng_Height = 14;
        ng.ng_TopEdge = 30;  f[1] = g = CreateGadget(STRING_KIND, g, &ng, GTST_String, (ULONG)"first", GTST_MaxChars, 20, TAG_DONE);
        ng.ng_TopEdge = 50;  f[2] = g = CreateGadget(INTEGER_KIND, g, &ng, GTIN_Number, 123, GTIN_MaxChars, 8, TAG_DONE);
        ng.ng_TopEdge = 70;  f[3] = g = CreateGadget(STRING_KIND, g, &ng, GTST_String, (ULONG)"CAPS", GTST_MaxChars, 10, GTST_EditHook, (ULONG)&ch, TAG_DONE);
        w = OpenWindowTags(NULL, WA_Left, 40, WA_Top, 80, WA_Width, 300, WA_Height, 110, WA_Title, (ULONG)"GadTools fields", WA_Gadgets, (ULONG)gl,
            WA_IDCMP, IDCMP_GADGETUP | IDCMP_MENUPICK, WA_DragBar, TRUE, WA_Activate, TRUE, TAG_DONE);
        GT_RefreshWindow(w, NULL);
        o[5] = NULL;
        wo = WindowObject, WA_Title, (ULONG)"ReAction fields", WA_Left, 400, WA_Top, 80, WA_Width, 400, WA_Height, 260, WA_DragBar, TRUE, WA_IDCMP, IDCMP_GADGETUP,
            WINDOW_ParentGroup, lay = VLayoutObject, LAYOUT_SpaceOuter, TRUE,
                LAYOUT_AddChild, o[0] = StringObject, GA_ID, 1, GA_RelVerify, TRUE, STRINGA_TextVal, (ULONG)"react", STRINGA_MaxChars, 20, End, CHILD_WeightedHeight, 0,
                LAYOUT_AddChild, o[1] = StringObject, GA_ID, 2, GA_RelVerify, TRUE, STRINGA_TextVal, (ULONG)"hidden", STRINGA_MaxChars, 20, STRINGA_HookType, SHK_PASSWORD, End, CHILD_WeightedHeight, 0,
                LAYOUT_AddChild, o[2] = IntegerObject, GA_ID, 3, GA_RelVerify, TRUE, INTEGER_Number, 45, INTEGER_MaxChars, 6, INTEGER_Minimum, 0, INTEGER_Maximum, 99999, End, CHILD_WeightedHeight, 0,
                LAYOUT_AddChild, o[3] = StringObject, GA_ID, 4, GA_RelVerify, TRUE, STRINGA_TextVal, (ULONG)"10.0", STRINGA_MaxChars, 16, STRINGA_HookType, SHK_IPADDRESS, End, CHILD_WeightedHeight, 0,
                TextFieldBase ? LAYOUT_AddChild : TAG_IGNORE, o[4] = TextFieldBase ? NewObject(TEXTEDITOR_GetClass(), NULL, GA_ID, 5, GA_RelVerify, TRUE, GA_TEXTEDITOR_Contents, (ULONG)"one\ntwo\n", TAG_DONE) : NULL,
            End, End;
        if (wo) rw = RA_OpenWindow(wo);
        while (!done) {
            ULONG sig = 0; struct IntuiMessage *im; struct Cmd *c; UWORD code;
            if (wo) GetAttr(WINDOW_SigMask, wo, &sig);
            Wait(sig | 1L << p->mp_SigBit | 1L << w->UserPort->mp_SigBit);
            while ((im = GT_GetIMsg(w->UserPort))) {
                if (im->Class == IDCMP_MENUPICK && im->Code != MENUNULL && ITEMNUM(im->Code) < 3) picks[ITEMNUM(im->Code)]++;
                GT_ReplyIMsg(im);
            }
            if (rw) while (RA_HandleInput(wo, &code) != WMHI_LASTMSG) ;
            while ((c = (struct Cmd *)GetMsg(p))) {
                c->out[0] = 0;
                if (c->what == 'Q') done = TRUE;
                if (c->what == 'M') { if (on) ClearMenuStrip(w); else SetMenuStrip(w, menu); on = !on; picks[0] = picks[1] = picks[2] = 0; }
                if (c->what == 'N') sprintf(c->out, "%ld %ld %ld\n", (long)picks[0], (long)picks[1], (long)picks[2]);
                if (c->what == 'A' && c->n < 4) { ActivateWindow(w); Delay(5); sprintf(c->out, "%d\n", ActivateGadget(f[c->n], w, NULL)); }
                else if (c->what == 'A' && rw) { ActivateWindow(rw); Delay(5); ActivateLayoutGadget((struct Gadget *)lay, rw, NULL, (ULONG)o[c->n - 4]); }
                if (c->what == 'D') {
                    char *a = "", *b = "", *d = "", *t = NULL; LONG n = 0;
                    if (rw) { GetAttr(STRINGA_TextVal, o[0], (ULONG *)&a); GetAttr(STRINGA_TextVal, o[1], (ULONG *)&b); GetAttr(INTEGER_Number, o[2], (ULONG *)&n); GetAttr(STRINGA_TextVal, o[3], (ULONG *)&d);
                        if (o[4]) t = (char *)DoGadgetMethod((struct Gadget *)o[4], rw, NULL, GM_TEXTEDITOR_ExportText, NULL); }
                    sprintf(c->out, "%s|%ld|%s|%s|%s|%ld|%s|%.600s", ((struct StringInfo *)f[1]->SpecialInfo)->Buffer, (long)((struct StringInfo *)f[2]->SpecialInfo)->LongInt,
                        ((struct StringInfo *)f[3]->SpecialInfo)->Buffer, a, b, (long)n, d, t ? t : "-");
                    if (t) FreeVec(t);
                }
                ReplyMsg(&c->m);
            }
        }
        if (wo) DisposeObject(wo);
        ClearMenuStrip(w); CloseWindow(w); FreeMenus(menu); FreeGadgets(gl); FreeVisualInfo(vi); UnlockPubScreen(NULL, s);
    }
    if (TextFieldBase) CloseLibrary(TextFieldBase);
    DeletePort(p); DeleteMsgPort(r);
    return 0;
}
