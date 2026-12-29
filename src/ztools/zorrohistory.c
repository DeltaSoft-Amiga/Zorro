/*
 * ZorroHistory - the last texts of the clipboard. Right Amiga+Shift+V shows them; Return or a double-click puts one
 * into the program that was active: on the clipboard first, then right Amiga+V for it (ZorroClip has that key).
 * (Not Amiga+Alt: Intuition takes those two for a mouse button.)
 * Opened by the key, our window is not made active: the text field that is stays so, and see_key() takes the arrows,
 * Return, Del and Esc for our list. (Intuition does not tell which field it is, so nobody could make it active again.)
 *
 * ZorroHistory [KEEP|QUIT]. The texts are only in memory, never on a disk: a password may be among them.
 */
#define ZT_NAME "ZorroHistory"
#define ZT_PORT "ZORROHISTORY"
#include "zt.h"
#include <devices/clipboard.h>
#include <devices/input.h>
#include <devices/inputevent.h>
#include <libraries/commodities.h>
#include <libraries/iffparse.h>
#include <intuition/intuitionbase.h>
#include <proto/commodities.h>
#include <proto/iffparse.h>

static const char ver[] __attribute__((used)) = "$VER: ZorroHistory 1.0 (29.12.2026)";
void gui_pasted(void) {}
extern struct Library *IFFParseBase;    /* strfield.c's */

#define MAXTEXTS 50
#define LONGEST  65536                  /* the most of one text */
#define ALLOF    524288                 /* and of all */
typedef struct {
    LONG n;
    BOOL cut;
    char row[104], about[28];
    char t[1];
} Text1;
static Text1 *text[MAXTEXTS];           /* the newest first */
static int ntext;

static struct Task *me;
static BYTE changesig = -1, keysig = -1;
static volatile BOOL on = TRUE;
static struct Window *before;           /* where it goes: the window, and its field */
static struct Window *volatile keywin;
static struct Gadget *volatile keygad, *field;
static volatile BOOL asked;             /* the key was pressed */
static volatile BOOL popped;            /* it is open so */
static volatile UWORD popkey[8], npop;  /* the keys for the list */

/* ------------------------------------------------------------------ */
/* the texts                                                           */

/* Greek and Cyrillic in Latin letters, that every font has (the table of src/utext.c) */
static const char latin[] =
      "? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? A ? E I I ? O ? Y O i A V G D E Z I Th I K L M N X O P R ? S T Y F"
      " Ch Ps O I Y a e i i y a v g d e z i th i k l m n x o p r s s t y f ch ps o i y o y o ? ? ? ? ? ? ? ? ? ? ? ? "
      "? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? Th ? ? ? ? ? ? ? ? ? ? ?"
      " "
      "E Yo Dj G Ye Dz I Yi J Lj Nj C K I U Dz A B V G D E Zh Z I Y K L M N O P R S T U F Kh Ts Ch Sh Shch - Y - E Yu"
      " Ya a b v g d e zh z i y k l m n o p r s t u f kh ts ch sh shch - y - e yu ya e yo dj g ye dz i yi j lj nj c k"
      " i u dz ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? ? G g ? "
      "? ? ? ? ? ? ? ? ? ? ? ? ?";

static const char *in_latin(ULONG c, ULONG *n)
{
    const char *t = latin;
    ULONG i;
    for (i = 0x370; i < c && *t; i++)
        t += strcspn(t, " ") + 1;
    *n = strcspn(t, " ");
    return t;
}

