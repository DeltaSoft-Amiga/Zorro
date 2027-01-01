/*
 * Zorro - ARexx port "ZORRO" (also used for automated tests).
 *
 *   GO PATH/A,PANE/N     show a location
 *   CMD NAME/A           run a command by name (see cmd_names)
 *   PATH PANE/N          RESULT = current path
 *   STATUS               RESULT = status bar text
 *   SELECT NAME/A        select an entry by name
 *   COUNT PANE/N         RESULT = number of shown entries
 *   KEY CODE/A/N,QUAL/N  simulate a raw key press
 *   ACTIVATE             bring the window to front and activate it
 *   QUIT
 */
#include <exec/memory.h>
#include <rexx/storage.h>
#include <classes/arexx.h>
#include <reaction/reaction_macros.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/arexx.h>
#include <proto/utility.h>
#include <string.h>
#include <stdio.h>

#include "zorro.h"
#include "desktop.h"
#include "fileops.h"
#include "cmd.h"

BOOL zquit_request;
static Object *rxobj;
static char rxresult[ZPATH_MAX];
static char *rxall;                     /* SELECTED ALL: until the class has copied it */

static const char *cmd_names[CMD_COUNT] = {
    "", "OPEN", "LOCATION", "ABOUT", "QUIT", "CLOSE",
    "SELALL", "SELNONE", "REFRESH", "TOGGLEINFO",
    "UNSPLIT", "SPLITV", "SPLITH", "SPLIT", "ORIENT",
    "SORTNAME", "SORTSIZE", "SORTTYPE", "SORTDATE",
    "BACK", "FORWARD", "PARENT", "HOME", "SWITCH",
    "COPY", "CUT", "PASTE", "DELETE", "RENAME", "MKDIR",
    "COPYOTHER", "MOVEOTHER", "ABORT", "PREVIEW",
    "EXTRACT", "COMPRESS", "OPENWB", "CONNECT",
    "VIEWLIST", "VIEWICONS",
    "THEME0", "THEME1", "THEME2", "THEME3", "THEME4",
    "THEME5", "THEME6", "THEME7", "THEME8",
    "THEME9", "THEME10", "THEME11", "THEME12",
    "THEME13", "THEME14", "THEME15", "THEME16",
    "INSTALLTHEME",
    "LEAVEOUT", "NEWWINDOW",
    "TRASH", "INFO", "HELP", "REQUIREMENTS",
    "BOOKMARK",
    "NEWTAB", "CLOSETAB", "NEXTTAB", "PREVTAB",
    "FIND", "OPENWITH", "EDITOPENWITH",
    "REOPENWINDOWS", "WALLPAPER", "THEMES",
    "LARGERICONS", "SMALLERICONS", "NORMALICONS", "COMPARE", "PALETTE", "NEWVERSION", "WEBBROWSER", "UNDO", "THUMBNAILS", "PASSWORDS",
    "COPYPATH", "COPYNAME", "CLIPKEYS",
    "DISKTOOL", "CLIPHISTORY", "SCREENSHOT", "KEYBOARD", "SYSREPORT", "OPERATIONS",
    "SYSMETER", "NETWORK", "AMIPART", "IGAME"
};

ULONG cmd_from_name(const char *name)
{
    ULONG i;
    for (i = 1; i < CMD_COUNT; i++)
        if (!Stricmp((STRPTR)name, (STRPTR)cmd_names[i]))
            return i;
    return CMD_NONE;
}

#define RXF(name) static void name(register struct ARexxCmd *ac __asm("a0"), \
                                   register struct RexxMsg *rm __asm("a1"))

/* a script is not to wait for a click: no messages, and no "Please insert
 * volume"; it gets RC 10 */
static void quiet(BOOL on)
{
    static APTR oldwin;
    struct Process *me = (struct Process *)FindTask(NULL);
    zrexx_quiet = on;
    if (on) {
        oldwin = me->pr_WindowPtr;
        me->pr_WindowPtr = (APTR)-1;
    } else
        me->pr_WindowPtr = oldwin;
}

/* most commands need an open window; without one they fail */
static BOOL need_window(struct ARexxCmd *ac)
{
    ac->ac_RC = 0;                      /* (the class keeps that of the last time) */
    if (gui_have_window())
        return TRUE;
    xstrlcpy(zlasterr, "No Zorro window is open.", sizeof(zlasterr));
    ac->ac_RC = 10;
    return FALSE;
}

static Pane *arg_pane(ULONG *arg)
{
    if (arg && *arg < ZPANES)
        return &zpane[*arg];
    return &zpane[zactive];
}

