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
#include "archive.h"
#include "net.h"

static const char vers[] __attribute__((used)) =
    "$VER: Zorro " ZORRO_VERSION " (" ZORRO_DATE ") File manager for AmigaOS 3.2";

/* ReAction with nested layouts needs more than the 4 KB a plain "Run"
 * gives: libnix's swapstack module moves us to a bigger stack at startup */
extern void __stkinit(void);
void *__stkinit_ref = __stkinit;
unsigned long __stack = 65536;

struct MsgPort *znotifyport;
ULONG zticks;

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
static void tick(void)
{
    static ULONG volhash;
    int i;

    zticks++;
    if (zjob)
        gui_job_progress();
    preview_tick();
    for (i = 0; i < ZPANES; i++) {
        Pane *p = &zpane[i];
        if (!p->path[0])
            continue;
        /* refresh 300 ms after the last change notification */
        if (p->dirty && zticks - p->dirty_since >= 3)
            pane_refresh(p, TRUE);
        /* safety net for file systems that do not notify about every
         * change (network and host file systems): compare the directory
         * date every 2 s, or every 3 s when notification is active */
        if ((zticks % (p->notifying ? 30 : 20)) == (ULONG)i * 5 + 3)
            pane_poll(p);
        if (zsplit != SPLIT_NONE || i == zactive) {
            pane_idle(p);
            grid_idle(p);
        }
    }
    if ((zticks % 15) == 7) {
        ULONG h = places_volhash();
        if (volhash && h != volhash) {
            places_refresh();
            for (i = 0; i < ZPANES; i++)
                if (zpane[i].virt)
                    pane_refresh(&zpane[i], TRUE);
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

static void start_path(char *buf, ULONG len, BOOL *split)
{
    extern struct WBStartup *_WBenchMsg;
    LONG args[2] = { 0, 0 };
    struct RDArgs *rd;

    buf[0] = 0;                         /* none given: the last folder */
    *split = FALSE;
    if (_WBenchMsg) {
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
    if ((rd = ReadArgs((STRPTR)"PATH,SPLIT/S", args, NULL))) {
        if (args[0])
            xstrlcpy(buf, (char *)args[0], len);
        *split = args[1] != 0;
        FreeArgs(rd);
    }
}

int main(void)
{
    char path[ZPATH_MAX];
    BOOL split, run = TRUE;
    int i, rc = 0;

    if (((struct Library *)IntuitionBase)->lib_Version < 47) {
        Printf((STRPTR)"Zorro needs AmigaOS 3.2 or newer.\n");
        return 20;
    }
    DBG("--- start");
    start_path(path, sizeof(path), &split);
    DBG("path=%s", path);
    prefs_load();

    for (i = 0; i < ZPANES; i++) {
        pane_init(&zpane[i], i);
        zpane[i].sortby = zprefs.sort[i] >= SORT_NAME && zprefs.sort[i] <= SORT_DATE ? zprefs.sort[i] : SORT_NAME;
        zpane[i].sortrev = zprefs.rev[i];
        zpane[i].showinfo = zprefs.showinfo;
    }
    znotifyport = CreateMsgPort();

    if (!timer_open() || !gui_open()) {
        rc = 20;
        goto out;
    }
    DBG("gui open");
    arexx_init();
    fileops_init();
    DBG("arexx ok");

    if (!path[0]) {
        /* reopen where the user left off (local folders only) */
        xstrlcpy(path, zprefs.path[0][0] ? zprefs.path[0] : "SYS:", sizeof(path));
        if (zprefs.path[1][0] && zprefs.split)
            pane_go(&zpane[1], zprefs.path[1], TRUE);
    }
    if (!pane_go(&zpane[0], path, TRUE))
        pane_go(&zpane[0], "SYS:", TRUE);
    gui_apply_prefs();
    if (split)
        gui_set_split(SPLIT_VERT);
    DBG("loop");
    gui_update_location();
    gui_update_status();
    DBG("status ok");

    while (run && !zquit_request) {
        ULONG wsig = gui_sigmask();
        ULONG nsig = znotifyport ? 1UL << znotifyport->mp_SigBit : 0;
        ULONG tsig = 1UL << tport->mp_SigBit;
        ULONG rsig = arexx_sigmask();
        ULONG fsig = fileops_sigmask();
        ULONG sig = Wait(wsig | nsig | tsig | rsig | fsig | SIGBREAKF_CTRL_C);

        if (sig & SIGBREAKF_CTRL_C)
            break;
        if (sig & fsig)
            fileops_done();
        if (sig & nsig)
            handle_notify();
        if (sig & rsig)
            arexx_handle();
        if (sig & wsig) {
            ULONG result;
            UWORD code;
            while ((result = RA_HandleInput(zwinobj, &code)) != WMHI_LASTMSG) {
                DBG("input %x %x", result, code);
                if (!gui_handle(result, code)) {
                    run = FALSE;
                    break;
                }
            }
        }
        if (sig & tsig) {
            if (GetMsg(tport)) {
                tpending = FALSE;
                tick();
                timer_send();
            }
        }
    }

out:
    DBG("exit");
    fileops_cleanup();
    gui_save_state();
    for (i = 0; i < ZPANES; i++)
        pane_free(&zpane[i]);
    arexx_free();
    gui_close();
    grid_cleanup();
    preview_free();
    places_free();
    timer_close();
    arc_unmount_all();
    zssl_cleanup();
    zsock_close();
    net_pass_clear();
    arc_cleanup();
    if (znotifyport) {
        struct Message *m;
        while ((m = GetMsg(znotifyport)))
            ReplyMsg(m);
        DeleteMsgPort(znotifyport);
    }
    return rc;
}
