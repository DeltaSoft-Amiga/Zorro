/*
 * Zorro - a modern file manager for AmigaOS 3.2+
 *
 * main.c: startup, event loop, timer, change notification.
 */
#include <exec/memory.h>
#include <devices/timer.h>
#include <dos/dos.h>
#include <dos/notify.h>
#include <dos/rdargs.h>
#include <workbench/startup.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/window.h>
#include <classes/window.h>
#include <reaction/reaction_macros.h>
#include <string.h>

#include "zorro.h"
#include "cmd.h"
#include "fileops.h"
#include "find.h"
#include "archive.h"
#include "net.h"
#include "desktop.h"
#include "wbpatch.h"

#include <workbench/workbench.h>
#include <proto/icon.h>

static const char vers[] __attribute__((used)) =
    "$VER: Zorro " ZORRO_VERSION " (" ZORRO_DATE ") File manager for AmigaOS 3.2";

/* ReAction with nested layouts needs more than the 4 KB a plain "Run"
 * gives: libnix's swapstack module moves us to a bigger stack at startup */
extern void __stkinit(void);
void *__stkinit_ref = __stkinit;
unsigned long __stack = 65536;

struct MsgPort *znotifyport;
ULONG zticks;

extern struct Device *TimerBase;    /* util.c */
static struct MsgPort *tport;
static struct timerequest *treq;
static BOOL tpending;

#define TICK_MICROS 100000UL       /* 100 ms */

static void timer_send(void)
{
    treq->tr_node.io_Command = TR_ADDREQUEST;
    treq->tr_time.tv_secs = 0;
    treq->tr_time.tv_micro = TICK_MICROS;
    SendIO((struct IORequest *)treq);
    tpending = TRUE;
}

static BOOL timer_open(void)
{
    if (!(tport = CreateMsgPort()))
        return FALSE;
    if (!(treq = (struct timerequest *)CreateIORequest(tport, sizeof(*treq))))
        return FALSE;
    if (OpenDevice((STRPTR)TIMERNAME, UNIT_VBLANK, (struct IORequest *)treq, 0)) {
        DeleteIORequest((struct IORequest *)treq);
        treq = NULL;
        return FALSE;
    }
    TimerBase = treq->tr_node.io_Device;
    timer_send();
    return TRUE;
}

static void timer_close(void)
{
    if (treq) {
        if (tpending) {
            AbortIO((struct IORequest *)treq);
            WaitIO((struct IORequest *)treq);
        }
        CloseDevice((struct IORequest *)treq);
        DeleteIORequest((struct IORequest *)treq);
    }
    if (tport)
        DeleteMsgPort(tport);
}

/* one 100 ms tick: debounced refresh, polling, lazy work */
/* background work of the shown panes (file types, icons): one slice
 * of up to IDLE_MS each; TRUE while there is more to do. The main loop
 * calls it again as long as no other signal waits, so the work goes at
 * full speed but every click or key is still taken within a slice. */
static BOOL idle_all(void)
{
    ZWinCtx *cur = zcur, *c;
    BOOL more = FALSE;
    int i;

    FOR_WINDOWS(c) {
        zcur = c;
        for (i = 0; i < ZPANES; i++) {
            Pane *p = &zpane[i];
            if (!p->path[0] || (zsplit == SPLIT_NONE && i != zactive))
                continue;
            pane_idle(p);
            grid_idle(p);
            if ((!p->arc && !p->rem && p->sniffpos < p->lst.count) || grid_pending(p) || search_hungry(p))
                more = TRUE;
        }
    }
    zcur = cur;
    return more;
}

static void tick(void)
{
    static ULONG volhash;
    int i;

    ZWinCtx *cur = zcur, *c;

    zticks++;
    wbp_adopt_tick();
    find_reap(FALSE);
    FOR_WINDOWS(c) {
    zcur = c;
    if (zjob || zwaiting)
        gui_job_progress();
    gui_flash_tick();
    gui_menus_tick();
    gui_filter_tick();
    preview_tick();
    for (i = 0; i < ZPANES; i++) {
        Pane *p = &zpane[i];
        if (!p->path[0])
            continue;
        /* refresh 300 ms after the last change notification */
        /* while files are copied into it, reading a big folder again and
         * again would take the time from the copying: a tenth at most */
        if (zjob && (zticks - p->read_at) * 10 < p->read_cost)
            continue;
        if (p->dirty && zticks - p->dirty_since >= 3)
            pane_refresh(p, TRUE);
        /* safety net for file systems that do not notify about every
         * change (network and host file systems): compare the directory
         * date every 2 s, or every 3 s when notification is active */
        if ((zticks % (p->notifying ? 30 : 20)) == (ULONG)i * 5 + 3)
            pane_poll(p);
    }
    }
    zcur = cur;
    if ((zticks % 3) == 1)
        operations_tick();
    if ((zticks % 10) == 4)
        desktop_tick();
    if ((zticks % 600) == 77)
        temp_reap(FALSE);
    if ((zticks % 50) == 21)
        session_tick();
    if ((zticks % 15) == 7) {
        ULONG h = places_volhash();
        if (volhash && h != volhash) {
            places_refresh();
            desktop_update();
            FOR_WINDOWS(c) {
                zcur = c;
                for (i = 0; i < ZPANES; i++)
                    if (zpane[i].virt)
                        pane_refresh(&zpane[i], TRUE);
            }
            zcur = cur;
        }
        volhash = h;
    }
}

