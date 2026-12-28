/* Zorro - text and the system's clipboard
 *
 * string.gadget has the clipboard on the right Amiga key (C, X, V, and A marks
 * all). Everywhere else in Zorro these four are on Ctrl too, and in a field
 * they typed a control character. So our fields are of a class of our own
 * that takes these four itself. Pasting: string.gadget 47 writes behind its
 * buffers when the text is longer than the field, and puts line ends and
 * control characters into the names. Copying: that of AmigaOS 3.9 copies all
 * of the text and only deletes when it should cut, and with a Greek keymap
 * none of them knows the keys. A password is never copied.
 *
 * A gadget runs in input.device, which must not wait for the clipboard: the
 * machine stands still. So Ctrl+V only wakes a small process, "Zorro
 * Clipboard". It reads the line, and the gadget takes it at the next event
 * (Intuition sends one ten times a second). It writes what is copied, too.
 *
 * ZorroNet has it as well (SF_ALONE: without Copy Path and Copy Name).
 * ZorroClip (src/clip) does the same for the fields of other programs. */
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <intuition/classes.h>
#include <intuition/gadgetclass.h>
#include <devices/inputevent.h>
#include <devices/clipboard.h>
#include <libraries/iffparse.h>
#include <gadgets/string.h>
#include <gadgets/integer.h>
#include <proto/exec.h>
#include <dos/dostags.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/keymap.h>
#include <proto/string.h>
#include <proto/integer.h>
#include <proto/iffparse.h>
#include <proto/utility.h>
#include <clib/alib_protos.h>
#include <string.h>
#include <stdio.h>
#include "zorro.h"
#include "cliptext.h"

#define ALTS    (IEQUALIFIER_LALT | IEQUALIFIER_RALT)

struct Library *IFFParseBase;
static Class *sfclass, *nfclass;        /* of text, and of numbers */

/* what the process reads: one field at a time is active, so one is enough */
#define P_IDLE  0
#define P_ASKED 1                       /* the gadget wants it, the process reads */
#define P_READY 2                       /* the gadget may take it */
static volatile UWORD pstate;
static Object *volatile pfor;           /* whose Ctrl+V; NULL: it is not wanted any more */
static char ptext[ZPATH_MAX];
static LONG plen;
static char ctext[ZPATH_MAX];           /* what was copied and is not written yet: under Forbid() */
static volatile LONG clen;
static struct Process *volatile child;
static struct Task *volatile owner;
static volatile BOOL quit;

struct SfInst {
    ULONG max;                          /* STRINGA_MaxChars, with the 0 at the end */
    BOOL secret;
    LONG least, most;                   /* of a number */
};

/* A number field has a string.gadget inside, which nobody can ask what is typed or marked: C, X and A are its own,
 * and V puts the clipboard in the place of the whole number. (Its own paste of a long text stops the machine: seen
 * with integer.gadget 47) */
static BOOL number_paste(Class *cl, Object *o, struct GadgetInfo *gi, const char *s, LONG n)
{
    struct SfInst *si = INST_DATA(cl, o);
    struct TagItem tags[2];
    LONG i, digits = 0, v = 0;
    for (i = 0; i < n; i++) {
        LONG c = s[i] - '0';
        if (c < 0 || c > 9)
            continue;
        if (++digits >= si->max || v > (si->most - c) / 10)
            return FALSE;               /* too much for this field: it stays as it is */
        v = v * 10 + c;
    }
    if (!digits || v < si->least)
        return FALSE;
    tags[0].ti_Tag = INTEGER_Number; tags[0].ti_Data = v;
    tags[1].ti_Tag = TAG_DONE;
    field_set(cl, o, gi, NULL, tags);
    return TRUE;
}

static void clip_process(void)
{
    static char out[ZPATH_MAX];
    ULONG got;
    LONG n;
    ((struct Process *)FindTask(NULL))->pr_WindowPtr = (APTR)-1;      /* no requesters */
    do {
        got = Wait(SIGBREAKF_CTRL_F | SIGBREAKF_CTRL_C);
        Forbid();
        if ((n = clen))
            CopyMem(ctext, out, n);
        clen = 0;
        Permit();
        if (n)                          /* first: it may be pasted already */
            text_to_clipboard(out, n);
        if (pstate == P_ASKED && !quit) {
            plen = clip_line(ptext, sizeof(ptext));
            pstate = P_READY;
        }
    } while (!quit && !(got & SIGBREAKF_CTRL_C));
    Forbid();                           /* until this process is gone */
    child = NULL;
    Signal(owner, SIGF_SINGLE);
}

