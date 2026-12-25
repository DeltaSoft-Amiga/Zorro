/*
 * Zorro - AppIcons, AppMenuItems and AppWindows for the desktop
 *
 * Programs put their AppIcons (BenchTrash, iconified windows...) and
 * their Tools menu items into Workbench's own backdrop window and menus,
 * which the Zorro desktop covers. workbench.library has no call that
 * lists them, so in desktop mode Zorro sees them being made: it patches
 * AddAppIconA, RemoveAppIcon, AddAppMenuItemA, RemoveAppMenuItem,
 * AddAppWindowA and RemoveAppWindow (SetFunction), lets Workbench do its
 * part as before, and keeps a list of its own. A double-click, a drop
 * or a Tools menu pick on the desktop then sends the program the same
 * AppMessage Workbench would.
 *
 * The patches stay in place when Zorro ends: each vector points at a
 * small stub in public memory (found again through the public semaphore
 * "Zorro.WBPatch2") that calls Zorro's handler while Zorro runs and goes
 * straight to the original function after that.
 *
 * What programs made before that (they started first, or Zorro was ended
 * and started again) is looked up in Workbench's own lists: see "what was
 * there before" below.
 */
#include <exec/memory.h>
#include <exec/semaphores.h>
#include <workbench/workbench.h>
#include <workbench/icon.h>
#include <utility/tagitem.h>
#include <workbench/startup.h>
#include <proto/intuition.h>
#include <clib/alib_protos.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/icon.h>
#include <proto/utility.h>
#include <proto/wb.h>
#include <string.h>

#include "zorro.h"
#include "wbpatch.h"

extern struct Library *WorkbenchBase;

/* ULONG zcall7(fn, base, d0, d1, a0, a1, a2, a3, a4): call a library
 * function through its saved vector with its register arguments */
__asm__(
"   .text\n"
"   .even\n"
"   .globl _zcall7\n"
"_zcall7:\n"
"   movem.l d2-d7/a2-a6,-(sp)\n"
"   move.l  48(sp),a5\n"
"   move.l  52(sp),a6\n"
"   movem.l 56(sp),d0-d1/a0-a4\n"
"   jsr     (a5)\n"
"   movem.l (sp)+,d2-d7/a2-a6\n"
"   rts\n");
extern ULONG zcall7(APTR fn, APTR base, ULONG d0, ULONG d1, APTR a0, APTR a1,
                    APTR a2, APTR a3, APTR a4);

/* the stub, in memory that is never freed. It counts who is in Zorro's
 * handlers, so Zorro is not unloaded under a program that is still in one:
 *      addq.l  #1,inside
 *      pea     back(pc)
 *      move.l  hnd(pc),-(sp)
 *      beq.s   none
 *      rts                     ; to the handler, which returns to back
 * back subq.l  #1,inside
 *      rts
 * none addq.l  #8,sp
 *      subq.l  #1,inside
 *      move.l  org(pc),-(sp)
 *      rts */
#define ST_CODE 22
static const UWORD stubcode[ST_CODE] = {
    0x52b9, 0, 0, 0x487a, 0x000a, 0x2f3a, 0x0020, 0x670a, 0x4e75,
    0x53b9, 0, 0, 0x4e75,
    0x508f, 0x53b9, 0, 0, 0x2f3a, 0x000c, 0x4e75, 0x4e71, 0x4e71
};
static const UBYTE stubinside[3] = { 1, 10, 15 };       /* where its address goes */

typedef struct Stub {
    UWORD code[ST_CODE];
    APTR  hnd;                  /* Zorro's handler, NULL when Zorro is gone */
    APTR  org;                  /* the function it replaced */
} __attribute__((packed)) Stub;

enum { P_ADDICON, P_REMICON, P_ADDMENU, P_REMMENU, P_ADDWIN, P_REMWIN, P_COUNT };
static const WORD lvo[P_COUNT] = { -60, -66, -72, -78, -48, -54 };

/* "Zorro.WBPatch" was that of Zorro up to 1.71, with stubs that do not
 * count: if it is there, ours go on top and its stubs just pass on */
#define PATCH_NAME "Zorro.WBPatch2"
#define PATCH_MAGIC 0x5A574232      /* "ZWB2" */

typedef struct ZPatch {
    struct SignalSemaphore ss;  /* guards the list while Zorro runs */
    ULONG magic;
    char  name[16];
    volatile ULONG inside;      /* tasks in a handler of Zorro */
    Stub  stub[P_COUNT];
} ZPatch;

