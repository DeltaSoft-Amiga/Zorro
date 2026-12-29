/*
 * ZorroClip - the clipboard on Ctrl+C, Ctrl+X, Ctrl+V (and Ctrl+A) in the text fields of all programs
 *
 * A commodity without a window: Exchange turns it off and on and ends it, a second start ends it too.
 * Zorro starts it with KEEP (one that runs already stays) and ends it with QUIT.
 * There are three kinds of fields on AmigaOS 3:
 *
 *  - string.gadget (ReAction). Its class is one for all programs, so our dispatcher stands before its own and takes
 *    these keys, on the right Amiga key as well: string.gadget 47 writes behind its buffers when it pastes more
 *    than the field holds, that of 3.9 cannot cut. A password is never copied.
 *  - texteditor.gadget. It has C, X and V on the right Amiga key: it gets Ctrl as that. A is ours.
 *  - Intuition's own string gadgets (GadTools, most requesters), by the global edit hook. Nothing can be marked in
 *    them: C and X take the whole line. A field with a hook of its own (it may hide a password, or check every
 *    letter) gets the clipboard as typed keys.
 *
 * Not touched: a Shell, where Ctrl+C stops the program, and MUI, which has settings for these keys.
 *
 * All of that runs in input.device, which must not wait for the clipboard. So the first line of the clipboard is
 * always here in memory (the clipboard tells when it changes), and what is copied is written by the main program.
 */
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <intuition/classes.h>
#include <intuition/gadgetclass.h>
#include <intuition/cghooks.h>
#include <intuition/sghooks.h>
#include <devices/inputevent.h>
#include <devices/clipboard.h>
#include <libraries/iffparse.h>
#include <libraries/commodities.h>
#include <gadgets/string.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/keymap.h>
#include <proto/string.h>
#include <proto/texteditor.h>
#include <proto/iffparse.h>
#include <proto/utility.h>
#include <proto/commodities.h>
#include <clib/alib_protos.h>
#include <string.h>

static const char ver[] __attribute__((used)) = "$VER: ZorroClip 1.0 (28.12.2026)";

struct Library *IFFParseBase, *CxBase, *KeymapBase, *StringBase, *TextFieldBase;
#include "../cliptext.h"

#define LINE    2048
#define ALTS    (IEQUALIFIER_LALT | IEQUALIFIER_RALT)

static struct Task *me;
static BYTE changesig = -1, worksig = -1;
static volatile BOOL on = TRUE;

/* the two texts, under Forbid(): what the clipboard has, and what was copied and is not written yet */
static char have[LINE], copied[LINE];
static volatile LONG nhave, ncopied;
static char keys[256];                  /* to be typed */
static volatile LONG nkeys;

/* ------------------------------------------------------------------ */
/* string.gadget                                                       */

/* what string.gadget does not tell about a field later on */
static struct Field { Object *o; UWORD max; UBYTE hook, number; } field[400];
static UWORD nfield;                    /* the slots used so far */

static Class *scl, *tcl;                /* string.gadget's, texteditor's */
static Dispatch sorig, torig;
static volatile LONG inside;            /* calls that are in our dispatchers */
#define ENTER() __asm volatile("addq.l #1,%0" : "+m" (inside))
#define LEAVE() __asm volatile("subq.l #1,%0" : "+m" (inside))

static struct Field *field_of(Object *o)
{
    int i;
    for (i = 0; i < nfield; i++)
        if (field[i].o == o)
            return &field[i];
    return NULL;
}

static void field_new(Object *o, struct TagItem *t)
{
    struct Field *f;
    Forbid();
    if (!(f = field_of(o)) && !(f = field_of(NULL)) && nfield < sizeof(field) / sizeof(field[0]))
        f = &field[nfield++];
    if (f) {
        f->o = o;
        f->max = GetTagData(STRINGA_MaxChars, 128, t);
        f->hook = GetTagData(STRINGA_HookType, SHK_CUSTOM, t);
        f->number = FindTagItem(STRINGA_LongVal, t) != NULL;
    }
    Permit();
}