/* a line for the list, in the letters that the system's font has */
static void make_row(Text1 *x)
{
    const UBYTE *s = (UBYTE *)x->t, *e = s + x->n;
    ULONG o = 0, lines = 1;
    BOOL wide = FALSE, gap = TRUE;
    const UBYTE *p;
    for (p = s; p < e; p++)             /* is it UTF-8 all over? */
        if (*p >= 0x80) {
            int more = *p >= 0xC2 && *p < 0xE0 ? 1 : (*p & 0xF0) == 0xE0 ? 2 : *p >= 0xF0 && *p < 0xF5 ? 3 : 0, k;
            for (k = 1; k <= more && p + k < e && (p[k] & 0xC0) == 0x80; k++) ;
            if (!(wide = more && k > more))
                break;
            p += more;
        }
    for (p = s; p < e; p++)
        if (*p == '\n' && p + 1 < e)
            lines++;
    for (p = s; p < e && o < sizeof(x->row) - 8; p++) {
        ULONG c = *p;
        if (c <= 32 || c == 127) {      /* line ends too: one space for all */
            if (!gap) x->row[o++] = ' ';
            gap = TRUE;
            continue;
        }
        gap = FALSE;
        if (wide && c >= 0x80) {
            int more = c < 0xE0 ? 1 : c < 0xF0 ? 2 : 3;
            if (p + more >= e + (more == 0)) break;
            c = more == 1 ? (c & 31) << 6 | (p[1] & 63) : more == 2 ? (c & 15) << 12 | (p[1] & 63) << 6 | (p[2] & 63) : 0x10000;
            p += more;
            if (c >= 0x370 && c < 0x4A0) {
                ULONG k;
                const char *t = in_latin(c, &k);
                memcpy(x->row + o, t, k);       /* (at most four, and there is room for them) */
                o += k;
                continue;
            }
            else if (c == 0x2018 || c == 0x2019) c = '\'';
            else if (c == 0x201C || c == 0x201D) c = '"';
            else if (c == 0x2013 || c == 0x2014) c = '-';
            else if (c > 255) c = '?';
        }
        x->row[o++] = c;
    }
    if (p < e) {
        strcpy(x->row + o, "...");
        o += 3;
    }
    x->row[o] = 0;
    if (lines > 1)
        snprintf(x->about, sizeof(x->about), "%lu lines", (unsigned long)lines);
    else
        snprintf(x->about, sizeof(x->about), "%ld letters", (long)x->n);
}

static void forget(int i)
{
    Text1 *x = text[i];
    memmove(&text[i], &text[i + 1], (ntext - i - 1) * sizeof(text[0]));
    ntext--;
    memset(x, 0, sizeof(Text1) + x->n);
    FreeVec(x);
}

/* the clipboard's text into a buffer; its length */
static LONG read_clip(char *out, LONG room)
{
    struct IFFHandle *iff;
    LONG n = 0;
    if ((iff = AllocIFF())) {
        if ((iff->iff_Stream = (ULONG)OpenClipboard(PRIMARY_CLIP))) {
            InitIFFasClip(iff);
            if (!OpenIFF(iff, IFFF_READ)) {
                if (!StopChunk(iff, MAKE_ID('F','T','X','T'), MAKE_ID('C','H','R','S')))
                    while (n < room && !ParseIFF(iff, IFFPARSE_SCAN)) {
                        LONG k;
                        while (n < room && (k = ReadChunkBytes(iff, out + n, room - n)) > 0)
                            n += k;
                    }
                CloseIFF(iff);
            }
            CloseClipboard((struct ClipboardHandle *)iff->iff_Stream);
        }
        FreeIFF(iff);
    }
    return n;
}

BOOL text_to_clipboard(const char *s, LONG n);          /* strfield.c */

/* TRUE: the list has changed */
static BOOL take_new(void)
{
    char *b = AllocVec(LONGEST, MEMF_ANY);
    Text1 *x;
    LONG n, i;
    ULONG all = 0;
    BOOL some = FALSE;
    if (!b)
        return FALSE;
    n = read_clip(b, LONGEST);
    for (i = 0; i < n && !some; i++)
        some = (UBYTE)b[i] > 32;
    if (some && !(ntext && text[0]->n == n && !memcmp(text[0]->t, b, n)) &&
        (x = AllocVec(sizeof(Text1) + n, MEMF_CLEAR))) {
        x->n = n;
        x->cut = n == LONGEST;
        memcpy(x->t, b, n);
        make_row(x);
        for (i = 0; i < ntext; i++)     /* it was there before: to the top */
            if (text[i]->n == n && !memcmp(text[i]->t, b, n)) {
                forget(i);
                break;
            }
        if (ntext == MAXTEXTS)
            forget(ntext - 1);
        memmove(&text[1], &text[0], ntext * sizeof(text[0]));
        text[0] = x;
        ntext++;
        for (i = 0; i < ntext; i++)
            all += text[i]->n;
        while (ntext > 1 && all > ALLOF) {
            all -= text[ntext - 1]->n;
            forget(ntext - 1);
        }
    } else
        some = FALSE;
    memset(b, 0, n);
    FreeVec(b);
    return some;
}