static ZPatch *zp;
static struct MinList apps;
static struct Task *maintask;
static BYTE appsig = -1;
static struct MsgPort *replyport;
static ULONG serial;
static volatile BOOL changed;
static LONG pending;            /* AppMessages not replied yet */

/* ------------------------------------------------------------------ */
/* the handlers: they run on the caller's task                         */

static ZApp *find_handle(APTR h, UBYTE type)
{
    struct MinNode *n;
    for (n = apps.mlh_Head; n->mln_Succ; n = n->mln_Succ)
        if (((ZApp *)n)->handle == h && ((ZApp *)n)->type == type)
            return (ZApp *)n;
    return NULL;
}

static ZApp *new_app(UBYTE type, APTR h, ULONG id, ULONG ud, struct MsgPort *port)
{
    ZApp *a = AllocVec(sizeof(ZApp), MEMF_PUBLIC | MEMF_CLEAR);
    if (a) {
        a->type = type;
        a->handle = h;
        a->id = id;
        a->ud = ud;
        a->port = port;
        a->serial = ++serial;
        AddTail((struct List *)&apps, (struct Node *)a);
    }
    return a;
}

static void note_change(void)
{
    changed = TRUE;
    if (maintask && appsig >= 0)
        Signal(maintask, 1UL << appsig);
}

static APTR h_addappicon(register ULONG id __asm("d0"), register ULONG ud __asm("d1"),
                         register CONST_STRPTR text __asm("a0"), register struct MsgPort *port __asm("a1"),
                         register BPTR lock __asm("a2"), register struct DiskObject *dob __asm("a3"),
                         register struct TagItem *tags __asm("a4"), register struct Library *base __asm("a6"))
{
    APTR r;
    ZApp *a;
    ObtainSemaphore(&zp->ss);
    r = (APTR)zcall7(zp->stub[P_ADDICON].org, base, id, ud, (APTR)text, port,
                     (APTR)lock, dob, tags);
    if (r && (a = new_app(ZAPP_ICON, r, id, ud, port))) {
        a->dob = dob;
        if (text)
            xstrlcpy(a->text, (const char *)text, sizeof(a->text));
    }
    ReleaseSemaphore(&zp->ss);
    if (r)
        note_change();
    return r;
}

static BOOL h_remove(int which, UBYTE type, APTR h, struct Library *base)
{
    BOOL r;
    ZApp *a;
    ObtainSemaphore(&zp->ss);
    if ((a = find_handle(h, type))) {
        Remove((struct Node *)a);
        FreeVec(a);
    }
    r = (BOOL)zcall7(zp->stub[which].org, base, 0, 0, h, 0, 0, 0, 0);
    ReleaseSemaphore(&zp->ss);
    if (a)
        note_change();
    return r;
}

static BOOL h_remappicon(register APTR h __asm("a0"), register struct Library *base __asm("a6"))
{
    return h_remove(P_REMICON, ZAPP_ICON, h, base);
}

static APTR h_addappmenu(register ULONG id __asm("d0"), register ULONG ud __asm("d1"),
                         register CONST_STRPTR text __asm("a0"), register struct MsgPort *port __asm("a1"),
                         register struct TagItem *tags __asm("a2"), register struct Library *base __asm("a6"))
{
    APTR r;
    ZApp *a;
    ObtainSemaphore(&zp->ss);
    r = (APTR)zcall7(zp->stub[P_ADDMENU].org, base, id, ud, (APTR)text, port, tags, 0, 0);
    if (r && (a = new_app(ZAPP_MENU, r, id, ud, port))) {
        struct TagItem *t;
        if (text)
            xstrlcpy(a->text, (const char *)text, sizeof(a->text));
        if ((t = FindTagItem(WBAPPMENUA_CommandKeyString, tags)) && t->ti_Data)
            xstrlcpy(a->key, (const char *)t->ti_Data, sizeof(a->key));
        /* one level of sub-menus: GetKey makes a title, UseKey an item in it */
        if ((t = FindTagItem(WBAPPMENUA_GetKey, tags)) && t->ti_Data)
            a->getkey = *(ULONG *)t->ti_Data;
        if ((t = FindTagItem(WBAPPMENUA_GetTitleKey, tags)) && t->ti_Data)
            a->getkey = *(ULONG *)t->ti_Data;
        if ((t = FindTagItem(WBAPPMENUA_UseKey, tags)))
            a->usekey = t->ti_Data;
    }
    ReleaseSemaphore(&zp->ss);
    if (r)
        note_change();
    return r;
}