static void handle_notify(void)
{
    struct NotifyMessage *nm;
    while ((nm = (struct NotifyMessage *)GetMsg(znotifyport))) {
        Pane *p = (Pane *)nm->nm_NReq->nr_UserData;
        ReplyMsg((struct Message *)nm);
        if (p) {
            p->dirty = TRUE;
            p->dirty_since = zticks;
        }
    }
}

/* ------------------------------------------------------------------ */
/* one desktop: a second Zorro started while the desktop runs hands its
 * folder to it through this port and ends                             */

#define FWD_PORT "ZORRO.DESKTOP"

struct FwdMsg {
    struct Message m;
    char path[ZPATH_MAX];
};

static struct MsgPort *fwdport;

static BOOL forward_to_desktop(const char *path, BOOL desk)
{
    struct MsgPort *reply, *port;
    struct FwdMsg *fm;
    BOOL done = FALSE;

    if (!(reply = CreateMsgPort()))
        return FALSE;
    if (!(fm = AllocVec(sizeof(*fm), MEMF_PUBLIC | MEMF_CLEAR))) {
        DeleteMsgPort(reply);
        return FALSE;
    }
    fm->m.mn_ReplyPort = reply;
    fm->m.mn_Length = sizeof(*fm);
    xstrlcpy(fm->path, desk ? "" : path, sizeof(fm->path));
    Forbid();
    if ((port = FindPort((STRPTR)FWD_PORT))) {
        PutMsg(port, &fm->m);
        done = TRUE;
    }
    Permit();
    if (done) {
        WaitPort(reply);
        GetMsg(reply);
    }
    FreeVec(fm);
    DeleteMsgPort(reply);
    return done;
}

static void handle_forward(BOOL drain)
{
    struct FwdMsg *fm;
    while ((fm = (struct FwdMsg *)GetMsg(fwdport))) {
        char path[ZPATH_MAX];
        xstrlcpy(path, fm->path, sizeof(path));
        ReplyMsg(&fm->m);
        if (!drain)
            gui_show(path[0] ? path : NULL);
    }
}

/* DESKTOP in the program icon's tool types */
static BOOL tooltype_desktop(struct WBArg *a)
{
    struct DiskObject *dob;
    BPTR old;
    BOOL on = FALSE;
    if (!a->wa_Name)
        return FALSE;
    old = CurrentDir(a->wa_Lock);
    if ((dob = GetDiskObject(a->wa_Name))) {
        on = FindToolType((STRPTR *)dob->do_ToolTypes, (STRPTR)"DESKTOP") != NULL;
        FreeDiskObject(dob);
    }
    CurrentDir(old);
    return on;
}

static void start_path(char *buf, ULONG len, BOOL *split, BOOL *desk)
{
    extern struct WBStartup *_WBenchMsg;
    LONG args[3] = { 0, 0, 0 };
    struct RDArgs *rd;

    buf[0] = 0;                         /* none given: the last folder */
    *split = FALSE;
    *desk = FALSE;
    if (_WBenchMsg) {
        *desk = tooltype_desktop(&_WBenchMsg->sm_ArgList[0]);
        /* a drawer dropped on Zorro's icon, or a project using it as tool */
        if (_WBenchMsg->sm_NumArgs > 1) {
            struct WBArg *a = &_WBenchMsg->sm_ArgList[1];
            if (a->wa_Lock && NameFromLock(a->wa_Lock, buf, len) && a->wa_Name && a->wa_Name[0]) {
                char tmp[ZPATH_MAX];
                path_join(tmp, sizeof(tmp), buf, (char *)a->wa_Name);
                xstrlcpy(buf, tmp, len);
            }
        }
        return;
    }
    if ((rd = ReadArgs((STRPTR)"PATH,SPLIT/S,DESKTOP/S", args, NULL))) {
        if (args[0])
            xstrlcpy(buf, (char *)args[0], len);
        *split = args[1] != 0;
        *desk = args[2] != 0;
        FreeArgs(rd);
    }
}

extern struct Library *WorkbenchBase;

