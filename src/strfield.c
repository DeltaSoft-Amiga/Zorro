/* Zorro - text and the system's clipboard
 *
 * string.gadget has the clipboard on the right Amiga key (C, X, V, and A marks
 * all). Everywhere else in Zorro these four are on Ctrl too, and in a field
 * they typed a control character. So our fields are of a class of our own
 * that hands Ctrl on as the right Amiga key. Copying is string.gadget's, also
 * that a password is never copied. Pasting is ours: string.gadget 47 writes
 * behind its buffers when the text is longer than the field, and puts line
 * ends and control characters into the names.
 *
 * A gadget runs in input.device, which must not wait for the clipboard: the
 * machine stands still. So Ctrl+V only wakes a small process, "Zorro
 * Clipboard". It reads the line, and the gadget takes it at the next event
 * (Intuition sends one ten times a second). */
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <intuition/classes.h>
#include <intuition/gadgetclass.h>
#include <devices/inputevent.h>
#include <devices/clipboard.h>
#include <libraries/iffparse.h>
#include <gadgets/string.h>
#include <proto/exec.h>
#include <dos/dostags.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/keymap.h>
#include <proto/string.h>
#include <proto/iffparse.h>
#include <proto/utility.h>
#include <clib/alib_protos.h>
#include <string.h>
#include <stdio.h>
#include "zorro.h"

#define ALTS    (IEQUALIFIER_LALT | IEQUALIFIER_RALT)

struct Library *IFFParseBase;
static Class *sfclass;

/* what the process reads: one field at a time is active, so one is enough */
#define P_IDLE  0
#define P_ASKED 1                       /* the gadget wants it, the process reads */
#define P_READY 2                       /* the gadget may take it */
static volatile UWORD pstate;
static Object *volatile pfor;           /* whose Ctrl+V; NULL: it is not wanted any more */
static char ptext[ZPATH_MAX];
static LONG plen;
static struct Process *volatile child;
static struct Task *volatile owner;
static volatile BOOL quit;

struct SfInst {
    ULONG max;                          /* STRINGA_MaxChars, with the 0 at the end */
};

/* The first line of the clipboard that is not empty, without control characters; its length */
static LONG clip_line(char *out, LONG room)
{
    struct IFFHandle *iff;
    LONG n = 0;
    BOOL end = FALSE;
    if ((iff = AllocIFF())) {
        if ((iff->iff_Stream = (ULONG)OpenClipboard(PRIMARY_CLIP))) {
            InitIFFasClip(iff);
            if (!OpenIFF(iff, IFFF_READ)) {
                if (!StopChunk(iff, MAKE_ID('F','T','X','T'), MAKE_ID('C','H','R','S')))
                    while (!end && !ParseIFF(iff, IFFPARSE_SCAN)) {
                        UBYTE b[64];
                        LONG k, i;
                        while (!end && (k = ReadChunkBytes(iff, b, sizeof(b))) > 0)
                            for (i = 0; i < k && !end; i++) {
                                UBYTE c = b[i] == '\t' ? ' ' : b[i];
                                if (c == '\n' || c == '\r')
                                    end = n > 0;
                                else if (c >= 32 && c != 127) {
                                    if (n < room) out[n++] = c;
                                    else end = TRUE;
                                }
                            }
                    }
                CloseIFF(iff);
            }
            CloseClipboard((struct ClipboardHandle *)iff->iff_Stream);
        }
        FreeIFF(iff);
    }
    return n;
}

static void clip_process(void)
{
    ULONG got;
    ((struct Process *)FindTask(NULL))->pr_WindowPtr = (APTR)-1;      /* no requesters */
    do {
        got = Wait(SIGBREAKF_CTRL_F | SIGBREAKF_CTRL_C);
        if (pstate == P_ASKED && !quit) {
            plen = clip_line(ptext, sizeof(ptext));
            pstate = P_READY;
        }
    } while (!quit && !(got & SIGBREAKF_CTRL_C));
    Forbid();                           /* until this process is gone */
    child = NULL;
    Signal(owner, SIGF_SINGLE);
}