static BOOL h_remappmenu(register APTR h __asm("a0"), register struct Library *base __asm("a6"))
{
    return h_remove(P_REMMENU, ZAPP_MENU, h, base);
}

static APTR h_addappwin(register ULONG id __asm("d0"), register ULONG ud __asm("d1"),
                        register struct Window *win __asm("a0"), register struct MsgPort *port __asm("a1"),
                        register struct TagItem *tags __asm("a2"), register struct Library *base __asm("a6"))
{
    APTR r;
    ZApp *a;
    ObtainSemaphore(&zp->ss);
    r = (APTR)zcall7(zp->stub[P_ADDWIN].org, base, id, ud, win, port, tags, 0, 0);
    if (r && (a = new_app(ZAPP_WINDOW, r, id, ud, port)))
        a->win = win;
    ReleaseSemaphore(&zp->ss);
    return r;
}

static BOOL h_remappwin(register APTR h __asm("a0"), register struct Library *base __asm("a6"))
{
    return h_remove(P_REMWIN, ZAPP_WINDOW, h, base);
}

static const APTR handlers[P_COUNT] = {
    (APTR)h_addappicon, (APTR)h_remappicon, (APTR)h_addappmenu,
    (APTR)h_remappmenu, (APTR)h_addappwin, (APTR)h_remappwin
};

/* ------------------------------------------------------------------ */
/* what was there before the patches                                   */

/* Workbench keeps its AppIcons, AppMenuItems and AppWindows in a list
 * each, and what the Add... functions return is the object in the list.
 * This is how an object looks in Workbench 3.9 (V45) and 3.2 (V47); it is
 * not documented, so nothing is believed: Zorro adds one object of its own
 * per list, and only if everything it said is found in its place are the
 * others of that list read (each checked too). They are only read. */
#define AO_LINK   0x18          /* struct MinNode: the list */
#define AO_WINDOW 0x26          /* AppWindow: its window */
#define AO_PORT   0x2a
#define AO_UD     0x2e
#define AO_ID     0x32
#define AO_MAGIC  0x36          /* 0x05081999 */
#define AO_IMAGE  0x3a          /* AppIcon: Workbench's own DiskObject */
#define AO_KEY    0x3a          /* AppMenuItem: its command key */
#define AO_ITEXT  0x48          /* AppIcon: its name, in place */
#define AO_USEKEY 0x54          /* AppMenuItem: the title it is under */
#define AO_SUBS   0x60          /* AppMenuItem: set if it is such a title */
#define AO_MTEXT  0x68          /* AppMenuItem: its name, in place */
#define AO_L(o, off) (*(ULONG *)((UBYTE *)(o) + (off)))
#define AO_MAGICVAL 0x05081999UL
#define PROBE_ID  0x5A6F7272UL  /* "Zorr" */
#define PROBE_UD  0x6F2E5742UL
#define PROBE_NAME "Zorro"
#define MAX_ADOPT 256           /* of a list: more means it is not one */

static APTR probe[3];           /* by ZAPP_ type */
static struct Window *probewin;
static struct MsgPort *probeport;
static struct DiskObject *probedob;
static WORD probeleft;          /* looks to go; 0 = done */

static BOOL readable(ULONG p, ULONG len)
{
    return p && !(p & 1) && TypeOfMem((APTR)p) && TypeOfMem((APTR)(p + len - 1));
}

static BOOL app_object(APTR o)
{
    return readable((ULONG)o, AO_MTEXT + 2) && AO_L(o, AO_MAGIC) == AO_MAGICVAL;
}

/* the probe as Workbench keeps it: is everything where it should be? */
static BOOL probe_good(int type)
{
    APTR o = probe[type];
    if (!app_object(o) || AO_L(o, AO_PORT) != (ULONG)probeport ||
        AO_L(o, AO_ID) != PROBE_ID || AO_L(o, AO_UD) != PROBE_UD)
        return FALSE;
    if (type == ZAPP_WINDOW)
        return AO_L(o, AO_WINDOW) == (ULONG)probewin;
    if (type == ZAPP_MENU)
        return !strcmp((char *)o + AO_MTEXT, PROBE_NAME);
    return !strcmp((char *)o + AO_ITEXT, PROBE_NAME) && readable(AO_L(o, AO_IMAGE), sizeof(struct DiskObject)) &&
           ((struct DiskObject *)AO_L(o, AO_IMAGE))->do_Magic == WB_DISKMAGIC;
}