/* in the program that writes to the clipboard */
static ULONG changed(register struct Hook *h __asm("a0"), register APTR unit __asm("a2"), register APTR m __asm("a1"))
{
    (void)h; (void)unit; (void)m;
    Signal(me, 1L << changesig);
    return 0;
}
static struct Hook changehook = { { NULL, NULL }, (ULONG (*)())changed, NULL, NULL };

static void tell_changes(struct IOClipReq *io, BOOL yes)
{
    io->io_Command = CBD_CHANGEHOOK;
    io->io_Data = (STRPTR)&changehook;
    io->io_Length = yes ? 1 : 0;
    DoIO((struct IORequest *)io);
}

/* ------------------------------------------------------------------ */
/* the window                                                          */

enum { G_LIST = 1, G_USE, G_DELETE, G_CLEAR, G_QUIT, G_START, G_LAST };
static struct Gadget *gad[G_LAST];
static struct List list;
static struct ColumnInfo cols[] = { { 80, (STRPTR)"Text", 0 }, { 20, (STRPTR)"", 0 }, { -1, NULL, 0 } };
static struct HintInfo hints[] = {
    { G_LIST, -1, (STRPTR)"What was copied, the newest first. A double-click, or Return, uses it", 0 },
    { G_USE, -1, (STRPTR)"Puts it on the clipboard again", 0 },
    { G_DELETE, -1, (STRPTR)"Forgets this text", 0 },
    { G_CLEAR, -1, (STRPTR)"Forgets all of them", 0 },
    { G_QUIT, -1, (STRPTR)"Ends ZorroHistory. The close gadget only hides it", 0 },
    { -1, -1, NULL, 0 }
};

static void fill_list(int pick)
{
    int i;
    if (win)
        SetGadgetAttrs(gad[G_LIST], w, NULL, LISTBROWSER_Labels, ~0UL, TAG_DONE);
    FreeListBrowserList(&list);
    NewList(&list);
    if (!win)
        return;
    for (i = 0; i < ntext; i++) {
        struct Node *n = AllocListBrowserNode(2, LBNA_Column, 0, LBNCA_CopyText, TRUE, LBNCA_Text, (ULONG)text[i]->row,
                             LBNA_Column, 1, LBNCA_CopyText, TRUE, LBNCA_Text, (ULONG)text[i]->about, LBNCA_Justification, LCJ_RIGHT, TAG_DONE);
        if (n)
            AddTail(&list, n);
    }
    if (pick >= ntext)
        pick = ntext - 1;
    SetGadgetAttrs(gad[G_LIST], w, NULL, LISTBROWSER_Labels, (ULONG)&list, LISTBROWSER_Selected, pick,
                   LISTBROWSER_MakeVisible, pick < 0 ? 0 : pick, TAG_DONE);
}

static void hide(void)
{
    popped = FALSE;
    npop = 0;
    if (win)
        DisposeObject(win);
    win = NULL;
    w = NULL;
    fill_list(0);
}

static void show(struct Window *from, BOOL quiet)
{
    struct Screen *s;
    if (win) {
        ScreenToFront(w->WScreen);
        WindowToFront(w);
        if (!quiet)
            ActivateWindow(w);
        return;
    }
    before = from;
    if (!(s = LockPubScreen(NULL)))
        return;
    win = WindowObject,
        WA_Title, (ULONG)"ZorroHistory - Clipboard", WA_PubScreen, (ULONG)s,
        WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_CloseGadget, TRUE, WA_SizeGadget, TRUE, WA_Activate, !quiet,
        WA_Width, s->Width < 560 ? s->Width : 540, WA_Height, s->Height < 340 ? s->Height - s->BarHeight - 1 : 320,
        WA_IDCMP, IDCMP_GADGETUP | IDCMP_CLOSEWINDOW | IDCMP_RAWKEY,
        WINDOW_Position, WPOS_CENTERSCREEN, WINDOW_GadgetHelp, TRUE, WINDOW_HintInfo, (ULONG)hints,
        WINDOW_ParentGroup, VLayoutObject, LAYOUT_SpaceOuter, TRUE, LAYOUT_DeferLayout, TRUE,
            LAYOUT_AddChild, gad[G_LIST] = ListBrowserObject, GA_ID, G_LIST, GA_RelVerify, TRUE,
                LISTBROWSER_Labels, (ULONG)&list, LISTBROWSER_ColumnInfo, (ULONG)cols, LISTBROWSER_ShowSelected, TRUE,
                ListBrowserEnd, CHILD_MinHeight, 60,
            LAYOUT_AddChild, gad[G_START] = CheckBoxObject, GA_ID, G_START, GA_RelVerify, TRUE, GA_Selected, autostart(),
                GA_Text, (ULONG)"Start with _Zorro (right Amiga+Shift+V opens this window)", End, CHILD_WeightedHeight, 0,
            LAYOUT_AddChild, HLayoutObject, LAYOUT_EvenSize, TRUE,
                LAYOUT_AddChild, gad[G_USE] = ButtonObject, GA_ID, G_USE, GA_RelVerify, TRUE, GA_Text, (ULONG)"_Use", End,
                LAYOUT_AddChild, gad[G_DELETE] = ButtonObject, GA_ID, G_DELETE, GA_RelVerify, TRUE, GA_Text, (ULONG)"_Delete", End,
                LAYOUT_AddChild, gad[G_CLEAR] = ButtonObject, GA_ID, G_CLEAR, GA_RelVerify, TRUE, GA_Text, (ULONG)"_Clear All...", End,
                LAYOUT_AddChild, gad[G_QUIT] = ButtonObject, GA_ID, G_QUIT, GA_RelVerify, TRUE, GA_Text, (ULONG)"_Quit", End,
            LayoutEnd, CHILD_WeightedHeight, 0,
        LayoutEnd,
    WindowEnd;
    if (win && !(w = RA_OpenWindow(win))) {
        DisposeObject(win);
        win = NULL;
    }
    UnlockPubScreen(NULL, s);
    if (!win)
        DisplayBeep(NULL);
    fill_list(0);
    popped = win && quiet;
}