RXF(rx_go)
{
    Pane *p;
    if (!gui_have_window()) {       /* desktop only: a window for it */
        zlasterr[0] = 0;
        quiet(TRUE);
        ac->ac_RC = gui_new_window((STRPTR)ac->ac_ArgList[0], FALSE) && !zlasterr[0] ? 0 : 10;
        quiet(FALSE);
        return;
    }
    p = arg_pane((ULONG *)ac->ac_ArgList[1]);
    zlasterr[0] = 0;
    quiet(TRUE);
    ac->ac_RC = pane_go(p, (STRPTR)ac->ac_ArgList[0], TRUE) ? 0 : 10;
    quiet(FALSE);
}

RXF(rx_cmd)
{
    ULONG c = cmd_from_name((STRPTR)ac->ac_ArgList[0]);
    if (!c) { ac->ac_RC = 10; return; }
    switch (c) {                        /* these do without a window */
    case CMD_NEWWINDOW: case CMD_QUIT: case CMD_ABOUT: case CMD_HELP: case CMD_REQS: case CMD_NEWVERSION: case CMD_WEBBROWSER: case CMD_UNDO:
    case CMD_EDITOPENWITH: case CMD_WALLPAPER: case CMD_THEMES: case CMD_INSTALLTHEME: case CMD_ABORT: case CMD_CLIPKEYS:
    case CMD_DISKTOOL: case CMD_HISTORY: case CMD_SCREENSHOT: case CMD_KEYBOARD: case CMD_REPORT: case CMD_OPS:
    case CMD_METER: case CMD_NETWORK: case CMD_AMIPART: case CMD_IGAME:
        break;
    default:
        if (!need_window(ac))
            return;
    }
    if (!gui_command(c))
        zquit_request = TRUE;
    ac->ac_RC = 0;
}

/* FILTER [TEXT]: show only the names that match, no text = all */
RXF(rx_filter)
{
    Pane *p;
    if (!need_window(ac))
        return;
    p = arg_pane((ULONG *)ac->ac_ArgList[1]);
    pane_set_filter(p, ac->ac_ArgList[0] ? (STRPTR)ac->ac_ArgList[0] : (STRPTR)"");
    ac->ac_RC = 0;
}

/* SEARCH NAME/A [FOLDER] [TEXT words]: files that have the words in them;
 * without TEXT files and folders below the folder (the pane's
 * by default) whose names match */
RXF(rx_search)
{
    BOOL have = gui_have_window();
    Pane *p = &zpane[zactive];
    char url[ZPATH_MAX];
    const char *root = ac->ac_ArgList[1] ? (const char *)ac->ac_ArgList[1] : (const char *)p->path;
    char r2[ZPATH_MAX], pat[64];
    if (p->virt == VIRT_SEARCH && !ac->ac_ArgList[1] &&
        search_parse(p->path, r2, sizeof(r2), pat, sizeof(pat)))
        root = r2;
    if (!have && !ac->ac_ArgList[1]) {
        ac->ac_RC = 10;                 /* desktop only: no folder to search */
        return;
    }
    search_url(url, sizeof(url), root, (STRPTR)ac->ac_ArgList[0], (char *)ac->ac_ArgList[2]);
    if (!have) {                        /* desktop only: a window for it */
        ac->ac_RC = 10;
        quiet(TRUE);
        have = gui_new_window(url, FALSE);
        quiet(FALSE);
        if (have) {
            gui_command(CMD_VIEW_LIST);
            ac->ac_RC = 0;
        }
        return;
    }
    gui_command(CMD_VIEW_LIST);
    zlasterr[0] = 0;
    quiet(TRUE);
    ac->ac_RC = pane_go(p, url, TRUE) ? 0 : 10;
    quiet(FALSE);
}

/* SELECTED [INDEX/N] [PANE/N] [ALL] [TO file]: how many are selected, the
 * full path of the INDEXth (from 1), or with ALL all of them, one on each
 * line: as the result, or in a file (RESULT is then how many). RC 5: nothing
 * is selected; RC 10: more than a result of ARexx can hold, or no file */