/* Workbench links a new object a little later, on its own task */
static BOOL probe_linked(int type)
{
    struct MinNode *n = (struct MinNode *)((UBYTE *)probe[type] + AO_LINK);
    return readable((ULONG)n->mln_Succ, sizeof(*n)) && readable((ULONG)n->mln_Pred, sizeof(*n)) &&
           n->mln_Succ->mln_Pred == n && n->mln_Pred->mln_Succ == n;
}

/* the others in the probe's list. The caller holds the semaphore, so no
 * object goes away under it, and Forbid(), so the list stands still */
static BOOL adopt(int type)
{
    struct MinNode *n = (struct MinNode *)((UBYTE *)probe[type] + AO_LINK), *first;
    LONG i;
    BOOL any = FALSE;

    for (i = 0; n->mln_Pred; i++, n = n->mln_Pred)      /* to the head */
        if (i > MAX_ADOPT || !readable((ULONG)n->mln_Pred, sizeof(*n)) || n->mln_Pred->mln_Succ != n)
            return FALSE;
    first = n->mln_Succ;
    for (i = 0, n = first; n->mln_Succ; i++, n = n->mln_Succ)
        if (i > MAX_ADOPT || !app_object((UBYTE *)n - AO_LINK) ||
            !readable((ULONG)n->mln_Succ, sizeof(*n)) || n->mln_Succ->mln_Pred != n)
            return FALSE;
    for (n = first; n->mln_Succ; n = n->mln_Succ) {
        UBYTE *o = (UBYTE *)n - AO_LINK;
        struct MsgPort *port = (struct MsgPort *)AO_L(o, AO_PORT);
        ZApp *a;
        if (o == probe[type] || find_handle(o, type))
            continue;
        if (port && (!readable((ULONG)port, sizeof(*port)) || port->mp_Node.ln_Type != NT_MSGPORT))
            continue;
        if (!(a = new_app(type, o, AO_L(o, AO_ID), AO_L(o, AO_UD), port)))
            break;
        if (type == ZAPP_WINDOW)
            a->win = (struct Window *)AO_L(o, AO_WINDOW);
        else if (type == ZAPP_ICON) {
            struct DiskObject *d = (struct DiskObject *)AO_L(o, AO_IMAGE);
            xstrlcpy(a->text, (char *)o + AO_ITEXT, sizeof(a->text));
            if (readable((ULONG)d, sizeof(*d)) && d->do_Magic == WB_DISKMAGIC)
                a->dob = d;
        } else {
            const char *k = (const char *)AO_L(o, AO_KEY);
            xstrlcpy(a->text, (char *)o + AO_MTEXT, sizeof(a->text));
            if (k && TypeOfMem((APTR)k))
                xstrlcpy(a->key, k, sizeof(a->key));
            a->usekey = AO_L(o, AO_USEKEY);
            if (AO_L(o, AO_SUBS))
                a->getkey = (ULONG)o;       /* the key is the title itself */
        }
        any = TRUE;
    }
    return any;
}

/* the probes go away: when done, and before the desktop's window closes */
void wbp_adopt_end(void)
{
    static const UBYTE rem[3] = { P_REMICON, P_REMMENU, P_REMWIN };
    int t;
    if (!probeport)
        return;
    for (t = 0; t < 3; t++) {
        if (probe[t])
            zcall7(zp->stub[rem[t]].org, WorkbenchBase, 0, 0, probe[t], 0, 0, 0, 0);
        probe[t] = NULL;
    }
    if (probeport) {
        struct Message *m;
        while ((m = GetMsg(probeport)))     /* somebody clicked the icon */
            ReplyMsg(m);
        DeleteMsgPort(probeport);
    }
    if (probedob)
        FreeDiskObject(probedob);
    probeport = NULL;
    probedob = NULL;
    probewin = NULL;
    probeleft = 0;
}

/* put one object of our own in each list; w is any window of ours. They do
 * not go through the handlers, so the desktop does not show them */
void wbp_adopt(struct Window *w)
{
    if (!zp || !w || probeleft || !(probeport = CreateMsgPort()))
        return;
    probewin = w;
    probeleft = 300;            /* ticks of 0.1 s: Workbench may be starting */
    if ((probedob = GetDefDiskObject(WBTOOL))) {
        probedob->do_Type = 0;
        probe[ZAPP_ICON] = (APTR)zcall7(zp->stub[P_ADDICON].org, WorkbenchBase, PROBE_ID, PROBE_UD,
                                        (APTR)PROBE_NAME, probeport, NULL, probedob, NULL);
    }
    probe[ZAPP_MENU] = (APTR)zcall7(zp->stub[P_ADDMENU].org, WorkbenchBase, PROBE_ID, PROBE_UD,
                                    (APTR)PROBE_NAME, probeport, NULL, 0, 0);
    probe[ZAPP_WINDOW] = (APTR)zcall7(zp->stub[P_ADDWIN].org, WorkbenchBase, PROBE_ID, PROBE_UD,
                                      w, probeport, NULL, 0, 0);
}