static struct Gadget *active_in(struct Window *v)
{
    struct Gadget *g;
    for (g = v ? v->FirstGadget : NULL; g; g = g->NextGadget)
        if ((g->Activation & GACT_ACTIVEGADGET) ||
            ((g->GadgetType & GTYP_GTYPEMASK) == GTYP_STRGADGET && (g->Flags & GFLG_SELECTED)))
            break;
    return g;
}

/* right Amiga+V, in the window that was active when ours was opened. lost: it is not any more, ours was clicked */
static void paste(BOOL lost)
{
    struct Gadget *g;
    struct IOStdReq *io;
    struct MsgPort *mp;
    struct Screen *s;
    struct Window *v;
    BOOL there = FALSE;
    int i;
    Forbid();                           /* (no ActivateWindow() of a window that is gone) */
    for (s = IntuitionBase->FirstScreen; s && !there; s = s->NextScreen)
        for (v = s->FirstWindow; v && !there; v = v->NextWindow)
            there = v == before;
    if (there && lost)
        ActivateWindow(before);
    for (g = there ? before->FirstGadget : NULL; g && (g->GadgetType & GTYP_SYSGADGET); g = g->NextGadget) ;
    Permit();
    if (!there || (lost && g && !field))
        return;                         /* it has fields, but which? The user clicks it, and right Amiga+V */
    for (i = 0; i < 25 && IntuitionBase->ActiveWindow != before; i++)
        Delay(2);
    if (IntuitionBase->ActiveWindow != before)
        return;
    if (lost && field) {                /* it went off when our window became active */
        Forbid();
        for (g = before->FirstGadget; g && g != field; g = g->NextGadget) ;
        Permit();
        if (g)
            ActivateGadget(g, before, NULL);
    }
    Delay(10);                          /* ZorroClip reads what we have just written */
    if ((mp = CreateMsgPort())) {
        if ((io = (struct IOStdReq *)CreateIORequest(mp, sizeof(*io)))) {
            if (!OpenDevice((STRPTR)"input.device", 0, (struct IORequest *)io, 0)) {
                for (i = 0; i < 2; i++) {
                    struct InputEvent ie;
                    memset(&ie, 0, sizeof(ie));
                    ie.ie_Class = IECLASS_RAWKEY;
                    ie.ie_Code = 0x34 | (i ? IECODE_UP_PREFIX : 0);
                    ie.ie_Qualifier = IEQUALIFIER_RCOMMAND;
                    io->io_Command = IND_WRITEEVENT;
                    io->io_Data = &ie;
                    io->io_Length = sizeof(ie);
                    DoIO((struct IORequest *)io);
                }
                CloseDevice((struct IORequest *)io);
            }
            DeleteIORequest((struct IORequest *)io);
        }
        DeleteMsgPort(mp);
    }
}