/* the line that was read at the cursor, or in the place of what is marked */
static void paste(Class *cl, Object *o, struct GadgetInfo *gi)
{
    struct SfInst *si = INST_DATA(cl, o);
    STRPTR was = NULL;
    ULONG mark = ~0UL, at = 0;
    LONG len, from, to, n = plen, room;
    char *t;

    GetAttr(STRINGA_TextVal, o, (ULONG *)&was);
    GetAttr(STRINGA_BufferPos, o, &at);
    GetAttr(STRINGA_Mark, o, &mark);
    len = was ? strlen((char *)was) : 0;
    from = to = (WORD)at < 0 ? 0 : (WORD)at > len ? len : (WORD)at;
    if ((WORD)(mark >> 16) >= 0 && (WORD)mark >= (WORD)(mark >> 16) && (WORD)mark < len) {
        from = mark >> 16;              /* both ends are in it */
        to = (WORD)mark + 1;
    }
    room = (LONG)si->max - 1 - (len - (to - from));
    if (n > room)                       /* not half a letter of UTF-8 */
        for (n = room; n > 0 && ((UBYTE)ptext[n] & 0xC0) == 0x80; n--) ;
    if (n > 0 && (t = AllocVec(len + n + 1, MEMF_ANY))) {
        struct TagItem tags[4];
        struct opSet set;
        CopyMem(was, t, from);
        CopyMem(ptext, t + from, n);
        CopyMem(was + to, t + from + n, len - to);
        t[len - (to - from) + n] = 0;
        tags[0].ti_Tag = STRINGA_Mark;      tags[0].ti_Data = ~0UL;
        tags[1].ti_Tag = STRINGA_TextVal;   tags[1].ti_Data = (ULONG)t;
        tags[2].ti_Tag = STRINGA_BufferPos; tags[2].ti_Data = from + n;
        tags[3].ti_Tag = TAG_DONE;
        set.MethodID = OM_SET;
        set.ops_AttrList = tags;
        set.ops_GInfo = gi;
        DoSuperMethodA(cl, o, (Msg)&set);
        gui_pasted();
        FreeVec(t);
    }
}

/* It runs in input.device */
static ULONG sf_dispatch(register Class *cl __asm("a0"), register Object *o __asm("a2"),
                         register Msg msg __asm("a1"))
{
    if (msg->MethodID == OM_NEW) {
        ULONG r = DoSuperMethodA(cl, o, msg);
        if (r)
            ((struct SfInst *)INST_DATA(cl, r))->max =
                GetTagData(STRINGA_MaxChars, 128, ((struct opSet *)msg)->ops_AttrList);
        return r;
    }
    if ((msg->MethodID == GM_GOINACTIVE || msg->MethodID == OM_DISPOSE) && pfor == o)
        pfor = NULL;
    if (msg->MethodID == GM_HANDLEINPUT) {
        struct gpInput *in = (struct gpInput *)msg;
        struct InputEvent *ie = in->gpi_IEvent;
        UWORD q = ie ? ie->ie_Qualifier : 0;
        BOOL ctrl = (q & IEQUALIFIER_CONTROL) != 0;
        if (pstate == P_READY) {
            if (pfor == o)
                paste(cl, o, in->gpi_GInfo);
            memset(ptext, 0, sizeof(ptext));    /* it may be a password */
            pfor = NULL;
            pstate = P_IDLE;
        }
        if (ie && ie->ie_Class == IECLASS_RAWKEY && !(q & (ALTS | IEQUALIFIER_LCOMMAND)) && ie->ie_Code < 0x40 &&
            ctrl != ((q & IEQUALIFIER_RCOMMAND) != 0)) {
            struct InputEvent k = *ie;
            UBYTE b[4];
            k.ie_NextEvent = NULL;
            k.ie_Qualifier = 0;
            k.ie_EventAddress = NULL;           /* no dead key before it */
            if (MapRawKey(&k, (STRPTR)b, sizeof(b), NULL) == 1) {
                if (b[0] == 'v' && child) {
                    pfor = o;           /* (one that was asked for and not taken: this one's now) */
                    if (pstate == P_IDLE) {
                        pstate = P_ASKED;
                        Signal(&child->pr_Task, SIGBREAKF_CTRL_F);
                    }
                    return GMR_MEACTIVE;
                }
                if (ctrl && (b[0] == 'c' || b[0] == 'x' || b[0] == 'v' || b[0] == 'a')) {
                    struct gpInput my = *in;
                    k = *ie;
                    k.ie_Qualifier = (q & ~IEQUALIFIER_CONTROL) | IEQUALIFIER_RCOMMAND;
                    my.gpi_IEvent = &k;
                    return DoSuperMethodA(cl, o, (Msg)&my);
                }
            }
        }
    }
    return DoSuperMethodA(cl, o, msg);
}

/* the class of Zorro's text fields (strfield.h) */
Class *sf_class(void)
{
    if (!sfclass) {
        if (!IFFParseBase)
            IFFParseBase = OpenLibrary((STRPTR)"iffparse.library", 39);
        if ((sfclass = MakeClass(NULL, NULL, STRING_GetClass(), sizeof(struct SfInst), 0)))
            sfclass->cl_Dispatcher.h_Entry = (ULONG (*)())sf_dispatch;
        owner = FindTask(NULL);
        if (sfclass && IFFParseBase && !child)      /* without it string.gadget pastes */
            child = CreateNewProcTags(NP_Entry, (ULONG)clip_process, NP_Name, (ULONG)"Zorro Clipboard",
                                      NP_StackSize, 6000, NP_Priority, 1, TAG_DONE);
    }
    return sfclass ? sfclass : STRING_GetClass();
}