#define RX_MAX 65000                    /* an argstring has 65535 at most */
RXF(rx_selected)
{
    Pane *p = arg_pane((ULONG *)ac->ac_ArgList[1]);
    ZEntry *e = NULL;
    ULONG n = 0, len = 0, want;
    ULONG *ix = (ULONG *)ac->ac_ArgList[0];
    BPTR fh = 0;
    LONG i;
    BOOL ok = TRUE;
    rxresult[0] = 0;
    ac->ac_RC = 0;
    ac->ac_Result = NULL;
    FreeVec(rxall);
    rxall = NULL;
    want = ix ? *ix : 0;
    for (i = 0; i < p->nrows; i++)
        if (p->rows[i]->sel && ++n == want)
            e = p->rows[i];
    if (ac->ac_ArgList[2] && !ix) {
        const char *to = (const char *)ac->ac_ArgList[3];
        if (!n) {
            ac->ac_RC = 5;
            return;
        }
        quiet(TRUE);
        if (to)
            ok = (fh = Open((STRPTR)to, MODE_NEWFILE)) != 0;
        else
            ok = (rxall = AllocVec(RX_MAX, MEMF_ANY)) != NULL;
        for (i = 0; ok && i < p->nrows; i++) {
            ULONG k;
            if (!p->rows[i]->sel)
                continue;
            pane_entry_path(p, p->rows[i], rxresult, sizeof(rxresult) - 1);
            k = strlen(rxresult);
            if (fh) {
                rxresult[k++] = '\n';
                ok = FWrite(fh, (STRPTR)rxresult, 1, k) == (LONG)k;
            } else if (len + k + 2 > RX_MAX)
                ok = FALSE;
            else {
                if (len)
                    rxall[len++] = '\n';
                memcpy(rxall + len, rxresult, k + 1);
                len += k;
            }
        }
        if (fh && !Close(fh))
            ok = FALSE;
        quiet(FALSE);
        if (!ok) {
            if (fh)
                DeleteFile((STRPTR)to);
            xstrlcpy(zlasterr, to ? "The file could not be written." : "Too many names for one result: use TO file.", sizeof(zlasterr));
            ac->ac_RC = 10;
            return;
        }
        if (to)
            snprintf(rxresult, sizeof(rxresult), "%lu", (unsigned long)n);
        ac->ac_Result = to ? rxresult : rxall;
        return;
    }
    if (!ix)
        snprintf(rxresult, sizeof(rxresult), "%lu", (unsigned long)n);
    else if (e)
        pane_entry_path(p, e, rxresult, sizeof(rxresult));
    else {
        ac->ac_RC = 5;
        return;
    }
    ac->ac_Result = rxresult;
}

RXF(rx_error)
{
    xstrlcpy(rxresult, zlasterr, sizeof(rxresult));
    ac->ac_Result = rxresult;
}

/* 1 while a pane still works in the background (file types, icons of
 * the visible cells), else 0: lets scripts and benchmarks wait for it */
RXF(rx_busy)
{
    Pane *p = arg_pane((ULONG *)ac->ac_ArgList[0]);
    BOOL busy = (!p->arc && !p->rem && p->sniffpos < p->lst.count) || search_running(p);
    xstrlcpy(rxresult, busy || grid_pending(p) || grid_thumbs_pending(p) ? "1" : "0", sizeof(rxresult));
    ac->ac_Result = rxresult;
}

RXF(rx_path)
{
    xstrlcpy(rxresult, arg_pane((ULONG *)ac->ac_ArgList[0])->path, sizeof(rxresult));
    ac->ac_Result = rxresult;
}

RXF(rx_status)
{
    pane_status(&zpane[zactive], rxresult, sizeof(rxresult));
    ac->ac_Result = rxresult;
}

RXF(rx_select)
{
    if (!need_window(ac))
        return;
    pane_typeahead(&zpane[zactive], (STRPTR)ac->ac_ArgList[0]);
    gui_update_status();
}

RXF(rx_count)
{
    Pane *p = arg_pane((ULONG *)ac->ac_ArgList[0]);
    snprintf(rxresult, sizeof(rxresult), "%lu", (unsigned long)p->nrows);
    ac->ac_Result = rxresult;
}

RXF(rx_key)
{
    LONG code = *(LONG *)ac->ac_ArgList[0];
    LONG qual = ac->ac_ArgList[1] ? *(LONG *)ac->ac_ArgList[1] : 0;
    if (!need_window(ac))
        return;
    if (!gui_rawkey((UWORD)code, (UWORD)qual))
        zquit_request = TRUE;
}

RXF(rx_activate)
{
    if (zwin) {
        WindowToFront(zwin);
        ActivateWindow(zwin);
    }
}

/* 1 while files are copied, moved, deleted or packed: ZorroUpdate asks.
 * INFO: OPERATION STATE PERCENT FILES ALLFILES BYTES ALLBYTES NAME, always
 * with these words in this order (fileops_info). WAITING: how many come after
 * it. PAUSE, CONTINUE; CANCEL: the running one, with ALL those that wait too;
 * LIMIT: KB a second over the network, 0 for none */