static void use(int i, BOOL into)
{
    BOOL lost = IntuitionBase->ActiveWindow != before;
    if (i < 0 || i >= ntext)
        return;
    if (!text_to_clipboard(text[i]->t, text[i]->n)) {
        request("The clipboard cannot be written.");
        return;
    }
    hide();
    if (into && before)
        paste(lost);
}

/* a key for the list */
static void list_key(UWORD code)
{
    ULONG sel = ~0UL;
    if (!win)
        return;
    GetAttr(LISTBROWSER_Selected, (Object *)gad[G_LIST], &sel);
    if (code == 0x45)
        hide();
    else if (code == 0x44 || code == 0x43)
        use(sel, TRUE);
    else if (code == 0x46 && (LONG)sel >= 0 && (int)sel < ntext) {
        forget(sel);
        fill_list(sel);
    } else if ((code == 0x4C || code == 0x4D) && ntext) {
        int to = (LONG)sel < 0 ? 0 : (int)sel + (code == 0x4D ? 1 : -1);
        to = to < 0 ? 0 : to >= ntext ? ntext - 1 : to;
        SetGadgetAttrs(gad[G_LIST], w, NULL, LISTBROWSER_Selected, to, LISTBROWSER_MakeVisible, to, TAG_DONE);
    }
}

static void see_key(CxMsg *m, CxObj *o)
{
    struct InputEvent *ie = (struct InputEvent *)CxMsgData(m);
    static BOOL eat;
    (void)o;
    static UWORD ate;                   /* a key of the list that is down */
    UWORD c;
    if (!ie || !on || ie->ie_Class != IECLASS_RAWKEY)
        return;
    c = ie->ie_Code & 0x7F;
    if (ate && ie->ie_Code == (ate | IECODE_UP_PREFIX)) {
        ie->ie_Class = IECLASS_NULL;
        ate = 0;
        return;
    }
    if (popped && ie->ie_Code == c && IntuitionBase->ActiveWindow == before &&
        (c == 0x4C || c == 0x4D || c == 0x44 || c == 0x43 || c == 0x45 || c == 0x46) &&
        !(ie->ie_Qualifier & (IEQUALIFIER_CONTROL | IEQUALIFIER_LCOMMAND | IEQUALIFIER_RCOMMAND))) {
        if (npop < 8)
            popkey[npop++] = c;
        ate = c;
        ie->ie_Class = IECLASS_NULL;
        Signal(me, 1L << keysig);
        return;
    }
    if (c != 0x34)
        return;
    if (ie->ie_Code & IECODE_UP_PREFIX) {
        if (eat) ie->ie_Class = IECLASS_NULL;
        eat = FALSE;
        return;
    }
    if (!(ie->ie_Qualifier & IEQUALIFIER_RCOMMAND) || !(ie->ie_Qualifier & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)) ||
        (ie->ie_Qualifier & (IEQUALIFIER_CONTROL | IEQUALIFIER_LCOMMAND | IEQUALIFIER_LALT | IEQUALIFIER_RALT)))
        return;
    if (!(ie->ie_Qualifier & IEQUALIFIER_REPEAT)) {
        keywin = IntuitionBase->ActiveWindow;
        keygad = active_in(keywin);
        asked = TRUE;
        Signal(me, 1L << keysig);
    }
    eat = TRUE;
    ie->ie_Class = IECLASS_NULL;
}