/* It runs in input.device */
static ULONG sf_dispatch(register Class *cl __asm("a0"), register Object *o __asm("a2"),
                         register Msg msg __asm("a1"))
{
    if (msg->MethodID == OM_NEW) {
        ULONG r = DoSuperMethodA(cl, o, msg);
        if (r) {
            struct SfInst *si = INST_DATA(cl, r);
            struct TagItem *t = ((struct opSet *)msg)->ops_AttrList;
            si->max = GetTagData(STRINGA_MaxChars, 128, t);
            if (cl == nfclass) {
                si->max = GetTagData(INTEGER_MaxChars, 10, t) + 1;
                si->least = GetTagData(INTEGER_Minimum, 0, t);
                si->most = GetTagData(INTEGER_Maximum, 0x7FFFFFFF, t);
            }
            si->secret = GetTagData(STRINGA_HookType, SHK_CUSTOM, t) == SHK_PASSWORD;
        }
        return r;
    }
    if ((msg->MethodID == GM_GOINACTIVE || msg->MethodID == OM_DISPOSE) && pfor == o)
        pfor = NULL;
    if (msg->MethodID == OM_SET) {
        ULONG r = DoSuperMethodA(cl, o, msg);
        if (r && OCLASS(o) == cl)
            draw_change(o, ((struct opSet *)msg)->ops_GInfo);
        return r;
    }
    if (msg->MethodID == GM_HANDLEINPUT) {
        struct gpInput *in = (struct gpInput *)msg;
        struct InputEvent *ie = in->gpi_IEvent;
        UWORD q = ie ? ie->ie_Qualifier : 0;
        BOOL ctrl = (q & IEQUALIFIER_CONTROL) != 0;
        if (pstate == P_READY) {
            if (pfor == o && plen > 0 &&
                (cl == nfclass ? number_paste(cl, o, in->gpi_GInfo, ptext, plen) :
                 field_replace(cl, o, in->gpi_GInfo, NULL, ptext, plen, ((struct SfInst *)INST_DATA(cl, o))->max)))
                gui_pasted();
            memset(ptext, 0, sizeof(ptext));    /* it may be a password */
            pfor = NULL;
            pstate = P_IDLE;
        }
        if (ie && ie->ie_Class == IECLASS_RAWKEY && !(q & (ALTS | IEQUALIFIER_LCOMMAND)) && ie->ie_Code < 0x40 &&
            ctrl != ((q & IEQUALIFIER_RCOMMAND) != 0)) {
            BOOL native;
            UBYTE c = clip_key(ie, &native);
            if (c == 'v' && cl == nfclass && !child)
                return GMR_MEACTIVE;    /* not its own */
            if (c == 'v' && child) {
                pfor = o;               /* (one that was asked for and not taken: this one's now) */
                if (pstate == P_IDLE) {
                    pstate = P_ASKED;
                    Signal(&child->pr_Task, SIGBREAKF_CTRL_F);
                }
                return GMR_MEACTIVE;
            }
            if ((c == 'c' || c == 'x') && child && cl != nfclass) {
                struct SfInst *si = INST_DATA(cl, o);
                LONG n;
                if (si->secret)
                    return GMR_MEACTIVE;
                Forbid();
                if ((n = field_copy(o, ctext, sizeof(ctext))))
                    clen = n;
                Permit();
                if (n) {
                    Signal(&child->pr_Task, SIGBREAKF_CTRL_F);
                    if (c == 'x' && field_replace(cl, o, in->gpi_GInfo, NULL, "", 0, si->max))
                        gui_pasted();
                }
                return GMR_MEACTIVE;
            }
            if (c == 'a' && cl != nfclass) {    /* (that of 3.9 does not mark a single letter) */
                field_mark_all(cl, o, in->gpi_GInfo, NULL);
                return GMR_MEACTIVE;
            }
            if (ctrl && native && (c == 'c' || c == 'x' || c == 'v' || c == 'a')) {     /* the gadget's own */
                struct gpInput my = *in;
                struct InputEvent k = *ie;
                k.ie_Qualifier = (q & ~IEQUALIFIER_CONTROL) | IEQUALIFIER_RCOMMAND;
                my.gpi_IEvent = &k;
                return DoSuperMethodA(cl, o, (Msg)&my);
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

/* the same for INTEGER_ fields, after it */
Class *nf_class(void)
{
    sf_class();
    if (!nfclass && (nfclass = MakeClass(NULL, NULL, INTEGER_GetClass(), sizeof(struct SfInst), 0)))
        nfclass->cl_Dispatcher.h_Entry = (ULONG (*)())sf_dispatch;
    return nfclass ? nfclass : INTEGER_GetClass();
}

void sf_cleanup(void)
{
    if (nfclass && !FreeClass(nfclass))
        return;
    nfclass = NULL;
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

#ifndef SF_ALONE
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
#endif