/* the line of the clipboard as this field may have it */
static LONG fitting(struct Field *f, char *out)
{
    const char *ok = f->number ? "0123456789-" : NULL;
    LONG i, n = 0;
    switch (f->hook) {
    case SHK_HOTKEY:      return 0;
    case SHK_IPADDRESS:   ok = "0123456789."; break;
    case SHK_FLOAT:       ok = "0123456789.+-eE"; break;
    case SHK_HEXIDECIMAL: ok = "0123456789abcdefABCDEF"; break;
    case SHK_AMOUNT:      ok = "0123456789.,-"; break;
    }
    Forbid();
    for (i = 0; i < nhave; i++) {
        char c = have[i];
        if (ok && !strchr(ok, c))
            continue;
        out[n++] = f->hook == SHK_UPPERCASE ? ToUpper(c) : c;
    }
    Permit();
    return n;
}

/* a text for the field that is active, as if it were typed */
static void type_it(const char *s, LONG n)
{
    Forbid();
    nkeys = n > sizeof(keys) ? sizeof(keys) : n;
    CopyMem((APTR)s, keys, nkeys);
    Permit();
    Signal(me, 1L << worksig);
}

static BOOL copy_out(Object *o)
{
    LONG n;
    Forbid();
    if ((n = field_copy(o, copied, LINE))) {
        ncopied = n;
        CopyMem(copied, have, n);       /* Ctrl+V may come before it is written */
        nhave = n;
    }
    Permit();
    if (n)
        Signal(me, 1L << worksig);
    return n > 0;
}

/* a key with Ctrl or the right Amiga key: its letter, or 0 */
static UBYTE our_key(struct InputEvent *ie, BOOL *native)
{
    UWORD q;
    if (!on || !ie || ie->ie_Class != IECLASS_RAWKEY || ie->ie_Code >= 0x40)
        return 0;
    q = ie->ie_Qualifier;
    if ((q & (ALTS | IEQUALIFIER_LCOMMAND)) || !(q & IEQUALIFIER_CONTROL) == !(q & IEQUALIFIER_RCOMMAND))
        return 0;
    return clip_key(ie, native);
}

static ULONG as_amiga(Dispatch d, Class *cl, Object *o, struct gpInput *in)
{
    struct gpInput my = *in;
    struct InputEvent k = *in->gpi_IEvent;
    k.ie_Qualifier = (k.ie_Qualifier & ~IEQUALIFIER_CONTROL) | IEQUALIFIER_RCOMMAND;
    my.gpi_IEvent = &k;
    return d(cl, o, (Msg)&my);
}

/* the key done, or 0: string.gadget's own work */
static BOOL field_key(Class *cl, Object *o, struct gpInput *in, ULONG *r)
{
    BOOL native = FALSE;
    UBYTE c = our_key(in->gpi_IEvent, &native);
    struct Field *f;
    *r = GMR_MEACTIVE;
    if (c != 'a' && c != 'c' && c != 'x' && c != 'v')
        return FALSE;
    if (!(f = field_of(o))) {           /* older than we are: how long may its text be? */
        if (c == 'v' || !native || !(in->gpi_IEvent->ie_Qualifier & IEQUALIFIER_CONTROL))
            return FALSE;
        *r = as_amiga(sorig, cl, o, in);
        return TRUE;
    }
    switch (c) {
    case 'a':
        field_mark_all(cl, o, in->gpi_GInfo, sorig);
        break;
    case 'c':
    case 'x':
        if (f->hook != SHK_PASSWORD && copy_out(o) && c == 'x')
            field_replace(cl, o, in->gpi_GInfo, sorig, "", 0, f->max);
        break;
    case 'v': {
        char *t = AllocVec(LINE, MEMF_ANY);
        LONG n;
        if (t) {
            if ((n = fitting(f, t)) > 0 && f->number)
                type_it(t, n);          /* integer.gadget wants to see every digit */
            else if (n > 0)
                field_replace(cl, o, in->gpi_GInfo, sorig, t, n, f->max);
            memset(t, 0, LINE);         /* it may be a password */
            FreeVec(t);
        }
        break; }
    }
    return TRUE;
}