int main(void)
{
    char path[ZPATH_MAX];
    BOOL split, desk, run = TRUE, busy;
    int rc = 0;

    /* made for 3.2; AmigaOS 3.9 with new classes, as in CaffeineOS, does too */
    if (((struct Library *)IntuitionBase)->lib_Version < 47 && (!WorkbenchBase || WorkbenchBase->lib_Version < 45)) {
        Printf((STRPTR)"Zorro needs AmigaOS 3.2 or newer, or CaffeineOS.\n");
        return 20;
    }
    DBG("--- start");
    start_path(path, sizeof(path), &split, &desk);
    DBG("path=%s desk=%d", path, desk);
    if (path[0] && !desk) {
        /* a relative path means nothing to the other process */
        BPTR lk = Lock((STRPTR)path, SHARED_LOCK);
        if (lk) {
            NameFromLock(lk, path, sizeof(path));
            UnLock(lk);
        }
    }
    if (forward_to_desktop(path, desk))
        return 0;
    prefs_load();
    theme_set(zprefs.theme);

    znotifyport = CreateMsgPort();

    /* first of all, so no AppIcon made from now on is missed */
    if (desk) {
        wbp_install();
        /* SYS:WBStartup/Zorro waits for this port, and Workbench for the
         * script: after 5 s it asks "has not yet returned". So here, not
         * when the desktop is open; what comes waits for the main loop */
        if ((fwdport = CreateMsgPort())) {
            fwdport->mp_Node.ln_Name = (char *)FWD_PORT;
            fwdport->mp_Node.ln_Pri = 0;
            AddPort(fwdport);
        }
    }
    if (!timer_open() || !gui_open(FALSE)) {
        rc = 20;
        goto out;
    }
    netmod_setup();
    if (desk) {
        if (!desktop_open()) {
            rc = 20;
            goto out;
        }
        wbp_adopt(zdesk);
    }
    DBG("gui open");
    arexx_init();
    fileops_init();
    DBG("arexx ok");

    if (!(path[0] || split) && session_restore())
        ;                       /* the windows of last time */
    else if (!desk && !gui_new_window(path[0] ? path : NULL, split)) {
        rc = 20;
        goto out;
    }
    update_check();
    if (!zprefs.noclip)
        clip_keys(TRUE);
    tools_start();
    DBG("loop");
    busy = TRUE;

    while (run && !zquit_request) {
        ULONG wsig = gui_sigmask();
        ULONG nsig = znotifyport ? 1UL << znotifyport->mp_SigBit : 0;
        ULONG tsig = 1UL << tport->mp_SigBit;
        ULONG rsig = arexx_sigmask();
        ULONG fsig = fileops_sigmask();
        ULONG dsig = desktop_sigmask();
        ULONG psig = fwdport ? 1UL << fwdport->mp_SigBit : 0;
        ULONG asig = wbp_sigmask();
        ULONG osig = operations_sigmask();
        ULONG mask = osig | wsig | nsig | tsig | rsig | fsig | dsig | psig | asig | thumbs_sigmask() | SIGBREAKF_CTRL_C;
        ULONG sig;

        if (busy) {
            /* background work waits: take signals without sleeping */
            if (!(sig = SetSignal(0, mask) & mask)) {
                busy = idle_all();
                continue;
            }
        } else
            sig = Wait(mask);

        if (sig & SIGBREAKF_CTRL_C)
            break;
        if (sig & fsig)
            fileops_done();
        if (sig & osig)
            operations_input();
        if (sig & thumbs_sigmask())
            thumbs_done();
        if (sig & nsig)
            handle_notify();
        if ((sig & rsig)) {
            arexx_handle();
            if (!gui_reap())
                run = FALSE;
        }
        if (sig & psig)
            handle_forward(FALSE);
        if ((sig & asig) && wbp_handle())
            desktop_apps_changed();
        if ((sig & dsig) && !desktop_handle()) {
            /* desktop closed: the file manager goes on if it is open */
            desktop_close();
            wbp_remove();
            if (fwdport) {
                RemPort(fwdport);
                handle_forward(TRUE);
                DeleteMsgPort(fwdport);
                fwdport = NULL;
            }
            if (!zwins)
                break;
        }
        if ((sig & wsig) && !gui_input(sig))
            run = FALSE;
        if (sig & tsig) {
            if (GetMsg(tport)) {
                tpending = FALSE;
                tick();
                timer_send();
            }
        }
        /* whatever came may have given work (a new folder, a scroll) */
        busy = TRUE;
    }

out:
    DBG("exit");
    if (zwins)
        session_save();
    if (fwdport) {
        RemPort(fwdport);
        handle_forward(TRUE);
        DeleteMsgPort(fwdport);
        fwdport = NULL;
    }
    operations_close();
    fileops_cleanup();
    find_reap(TRUE);
    if (!zwins)
        gui_save_state();       /* the windows saved theirs when closing */
    arexx_free();
    desktop_close();
    wbp_remove();
    thumbs_cleanup();
    wallpaper_reap();
    gui_close();
    grid_cleanup();
    dnd_cleanup();
    zl_cleanup();
    sf_cleanup();
    theme_free();
    preview_free();
    places_free();
    timer_close();
    arc_unmount_all();
    zssl_close();
    netmod_cleanup();
    zsock_close();
    net_pass_clear();
    temp_reap(TRUE);
    arc_cleanup();
    if (znotifyport) {
        struct Message *m;
        while ((m = GetMsg(znotifyport)))
            ReplyMsg(m);
        DeleteMsgPort(znotifyport);
    }
    return rc;
}