RXF(rx_job)
{
    ac->ac_RC = 0;
    if (ac->ac_ArgList[0]) {
        fileops_info(rxresult, sizeof(rxresult));
        ac->ac_Result = rxresult;
        return;
    }
    if (ac->ac_ArgList[6]) {
        LONG n = *(LONG *)ac->ac_ArgList[6];
        if (n < 0 || n > 65000) {
            ac->ac_RC = 10;
            return;
        }
        zprefs.netlimit = n;
        prefs_save();
    }
    if (ac->ac_ArgList[2] || ac->ac_ArgList[3])
        fileops_pause(ac->ac_ArgList[2] != 0);
    if (ac->ac_ArgList[4]) {
        if (ac->ac_ArgList[5])
            fileops_cancel_all();
        else
            fileops_abort();
    }
    if (ac->ac_ArgList[1]) {
        snprintf(rxresult, sizeof(rxresult), "%lu", (unsigned long)fileops_count());
        ac->ac_Result = rxresult;
        return;
    }
    ac->ac_Result = (STRPTR)(zjob || zwaiting ? "1" : "0");
}

RXF(rx_quit)
{
    zquit_request = TRUE;
}

RXF(rx_wallpaper)
{
    quiet(TRUE);
    ac->ac_RC = wallpaper_set((char *)ac->ac_ArgList[0]) ? 0 : 10;
    quiet(FALSE);
}

RXF(rx_installtheme)
{
    quiet(TRUE);
    ac->ac_RC = gui_install_theme((char *)ac->ac_ArgList[0]) ? 0 : 10;
    quiet(FALSE);
}

RXF(rx_rename)
{
    LONG *st = (LONG *)ac->ac_ArgList[3];
    if (!need_window(ac))
        return;
    quiet(TRUE);
    ac->ac_RC = rename_batch(&zpane[zactive], (char *)ac->ac_ArgList[0], (char *)ac->ac_ArgList[1],
                             (char *)ac->ac_ArgList[2], st ? *st : 1) ? 0 : 10;
    quiet(FALSE);
}

/* SYNC MODE/N/A [NOSUB] [CONTENTS] [RUN]: compare the two panes' folders;
 * RESULT = how many are only left, only right, newer left, newer right,
 * different, file against folder, the same, not readable. RUN makes them
 * the same: 0 update right, 1 update left, 2 both, 3 right like left, 4
 * left like right (3 and 4 delete, and do not ask) */
RXF(rx_sync)
{
    if (!need_window(ac))
        return;
    quiet(TRUE);
    ac->ac_RC = compare_batch(*(LONG *)ac->ac_ArgList[0], !ac->ac_ArgList[1], ac->ac_ArgList[2] != 0,
                              ac->ac_ArgList[3] != 0, rxresult, sizeof(rxresult)) ? 0 : 10;
    quiet(FALSE);
    ac->ac_Result = rxresult;
}

RXF(rx_usetheme)
{
    char *name = (char *)ac->ac_ArgList[0];
    ac->ac_RC = 10;
    if (!Stricmp((STRPTR)name, (STRPTR)"Amiga Icons") || !Stricmp((STRPTR)name, (STRPTR)"Amiga") || !name[0])
        name = "";
    else if (!theme_exists(name))
        return;
    gui_use_theme(name);
    ac->ac_RC = 0;
}

RXF(rx_removetheme)
{
    ac->ac_RC = gui_remove_theme((char *)ac->ac_ArgList[0], FALSE) ? 0 : 10;
}

RXF(rx_themes)
{
    static char names[ZTHEMES_ALL][32];
    int i, n = theme_list(names, ZTHEMES_ALL);
    rxresult[0] = 0;
    for (i = 0; i < n; i++) {
        if (i)
            strncat(rxresult, "\n", sizeof(rxresult) - strlen(rxresult) - 1);
        strncat(rxresult, names[i], sizeof(rxresult) - strlen(rxresult) - 1);
    }
    ac->ac_Result = (STRPTR)rxresult;
    ac->ac_RC = 0;
}