/* every tick: has Workbench taken them in? */
void wbp_adopt_tick(void)
{
    int t;
    BOOL wait = FALSE, any = FALSE;
    if (!probeleft)
        return;
    ObtainSemaphore(&zp->ss);
    Forbid();
    for (t = 0; t < 3; t++)
        if (probe[t] && probe_good(t) && !probe_linked(t))
            wait = TRUE;
    if (!wait || probeleft == 1)
        for (t = 0; t < 3; t++)
            if (probe[t] && probe_good(t) && probe_linked(t) && adopt(t))
                any = TRUE;
    Permit();
    ReleaseSemaphore(&zp->ss);
    if (wait && --probeleft)
        return;
    wbp_adopt_end();
    DBG("wbpatch adopt %ld", (long)any);
    if (any)
        note_change();
}

/* ------------------------------------------------------------------ */
/* main task side                                                      */

BOOL wbp_install(void)
{
    int i;
    if (zp || !WorkbenchBase)
        return zp != NULL;
    NewList((struct List *)&apps);
    maintask = FindTask(NULL);
    if ((appsig = AllocSignal(-1)) < 0)
        return FALSE;
    if (!(replyport = CreateMsgPort()))
        return FALSE;

    Forbid();
    zp = (ZPatch *)FindSemaphore((STRPTR)PATCH_NAME);
    if (zp && zp->magic != PATCH_MAGIC)
        zp = NULL;                      /* someone else's: leave it */
    if (!zp && !FindSemaphore((STRPTR)PATCH_NAME) &&
        (zp = AllocVec(sizeof(ZPatch), MEMF_PUBLIC | MEMF_CLEAR))) {
        zp->magic = PATCH_MAGIC;
        strcpy(zp->name, PATCH_NAME);
        zp->ss.ss_Link.ln_Name = zp->name;
        zp->ss.ss_Link.ln_Pri = 0;
        for (i = 0; i < P_COUNT; i++) {
            ULONG at = (ULONG)&zp->inside;
            int k;
            memcpy(zp->stub[i].code, stubcode, sizeof(stubcode));
            for (k = 0; k < 3; k++)
                memcpy(&zp->stub[i].code[stubinside[k]], &at, 4);
        }
        CacheClearU();
        for (i = 0; i < P_COUNT; i++)
            zp->stub[i].org = SetFunction(WorkbenchBase, lvo[i], (ULONG (*)())zp->stub[i].code);
        AddSemaphore(&zp->ss);          /* also initialises it */
    }
    if (zp) {
        ObtainSemaphore(&zp->ss);
        for (i = 0; i < P_COUNT; i++)
            zp->stub[i].hnd = handlers[i];
        ReleaseSemaphore(&zp->ss);
    }
    Permit();
    DBG("wbpatch %s", zp ? "on" : "failed");
    return zp != NULL;
}

static void free_reply(struct AppMessage *am)
{
    LONG i;
    for (i = 0; i < am->am_NumArgs; i++)
        if (am->am_ArgList[i].wa_Lock)
            UnLock(am->am_ArgList[i].wa_Lock);
    FreeVec(am);
    pending--;
}

void wbp_remove(void)
{
    int i;
    struct MinNode *n;
    if (zp) {
        wbp_adopt_end();
        Forbid();
        for (i = 0; i < P_COUNT; i++)
            zp->stub[i].hnd = NULL;     /* the stubs go straight on from now */
        Permit();
        /* wait for the programs that are in a handler: after the semaphore
         * they still have some of our code to run */
        while (zp->inside)
            Delay(1);
        zp = NULL;
    }
    if (apps.mlh_Head)
        while ((n = (struct MinNode *)RemHead((struct List *)&apps)))
            FreeVec(n);
    if (replyport) {
        struct Message *m;
        /* programs reply to AppMessages; give them up to 2 s */
        for (i = 0; i < 40 && pending > 0; i++) {
            while ((m = GetMsg(replyport)))
                free_reply((struct AppMessage *)m);
            if (pending > 0)
                Delay(2);
        }
        if (pending <= 0)
            DeleteMsgPort(replyport);   /* else leaked: a late reply must find it */
        replyport = NULL;
    }
    if (appsig >= 0)
        FreeSignal(appsig);
    appsig = -1;
}