static ULONG string_dispatch(register Class *cl __asm("a0"), register Object *o __asm("a2"), register Msg msg __asm("a1"))
{
    ULONG r;
    ENTER();
    switch (msg->MethodID) {
    case OM_NEW:
        if ((r = sorig(cl, o, msg)))
            field_new((Object *)r, ((struct opSet *)msg)->ops_AttrList);
        break;
    case OM_DISPOSE: {
        struct Field *f;
        Forbid();
        if ((f = field_of(o)))
            f->o = NULL;
        Permit();
        r = sorig(cl, o, msg);
        break; }
    case GM_HANDLEINPUT:
        if (field_key(cl, o, (struct gpInput *)msg, &r))
            break;
        /* fall through */
    default:
        r = sorig(cl, o, msg);
    }
    LEAVE();
    return r;
}

static ULONG text_dispatch(register Class *cl __asm("a0"), register Object *o __asm("a2"), register Msg msg __asm("a1"))
{
    struct gpInput *in = (struct gpInput *)msg;
    ULONG r = GMR_MEACTIVE;
    BOOL native = FALSE;
    UBYTE c = 0;
    ENTER();
    if (msg->MethodID == GM_HANDLEINPUT) {
        c = our_key(in->gpi_IEvent, &native);
        if (c && !(in->gpi_IEvent->ie_Qualifier & IEQUALIFIER_CONTROL) && native)
            c = 0;                      /* its own already */
    }
    if (c == 'a') {                     /* that it has on no key */
        struct GP_TEXTEDITOR_MarkText m = { GM_TEXTEDITOR_MarkText, NULL, 0, 0, 0, 0 };
        ULONG lines = 0;
        GetAttr(GA_TEXTEDITOR_Prop_Entries, o, &lines);
        m.GInfo = in->gpi_GInfo;
        m.stop_crsr_y = lines;
        torig(cl, o, (Msg)&m);
    } else if (c == 'c' || c == 'x' || c == 'v') {
        if (native)
            r = as_amiga(torig, cl, o, in);
        else {                          /* it asks the keymap, and that has no such letter */
            struct GP_TEXTEDITOR_ARexxCmd m = { GM_TEXTEDITOR_ARexxCmd, NULL, NULL };
            m.GInfo = in->gpi_GInfo;
            m.command = (STRPTR)(c == 'c' ? "COPY" : c == 'x' ? "CUT" : "PASTE");
            torig(cl, o, (Msg)&m);
        }
    } else
        r = torig(cl, o, msg);
    LEAVE();
    return r;
}

/* before the class's own dispatcher */
static Dispatch stand_before(Class *cl, Dispatch d)
{
    Dispatch was;
    Forbid();
    was = (Dispatch)cl->cl_Dispatcher.h_Entry;
    cl->cl_Dispatcher.h_Entry = (ULONG (*)())d;
    Permit();
    return was;
}

/* ------------------------------------------------------------------ */
/* Intuition's string gadgets                                          */

static struct Hook *oldhook;

static ULONG old_hook(struct SGWork *sgw, ULONG *cmd)
{
    return CallHookPkt(oldhook, sgw, cmd);
}