void sf_cleanup(void)
{
    if (sfclass && !FreeClass(sfclass))
        return;                         /* a field is still there: it may want all of it */
    sfclass = NULL;
    quit = TRUE;
    SetSignal(0, SIGF_SINGLE);
    if (child) {
        Signal(&child->pr_Task, SIGBREAKF_CTRL_F);
        while (child)
            Wait(SIGF_SINGLE);
    }
    if (IFFParseBase)
        CloseLibrary(IFFParseBase);
    IFFParseBase = NULL;
}

/* text to the clipboard, for every program. The bytes are the names' own */
BOOL text_to_clipboard(const char *s, LONG n)
{
    struct IFFHandle *iff;
    BOOL ok = FALSE;
    if (!IFFParseBase && !(IFFParseBase = OpenLibrary((STRPTR)"iffparse.library", 39)))
        return FALSE;
    if ((iff = AllocIFF())) {
        if ((iff->iff_Stream = (ULONG)OpenClipboard(PRIMARY_CLIP))) {
            InitIFFasClip(iff);
            if (!OpenIFF(iff, IFFF_WRITE)) {
                ok = !PushChunk(iff, MAKE_ID('F','T','X','T'), ID_FORM, IFFSIZE_UNKNOWN) &&
                     !PushChunk(iff, 0, MAKE_ID('C','H','R','S'), IFFSIZE_UNKNOWN) &&
                     WriteChunkBytes(iff, (APTR)s, n) == n &&
                     !PopChunk(iff) && !PopChunk(iff);
                CloseIFF(iff);
            }
            CloseClipboard((struct ClipboardHandle *)iff->iff_Stream);
        }
        FreeIFF(iff);
    }
    return ok;
}

/* an address without the password somebody may have typed in it */
static void no_password(char *s)
{
    char *u = strstr(s, "://"), *at = NULL, *c, *q;
    if (!u)
        return;
    for (q = u += 3; *q && *q != '/'; q++)
        if (*q == '@') at = q;
    if (at && (c = memchr(u, ':', at - u)))
        memmove(c, at, strlen(at) + 1);
}

/* one path or name, or many: each on a line of its own */
void copy_path_text(const char *path)
{
    char p[ZPATH_MAX], msg[ZPATH_MAX + 24];
    xstrlcpy(p, path, sizeof(p));
    no_password(p);
    if (!p[0])
        return;
    if (text_to_clipboard(p, strlen(p)))
        snprintf(msg, sizeof(msg), "Copied: %s", p);
    else
        strcpy(msg, "The clipboard cannot be written");
    gui_flash(msg);
}

void copy_names(Pane *p, BOOL paths)
{
    ULONG c = pane_selected_count(p), n = 0, size = 0;
    ZEntry *e = pane_cursor(p);
    char one[ZPATH_MAX], *buf;
    LONG k;
    int pass;

    if (c < 2) {
        for (k = 0; c && k < p->nrows; k++)
            if (p->rows[k]->sel) { e = p->rows[k]; break; }
        if (e && !paths)
            copy_path_text(e->name);
        else {
            if (e)
                pane_entry_path(p, e, one, sizeof(one));
            else                        /* nothing there: the folder */
                xstrlcpy(one, paths && !p->virt ? p->path : "", sizeof(one));
            copy_path_text(one);
        }
        return;
    }
    for (buf = NULL, pass = 0; pass < 2; pass++) {      /* how long, then the text */
        for (n = 0, k = 0; k < p->nrows; k++) {
            const char *s = p->rows[k]->name;
            LONG l;
            if (!p->rows[k]->sel)
                continue;
            if (paths) {
                pane_entry_path(p, p->rows[k], one, sizeof(one));
                no_password(one);
                s = one;
            }
            l = strlen(s);
            if (buf && n + l + 1 <= size) {
                memcpy(buf + n, s, l);
                buf[n + l] = '\n';
            }
            n += l + 1;
        }
        if (!pass) {
            size = n;
            if (!(buf = AllocVec(size, MEMF_ANY)))
                break;
        }
    }
    if (buf && n == size && text_to_clipboard(buf, size - 1))
        snprintf(one, sizeof(one), "%lu %s copied as text", (unsigned long)c, paths ? "paths" : "names");
    else
        strcpy(one, "The clipboard cannot be written");
    FreeVec(buf);
    gui_flash(one);
}