int main(int argc, char **argv)
{
    struct NewBroker nb = { NB_VERSION, (STRPTR)"ZorroHistory", (STRPTR)"ZorroHistory 1.0 (DeltaSoft-Amiga)",
                            (STRPTR)"The last texts of the clipboard", NBU_UNIQUE, COF_SHOW_HIDE, 5, NULL, 0 };
    struct MsgPort *port = NULL, *cport = NULL;
    struct IOClipReq *io = NULL;
    CxObj *broker = NULL, *see;
    BOOL done = FALSE, hidden, clip = FALSE;
    int rc = RETURN_FAIL;

    if (!resident_start(argc, argv, &hidden))
        return RETURN_OK;
    me = FindTask(NULL);
    NewList(&list);
    if (!IFFParseBase)
        IFFParseBase = OpenLibrary((STRPTR)"iffparse.library", 39);
    port = CreateMsgPort();
    cport = CreateMsgPort();
    changesig = AllocSignal(-1);
    keysig = AllocSignal(-1);
    if (!IFFParseBase || !port || !cport || changesig < 0 || keysig < 0)
        goto out;
    if (!(io = (struct IOClipReq *)CreateIORequest(cport, sizeof(*io))) ||
        OpenDevice((STRPTR)"clipboard.device", PRIMARY_CLIP, (struct IORequest *)io, 0))
        goto out;
    clip = TRUE;
    nb.nb_Port = port;
    if (!(broker = CxBroker(&nb, NULL)))
        goto out;
    if ((see = CxCustom(see_key, 0)))
        AttachCxObj(broker, see);
    ActivateCxObj(broker, TRUE);
    tell_changes(io, TRUE);
    take_new();
    rc = RETURN_OK;
    if (!hidden)
        show(NULL, FALSE);

    while (!done) {
        CxMsg *m;
        ULONG wm = 0, got, r;
        UWORD code;
        if (win)
            GetAttr(WINDOW_SigMask, win, &wm);
        got = Wait(SIGBREAKF_CTRL_C | SIGBREAKF_CTRL_F | 1L << port->mp_SigBit | 1L << changesig | 1L << keysig | wm);
        if (got & SIGBREAKF_CTRL_C)
            done = TRUE;
        if ((got & (1L << changesig)) && take_new() && win)
            fill_list(0);
        if (got & (1L << keysig)) {
            UWORD k[8], n, i;
            BOOL open = asked;
            Forbid();
            asked = FALSE;
            for (i = 0; i < npop; i++) k[i] = popkey[i];
            n = npop;
            npop = 0;
            Permit();
            if (open) {
                if (win)
                    hide();             /* the same key again */
                else {
                    field = keygad;
                    show(keywin, keywin != NULL);
                }
            }
            for (i = 0; i < n; i++)
                list_key(k[i]);
        }
        if (got & SIGBREAKF_CTRL_F)
            show(NULL, FALSE);
        while ((m = (CxMsg *)GetMsg(port))) {
            ULONG t = CxMsgType(m), id = CxMsgID(m);
            ReplyMsg((struct Message *)m);
            if (t == CXM_COMMAND)
                switch (id) {
                case CXCMD_DISABLE: on = FALSE; ActivateCxObj(broker, FALSE); break;
                case CXCMD_ENABLE:  on = TRUE;  ActivateCxObj(broker, TRUE); break;
                case CXCMD_APPEAR:  show(NULL, FALSE); break;
                case CXCMD_DISAPPEAR: hide(); break;
                case CXCMD_KILL:    done = TRUE; break;
                }
        }
        while (win && (r = RA_HandleInput(win, &code)) != WMHI_LASTMSG) {
            ULONG sel = ~0UL, ev = 0;
            GetAttr(LISTBROWSER_Selected, (Object *)gad[G_LIST], &sel);
            switch (r & WMHI_CLASSMASK) {
            case WMHI_CLOSEWINDOW: hide(); break;
            case WMHI_RAWKEY: list_key(code); break;
            case WMHI_GADGETUP:
                switch (r & WMHI_GADGETMASK) {
                case G_LIST:
                    GetAttr(LISTBROWSER_RelEvent, (Object *)gad[G_LIST], &ev);
                    if (ev & LBRE_DOUBLECLICK)
                        use(sel, TRUE);
                    break;
                case G_USE: use(sel, FALSE); break;
                case G_DELETE:
                    if ((LONG)sel >= 0 && (int)sel < ntext) {
                        forget(sel);
                        fill_list(sel);
                    }
                    break;
                case G_CLEAR:
                    if (ntext && ask("Forget all these texts?\n(The clipboard itself stays.)", "Forget|Cancel")) {
                        while (ntext)
                            forget(0);
                        fill_list(0);
                    }
                    break;
                case G_START: {
                    ULONG c = 0;
                    GetAttr(GA_Selected, (Object *)gad[G_START], &c);
                    set_autostart(c != 0);
                    break; }
                case G_QUIT: hide(); done = TRUE; break;
                }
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
    while (ntext)
        forget(0);
    if (clip) {
        if (rc == RETURN_OK) tell_changes(io, FALSE);
        CloseDevice((struct IORequest *)io);
    }
    if (io) DeleteIORequest((struct IORequest *)io);
    if (changesig >= 0) FreeSignal(changesig);
    if (keysig >= 0) FreeSignal(keysig);
    if (cport) DeleteMsgPort(cport);
    if (port) DeleteMsgPort(port);
    drop_port();
    return rc;
}