static ULONG edit_hook(register struct Hook *h __asm("a0"), register struct SGWork *sgw __asm("a2"),
                       register ULONG *cmd __asm("a1"))
{
    BOOL native, own, hidden;
    struct StringInfo *si = sgw->StringInfo;
    struct StringExtend *x = si->Extension;
    LONG n, at, room;
    UBYTE c;
    ULONG r = ~0UL;

    (void)h;
    ENTER();
    /* the right Amiga key stays as it was: X deletes the line, and C and V may be in the program's menu */
    if (*cmd != SGH_KEY || !(c = our_key(sgw->IEvent, &native)) || !(sgw->IEvent->ie_Qualifier & IEQUALIFIER_CONTROL) ||
        (c != 'c' && c != 'x' && c != 'v')) {
        r = old_hook(sgw, cmd);
        LEAVE();
        return r;
    }
    if (!((sgw->Gadget->Flags & GFLG_STRINGEXTEND) || (sgw->Gadget->Activation & GACT_STRINGEXTEND) || (sgw->Gadget->GadgetType & GTYP_GTYPEMASK) == GTYP_CUSTOMGADGET))
        x = NULL;
    own = x && x->EditHook;
    hidden = x && x->ActivePens[0] == x->ActivePens[1];         /* letters nobody can see: a password */
    n = si->NumChars;
    sgw->Actions = 0;
    sgw->EditOp = EO_NOOP;
    sgw->Code = 0;
    if (c == 'v') {
        if (own) {
            Forbid();
            type_it(have, nhave);
            Permit();
        } else if (!(sgw->Modes & SGM_FIXEDFIELD)) {
            char *w = (char *)sgw->WorkBuffer;
            LONG i, k = 0;
            at = sgw->BufferPos;
            room = si->MaxChars - 1 - n;
            Forbid();
            for (i = 0; i < nhave && k < room; i++)     /* how many go in */
                if (!(sgw->Modes & SGM_LONGINT) || (have[i] >= '0' && have[i] <= '9') || (have[i] == '-' && !at && !k))
                    k++;
            if (i < nhave && !(sgw->Modes & SGM_LONGINT))       /* not half a letter of UTF-8 */
                while (k > 0 && ((UBYTE)have[k] & 0xC0) == 0x80) k--;
            if (k > 0) {
                LONG j = 0;
                memmove(w + at + k, w + at, n - at + 1);
                for (i = 0; j < k; i++)
                    if (!(sgw->Modes & SGM_LONGINT) || (have[i] >= '0' && have[i] <= '9') || (have[i] == '-' && !at && !j))
                        w[at + j++] = have[i];
            }
            Permit();
            if (k > 0) {
                sgw->NumChars = n + k;
                sgw->BufferPos = at + k;
                sgw->EditOp = EO_BIGCHANGE;
                sgw->Actions = SGA_USE | SGA_REDISPLAY;
            }
        }
    } else if (n > 0 && !hidden) {
        LONG k = n > LINE ? LINE : n;
        Forbid();
        CopyMem(si->Buffer, copied, k);
        CopyMem(copied, have, k);
        ncopied = nhave = k;
        Permit();
        Signal(me, 1L << worksig);
        if (c == 'x' && !own && !(sgw->Modes & SGM_FIXEDFIELD)) {
            sgw->WorkBuffer[0] = 0;
            sgw->NumChars = sgw->BufferPos = 0;
            sgw->EditOp = EO_CLEAR;
            sgw->Actions = SGA_USE | SGA_REDISPLAY;
        }
    }
    if ((sgw->Actions & SGA_USE) && (sgw->Modes & SGM_LONGINT)) {
        LONG v = 0;
        StrToLong(sgw->WorkBuffer, &v);
        sgw->LongInt = v;
    }
    LEAVE();
    return r;
}

static struct Hook edithook = { { NULL, NULL }, (ULONG (*)())edit_hook, NULL, NULL };

/* ------------------------------------------------------------------ */
/* the main program                                                    */