ULONG wbp_sigmask(void)
{
    ULONG m = 0;
    if (appsig >= 0) m |= 1UL << appsig;
    if (replyport) m |= 1UL << replyport->mp_SigBit;
    return m;
}

/* TRUE if the list of AppIcons or AppMenuItems changed */
BOOL wbp_handle(void)
{
    struct Message *m;
    BOOL c;
    if (replyport)
        while ((m = GetMsg(replyport)))
            free_reply((struct AppMessage *)m);
    Forbid();
    c = changed;
    changed = FALSE;
    Permit();
    return c;
}

void wbp_lock(void)
{
    if (zp) ObtainSemaphoreShared(&zp->ss);
}

void wbp_unlock(void)
{
    if (zp) ReleaseSemaphore(&zp->ss);
}

/* the records; only between wbp_lock() and wbp_unlock() */
ZApp *wbp_first(void)
{
    return zp && apps.mlh_Head->mln_Succ ? (ZApp *)apps.mlh_Head : NULL;
}

ZApp *wbp_next(ZApp *a)
{
    struct MinNode *n = ((struct MinNode *)a)->mln_Succ;
    return n && n->mln_Succ ? (ZApp *)n : NULL;
}

/* the AppWindow record of a window, by serial; 0 if none */
ULONG wbp_appwindow(struct Window *w)
{
    ZApp *a;
    ULONG s = 0;
    wbp_lock();
    for (a = wbp_first(); a; a = wbp_next(a))
        if (a->type == ZAPP_WINDOW && a->win == w) {
            s = a->serial;
            break;
        }
    wbp_unlock();
    return s;
}

/* send the AppMessage Workbench would; paths are the icons involved */
BOOL wbp_send(ULONG serialno, UWORD amclass, LONG nargs, const char **paths, WORD mx, WORD my)
{
    struct AppMessage *am;
    struct WBArg *wa;
    ZApp *a;
    LONG i;
    BOOL sent = FALSE;

    if (!zp || !replyport)
        return FALSE;
    if (!(am = AllocVec(sizeof(*am) + nargs * sizeof(struct WBArg) + nargs * ZNAME_MAX,
                        MEMF_PUBLIC | MEMF_CLEAR)))
        return FALSE;
    wa = (struct WBArg *)(am + 1);
    am->am_ArgList = nargs ? wa : NULL;
    for (i = 0; i < nargs; i++) {
        /* lock on the parent and the name; a volume is its root, no name */
        char dir[ZPATH_MAX];
        char *name = (char *)(wa + nargs) + i * ZNAME_MAX;
        const char *p = paths[i];
        LONG l = strlen(p);
        if (l && p[l - 1] == ':') {
            wa[am->am_NumArgs].wa_Lock = Lock((STRPTR)p, SHARED_LOCK);
            name[0] = 0;
        } else {
            xstrlcpy(dir, p, sizeof(dir));
            path_parent(dir);
            xstrlcpy(name, path_file(p), ZNAME_MAX);
            wa[am->am_NumArgs].wa_Lock = Lock((STRPTR)dir, SHARED_LOCK);
        }
        if (!wa[am->am_NumArgs].wa_Lock)
            continue;
        wa[am->am_NumArgs].wa_Name = (BYTE *)name;
        am->am_NumArgs++;
    }
    am->am_Message.mn_ReplyPort = replyport;
    am->am_Message.mn_Length = sizeof(*am);
    am->am_Version = AM_VERSION;
    am->am_Class = amclass;
    am->am_MouseX = mx;
    am->am_MouseY = my;
    CurrentTime(&am->am_Seconds, &am->am_Micros);

    wbp_lock();
    for (a = wbp_first(); a; a = wbp_next(a))
        if (a->serial == serialno) {
            am->am_Type = a->type == ZAPP_ICON ? AMTYPE_APPICON :
                          a->type == ZAPP_MENU ? AMTYPE_APPMENUITEM : AMTYPE_APPWINDOW;
            am->am_ID = a->id;
            am->am_UserData = a->ud;
            if (a->port) {
                PutMsg(a->port, &am->am_Message);
                pending++;
                sent = TRUE;
            }
            break;
        }
    wbp_unlock();
    if (!sent) {
        pending++;
        free_reply(am);
    }
    return sent;
}