static struct ARexxCmd rxcmds[] = {
    { (STRPTR)"GO",     1, (APTR)rx_go,     (STRPTR)"PATH/A,PANE/N", 0, NULL, 0, 0, NULL },
    { (STRPTR)"CMD",    2, (APTR)rx_cmd,    (STRPTR)"NAME/A",        0, NULL, 0, 0, NULL },
    { (STRPTR)"PATH",   3, (APTR)rx_path,   (STRPTR)"PANE/N",        0, NULL, 0, 0, NULL },
    { (STRPTR)"STATUS", 4, (APTR)rx_status, NULL,                    0, NULL, 0, 0, NULL },
    { (STRPTR)"SELECT", 5, (APTR)rx_select, (STRPTR)"NAME/A",        0, NULL, 0, 0, NULL },
    { (STRPTR)"COUNT",  6, (APTR)rx_count,  (STRPTR)"PANE/N",        0, NULL, 0, 0, NULL },
    { (STRPTR)"KEY",    7, (APTR)rx_key,    (STRPTR)"CODE/A/N,QUAL/N", 0, NULL, 0, 0, NULL },
    { (STRPTR)"ACTIVATE", 9, (APTR)rx_activate, NULL,              0, NULL, 0, 0, NULL },
    { (STRPTR)"QUIT",   8, (APTR)rx_quit,   NULL,                    0, NULL, 0, 0, NULL },
    { (STRPTR)"ERROR",  10, (APTR)rx_error, NULL,                    0, NULL, 0, 0, NULL },
    { (STRPTR)"BUSY",   11, (APTR)rx_busy,  (STRPTR)"PANE/N",        0, NULL, 0, 0, NULL },
    { (STRPTR)"FILTER", 12, (APTR)rx_filter, (STRPTR)"TEXT,PANE/N",  0, NULL, 0, 0, NULL },
    { (STRPTR)"SEARCH", 13, (APTR)rx_search, (STRPTR)"NAME/A,FOLDER,TEXT/K", 0, NULL, 0, 0, NULL },
    { (STRPTR)"SELECTED", 14, (APTR)rx_selected, (STRPTR)"INDEX/N,PANE/N,ALL/S,TO/K", 0, NULL, 0, 0, NULL },
    { (STRPTR)"RENAMEALL", 16, (APTR)rx_rename, (STRPTR)"NAME/A,FIND,REPLACE,START/N", 0, NULL, 0, 0, NULL },
    { (STRPTR)"WALLPAPER", 15, (APTR)rx_wallpaper, (STRPTR)"FILE/A", 0, NULL, 0, 0, NULL },
    { (STRPTR)"INSTALLTHEME", 17, (APTR)rx_installtheme, (STRPTR)"FILE/A", 0, NULL, 0, 0, NULL },
    { (STRPTR)"USETHEME", 18, (APTR)rx_usetheme, (STRPTR)"NAME/A/F", 0, NULL, 0, 0, NULL },
    { (STRPTR)"REMOVETHEME", 19, (APTR)rx_removetheme, (STRPTR)"NAME/A/F", 0, NULL, 0, 0, NULL },
    { (STRPTR)"SYNC", 21, (APTR)rx_sync, (STRPTR)"MODE/N/A,NOSUB/S,CONTENTS/S,RUN/S", 0, NULL, 0, 0, NULL },
    { (STRPTR)"JOB", 22, (APTR)rx_job, (STRPTR)"INFO/S,WAITING/S,PAUSE/S,CONTINUE/S,CANCEL/S,ALL/S,LIMIT/K/N", 0, NULL, 0, 0, NULL },
    { (STRPTR)"THEMES", 20, (APTR)rx_themes, NULL, 0, NULL, 0, 0, NULL },
    { NULL, 0, NULL, NULL, 0, NULL, 0, 0, NULL }
};

BOOL arexx_init(void)
{
    /* "ZORRO" for the first instance, "ZORRO.1", "ZORRO.2"... after that */
    rxobj = ARexxObject,
        AREXX_HostName, (ULONG)"ZORRO",
        AREXX_Commands, (ULONG)rxcmds,
        AREXX_NoSlot, TRUE,
    End;
    if (!rxobj)
        rxobj = ARexxObject,
            AREXX_HostName, (ULONG)"ZORRO",
            AREXX_Commands, (ULONG)rxcmds,
        End;
    return rxobj != NULL;
}

void arexx_free(void)
{
    if (rxobj) {
        DisposeObject(rxobj);
        rxobj = NULL;
    }
}

ULONG arexx_sigmask(void)
{
    ULONG sig = 0;
    if (rxobj)
        GetAttr(AREXX_SigMask, rxobj, &sig);
    return sig;
}

void arexx_handle(void)
{
    if (rxobj)
        RA_HandleRexx(rxobj);
    FreeVec(rxall);
    rxall = NULL;
}