/* the line as keys, for the field that is active */
static void type_line(void)
{
    static char line[256];
    struct InputEvent *ie, *first = NULL;
    LONG n, i;
    Forbid();
    n = nkeys;
    CopyMem(keys, line, n);
    nkeys = 0;
    memset(keys, 0, sizeof(keys));
    Permit();
    for (i = 0; i < n; i++) {           /* the last one first; what the keymap has no key for is left out */
        UBYTE key[8];
        LONG k = MapANSI((STRPTR)&line[n - 1 - i], 1, (STRPTR)key, 4, NULL);
        while (k-- > 0)
            if ((ie = AllocMem(sizeof(*ie), MEMF_PUBLIC | MEMF_CLEAR))) {
                ie->ie_Class = IECLASS_RAWKEY;
                ie->ie_Code = key[k * 2];
                ie->ie_Qualifier = key[k * 2 + 1];
                if (k > 0) {            /* a dead key before it */
                    ie->ie_Prev1DownCode = key[k * 2 - 2];
                    ie->ie_Prev1DownQual = key[k * 2 - 1];
                }
                ie->ie_NextEvent = first;
                first = ie;
            }
    }
    memset(line, 0, sizeof(line));
    if (first)
        AddIEvents(first);
    while ((ie = first)) {
        first = ie->ie_NextEvent;
        FreeMem(ie, sizeof(*ie));
    }
}

static void read_clip(void)
{
    static char line[LINE];
    LONG n = clip_line(line, LINE);
    Forbid();
    if (!ncopied) {                     /* else ours is newer */
        CopyMem(line, have, n);
        nhave = n;
    }
    Permit();
    memset(line, 0, sizeof(line));
}

static void write_clip(void)
{
    static char line[LINE];
    LONG n;
    Forbid();
    if ((n = ncopied))
        CopyMem(copied, line, n);
    ncopied = 0;
    Permit();
    if (n)
        text_to_clipboard(line, n);
}

/* in the program that writes to the clipboard */
static ULONG changed(register struct Hook *h __asm("a0"), register APTR unit __asm("a2"), register APTR msg __asm("a1"))
{
    (void)h; (void)unit; (void)msg;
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

/* every place that calls us given back; FALSE: another program stands before us now, so we must stay */
static BOOL leave(BOOL hooked)
{
    BOOL ok = TRUE;
    Forbid();
    if ((scl && scl->cl_Dispatcher.h_Entry != (ULONG (*)())string_dispatch) ||
        (tcl && tcl->cl_Dispatcher.h_Entry != (ULONG (*)())text_dispatch))
        ok = FALSE;
    else if (hooked) {
        struct Hook *now = SetEditHook(oldhook);
        if (now != &edithook) {
            SetEditHook(now);
            ok = FALSE;
        }
    }
    if (ok) {
        if (scl) scl->cl_Dispatcher.h_Entry = (ULONG (*)())sorig;
        if (tcl) tcl->cl_Dispatcher.h_Entry = (ULONG (*)())torig;
    }
    Permit();
    if (ok) {
        while (inside)
            Delay(2);
        Delay(5);                       /* the last instructions after LEAVE() */
    }
    return ok;
}

int main(int argc, char **argv)
{
    struct NewBroker nb = { NB_VERSION, (STRPTR)"ZorroClip", (STRPTR)"ZorroClip 1.0 (DeltaSoft-Amiga)",
                            (STRPTR)"Ctrl+C, X, V in all text fields", NBU_UNIQUE | NBU_NOTIFY, 0, 0, NULL, 0 };
    struct MsgPort *port = NULL, *cport = NULL;
    struct IOClipReq *io = NULL;
    CxObj *broker = NULL;
    BOOL clip = FALSE, hooked = FALSE, done = FALSE, keep, quit;
    int rc = 20;

    keep = argc > 1 && !Stricmp((STRPTR)argv[1], (STRPTR)"KEEP");
    quit = argc > 1 && !Stricmp((STRPTR)argv[1], (STRPTR)"QUIT");
    if (keep)
        nb.nb_Unique = NBU_UNIQUE;      /* and the other one hears nothing of it */
    me = FindTask(NULL);
    ((struct Process *)me)->pr_WindowPtr = (APTR)-1;
    CxBase = OpenLibrary((STRPTR)"commodities.library", 37);
    IFFParseBase = OpenLibrary((STRPTR)"iffparse.library", 39);
    KeymapBase = OpenLibrary((STRPTR)"keymap.library", 37);
    port = CreateMsgPort();
    cport = CreateMsgPort();
    changesig = AllocSignal(-1);
    worksig = AllocSignal(-1);
    if (!CxBase || !IFFParseBase || !KeymapBase || !port || !cport || changesig < 0 || worksig < 0)
        goto out;
    nb.nb_Port = port;
    if (!(broker = CxBroker(&nb, NULL))) {      /* it runs already, and ends now */
        rc = 0;
        goto out;
    }
    if (quit) {                         /* there was none */
        rc = 0;
        goto out;
    }
    if (!(io = (struct IOClipReq *)CreateIORequest(cport, sizeof(*io))) ||
        OpenDevice((STRPTR)"clipboard.device", PRIMARY_CLIP, (struct IORequest *)io, 0))
        goto out;
    clip = TRUE;
    tell_changes(io, TRUE);
    read_clip();

    if ((StringBase = OpenLibrary((STRPTR)"gadgets/string.gadget", 44)) && (scl = STRING_GetClass()))
        sorig = stand_before(scl, string_dispatch);
    if ((TextFieldBase = OpenLibrary((STRPTR)"gadgets/texteditor.gadget", 44)) && (tcl = TEXTEDITOR_GetClass()))
        torig = stand_before(tcl, text_dispatch);
    Forbid();
    oldhook = SetEditHook(&edithook);
    Permit();
    hooked = TRUE;
    ActivateCxObj(broker, TRUE);
    rc = 0;

    while (!done) {
        CxMsg *m;
        ULONG got = Wait(SIGBREAKF_CTRL_C | 1L << port->mp_SigBit | 1L << changesig | 1L << worksig);
        if (got & (1L << worksig)) {
            write_clip();
            if (nkeys)
                type_line();
        }
        if (got & (1L << changesig))
            read_clip();
        if (got & SIGBREAKF_CTRL_C)
            done = TRUE;
        while ((m = (CxMsg *)GetMsg(port))) {
            ULONG t = CxMsgType(m), id = CxMsgID(m);
            ReplyMsg((struct Message *)m);
            if (t == CXM_COMMAND)
                switch (id) {
                case CXCMD_DISABLE: on = FALSE; ActivateCxObj(broker, FALSE); break;
                case CXCMD_ENABLE:  on = TRUE;  ActivateCxObj(broker, TRUE); break;
                case CXCMD_KILL:
                case CXCMD_UNIQUE:  done = TRUE; break;
                }
        }
        if (done && !leave(hooked)) {   /* stay, and do nothing */
            done = on = FALSE;
            ActivateCxObj(broker, FALSE);
        }
    }
    write_clip();
out:
    if (broker) {
        struct Message *m;
        DeleteCxObjAll(broker);
        while ((m = GetMsg(port)))
            ReplyMsg(m);
    }
    if (clip) {
        tell_changes(io, FALSE);
        CloseDevice((struct IORequest *)io);
    }
    if (io) DeleteIORequest((struct IORequest *)io);
    if (TextFieldBase) CloseLibrary(TextFieldBase);
    if (StringBase) CloseLibrary(StringBase);
    if (worksig >= 0) FreeSignal(worksig);
    if (changesig >= 0) FreeSignal(changesig);
    if (cport) DeleteMsgPort(cport);
    if (port) DeleteMsgPort(port);
    if (KeymapBase) CloseLibrary(KeymapBase);
    if (IFFParseBase) CloseLibrary(IFFParseBase);
    if (CxBase) CloseLibrary(CxBase);
    return rc;
}
